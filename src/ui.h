// Окно приложения: сверху — образ диска и две кнопки («Выгрузить всё», «Сконвертировать всё»), слева дерево
// «папка mods → файл → содержимое», в центре один вьюпорт по типу выбранного (3D, картинка, звук, видео, таблица),
// внизу строка состояния (что выбрано, итог работы, папки source и mods).
#pragma once
#include <SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <list>
#include <memory>
#include <set>
#include <thread>

#include "ui_pick.h"
#include "camcoll.h"
#include "cheats.h"
#include "convert.h"
#include "gamefind.h"
#include "gltf.h"
#include "hd_import.h"
#include "library.h"
#include "lights.h"
#include "relight.h"
#include "shade.h"
#include "manip.h"
#include "modcheck.h"
#include "modelcheck.h"
#include "retarget.h"
#include "collroom.h"
#include "mods_scan.h"
#include "mymod.h"
#include "mods_view.h"
#include "pack_merge.h"
#include "packs.h"
#include "polyuv.h"
#include "room_states.h"
#include "roombake.h"
#include "roomcalc.h"
#include "room_vm.h"
#include "dc_lampride.h"   // 25.12.2026 (S193)
#include "rides.h"   // 25.12.2026 (S193)
#include "scenario.h"
#include "scn_scenes.h"
#include "texts_csv.h"
#include "twosided.h"
#include "view3d.h"

struct ImVec2;   // imgui.h (02.11.2026, item 23 S1.0: App::manip_seen_edit)

namespace dc {

struct ManipProbe;   // ui_probe_manip.cpp (02.11.2026, item 23 S1.0: --manip-probe)
void win_own(void* child, void* owner);   // 07.11.2026 (ui.cpp): an OS window made another's own - kept over it, minimized with it
void* win_owner(void* w);                 // its owner (a check's log)
float rows_h(int n, float row);           // 07.11.2026 (ui_view.cpp): the height a bordered list of n rows of row px wants
float table_h(int n);                     // ... and a table of n rows of frames under its header row
struct ScnField;   // scn_ops.h (02.11.2026, 4.2.16: App::scn_ptr_name)
struct ScnCtx;     // scn_ops.h (08.11.2026, S21: App::scn_field_ui, App::scn_ctx_room)
struct ScnRoomNames;

// 02.11.2026 (item 23, S1.2): the Script sheet's extras on manip_ (ManipHandle::id): a zone's corners 0..3, its middle, the
// other points of the line 20+k. The probes keep scn_gz_'s numbers: 1..3 an arrow, 4 the square lit or the mark dragged (7 the
// square dragged), 5 the ring, 6 the middle (the zone dragged), 10+k a corner, 20+k a point
// 10.11.2026 (S37c): + a zone's sides 5..8 (the probes: 14+k); the player then: "take the corners away" - no corners (10..13)
enum : int { SCN_MIDDLE = 4, SCN_SIDE = 5, SCN_POINT = 20 };
inline int scn_gz_number(int h, bool held) {
    if (h >= MH_X && h <= MH_Z) return h;
    if (h == MH_CENTRE) return held ? 7 : 4;
    if (h == MH_BODY) return 4;
    if (h == MH_RING) return 5;
    if (h == MH_EXTRA + SCN_MIDDLE) return 6;
    if (h >= MH_EXTRA + SCN_SIDE && h < MH_EXTRA + SCN_SIDE + 4) return 14 + h - MH_EXTRA - SCN_SIDE;
    if (h >= MH_EXTRA + SCN_POINT) return h - MH_EXTRA;
    return 0;
}
// 10.11.2026 (S37c, the player: "pull a side, so that it all stays even"; ui_doors.cpp): a zone's side as the tool's extra on
// Script and on the Doors / Zones pages - its dot at the middle of corners a - b (x z), hovered anywhere along it but its last
// 8 px at each end (the player: "no pulling by the corners"; into the zone, towards its middle mid, only over the dot's width),
// after every other handle; zone_quad_drag writes a drag of the zone's middle (side -1) or a side (quad_side_pull, scn_ops.h:
// a rectangle stays one) from the bytes at the press (back) into b (q: scn_quad_at), dx dz: the move (a side's: its normal's)
ManipHandle zone_side_handle(int id, const float a[2], const float b[2], const float mid[2], float y);
// ... and its room on the image (sa sb: the side's ends, sm: the zone's middle, px): -1 when the side is under 24 px long (no
// room for its dot between its ends), else how far into the zone it is hovered (ManipHandle::r_in): 5.5 px, none when the
// middle is within 16 px of it (a small zone's inside still drags it whole, as before)
float zone_side_room(const float sa[2], const float sb[2], const float sm[2]);
void zone_quad_drag(Bytes& b, const Bytes& back, int q, int side, const float d[3], int& dx, int& dz);

struct Settings {
    std::string image;    // образ диска (Track 1 .bin / .cue)
    std::string base;     // папка, где создаётся source (обычно папка игры)
    std::string mods;     // папка mods (по умолчанию <base>\mods)
    int lang = -1;
    int model_format = 0; // 08.10.2026: формат моделей выгрузки - 0 glTF, 1 FBX, 2 OBJ (ModelFormat)
    std::string anim_pack = "all";   // 08.10.2026: пакет анимаций при выгрузке модели персонажа (anim_packs.h)
    std::string work;     // 10.10.2026: the mod package the studio works in (a folder under mods; empty - mods itself)
    std::string mode;     // 13.12.2026 (S124): the game mode the studio works in (its folder; empty - the game), over work
    std::string texts_csv;   // 31.10.2026: the last table of All texts (Export CSV and Import CSV start there)
    std::string bake;        // 06.11.2026: the RoomBake folder (export of the game, display of the studio; ui_rooms.cpp)
    std::string game;        // 11.11.2026 (S37n): the game Test in game starts - DinoCrisisME.exe or a .bat; "" - DinoCrisisME.exe by mods
    json ui = json::object();   // 07.11.2026: the studio's layout - panel_w (a room panel's width), list_h (a list's height)
};

class Audio {
public:
    ~Audio();
    void play(const std::vector<int16_t>& pcm, int channels, int rate, double from_sec = 0);
    void stop();
    bool playing() const;
    double position() const;   // секунды от начала звука
private:
    SDL_AudioDeviceID dev_ = 0;
    int out_rate_ = 44100;
    size_t total_ = 0;
    double from_ = 0;
};

enum Kind { K_NONE, K_FILE, K_MESH, K_MODEL, K_MOTION, K_TEXTURE, K_SAMPLE, K_SONG, K_XA, K_VIDEO, K_IMAGE, K_UPLOAD, K_VRAM,
            K_COLL, K_CAMS, K_TRIGS, K_TEXTS, K_SCRIPT, K_ENEMIES, K_ITEMS, K_DOORS, K_ZONES, K_PIECES,
            K_EXE_TEXTS, K_EXE_ITEMS, K_EXE_DOORS, K_ROSTER,
            K_PTEX, K_DISPLAY, K_CODES, K_CCOLL, K_LIGHTS };   // K_LIGHTS (09.11.2026, S32): the room's light sources (ui_lights.cpp)   // K_CCOLL (08.11.2026, S22g): the camera collision of a room (ui_camcoll.cpp)   // K_CODES (08.11.2026, review 4.4): the codes of keypads and safes (ui_tables.cpp)   // K_DISPLAY (06.11.2026): what the room shows in Original and Modern, the bake (ui_rooms.cpp)
           // K_PTEX: текстура одной части файла: a — модель (индекс) или меш (10000 + индекс), b — номер текстуры

struct Sel {
    const DiscFile* f = nullptr;
    Kind k = K_NONE;
    int a = -1, b = -1;
    bool operator==(const Sel& o) const { return f == o.f && k == o.k && a == o.a && b == o.b; }
    bool operator!=(const Sel& o) const { return !(*this == o); }
};

// 15.12.2026 (S141): Library's one row of a model, a mesh or a room is the grid of its textures (K_PTEX, no texture picked) -
// where a model is replaced and checked it stands for the part itself: K_MODEL a, K_MESH a - 10000; anything else as it is
inline Sel grid_owner(const Sel& s) {
    if (s.k != K_PTEX || s.b >= 0 || s.a < 0) return s;
    return s.a >= 10000 ? Sel{s.f, K_MESH, s.a - 10000, -1} : Sel{s.f, K_MODEL, s.a, -1};
}

// 15.12.2026 (S142): the filters of All textures (Library > textures, ui_textures.cpp view_texlib)
enum TlGroup { TL_CHARS, TL_WEAPONS, TL_ITEMS, TL_ROOMS, TL_DOORS, TL_SCREENS, TL_UI, TL_N };

// 06.10.2026 (player: "I pick a folder like characters - I can export it, everything in it; I pick only a mesh in it - only it
// goes out; all in that spirit"): what one export of a tree node takes
struct ExportReq {
    std::string label;                                   // what it is (button tooltip, the folder panel)
    std::vector<const DiscFile*> files;                  // whole files: rooms with their data, screens, movies, voice, tables
    std::vector<int> actors, meshes;                     // catalog models (Library::actors) and still meshes (Library::meshes)
    std::vector<const DiscFile*> scenes;                 // scene motions of these rooms
    bool sounds_all = false;
    std::set<int> samples, songs;                        // catalog sound (Library::samples / songs)
    std::vector<std::pair<std::string, TexCrop>> textures;   // folder under source, picture
    // 15.12.2026 (S144): pictures written under their own names - the folder under source, the file's name, the picture (an
    // Interface picture of All textures: textures/ui/map, <id>.png - as its Export PNG); a PNG there already is kept
    struct Named { std::string dir, name; TexCrop c; };
    std::vector<Named> named;
    std::string room_part;                               // files are rooms: only this part (export.h ExportOptions)
    // 08.10.2026: models (actors) with just these motions - one motion, a set or a group picked in the tree; the other actors
    // take the animation pack chosen up top (Settings::anim_pack)
    std::map<int, std::vector<int>> actor_mots;
    std::string mots_tag;                                // their name in the file names (ASCII): the motion, set or group
    int count() const {
        return (int)(files.size() + actors.size() + meshes.size() + scenes.size() + textures.size() + named.size()) +
               ((sounds_all || !samples.empty() || !songs.empty()) ? 1 : 0);
    }
};

// 10.10.2026 (Test in game, ui_test.cpp): a door into a room - Regina's place and turn there, the door's scene, where from
struct DoorIn { int x = 0, y = 0, z = 0, rot = 0, scene = 0; bool locked = false; std::string from; };
// 01.11.2026 (STUDIO_REVIEW_1101 4.2.11): a door of a room's script as the room map draws it (ui_doors.cpp) - its line ("@XXXX" /
// "#N"), zone, the room it leads to (0xSRR), where she arrives there (game mm; facing of 4096), the lock
struct MapDoor { std::string key; int zone = 0, to = 0, x = 0, y = 0, z = 0, rot = 0, lock = 0; int q[8] = {}; };   // q: the zone's corners x, z (09.11.2026, S27)
// 09.11.2026 (S27, the map of the game): a room's floor plan as the room map reads it from the disc - its floors (x0, z0, x1, z1 mm,
// level) and walls (boxes; the off ones left out), the highest level with a floor
struct MapGeo { std::vector<std::array<int, 5>> floors; std::vector<std::array<int, 4>> walls; int top = 0; };
// 09.11.2026 (S27b, the player: "the map of the game itself - its rooms by their silhouettes, door to door"): the inventory MAP
// of the game (SLUS_009.22 of USA v1.1, ui_map.cpp). A plate of a room: its floor (0..6), room 0xSRR, kind (1: drawn only while
// she is in it), polygons (map x of 320, y of 480 lines), door marks (t 4: 8 high at x, y; t 20: 4 wide; f9: the map id of the
// door zones, their byte +39)
struct GameMark { int t = 0, f9 = 0, x = 0, y = 0; };
struct GamePlate { int floor = 0, key = 0, kind = 0; std::vector<std::vector<std::array<int, 2>>> polys; std::vector<GameMark> marks; };
bool game_map_read(Disc& d, std::vector<GamePlate>& out, std::string& why);
// what a room is put on its plate by, as the disc has the room: its bounds (ptr2 + 0x114: x, z, w, d), camera zones, door zones
// (the middle of the 4 corners, where to, the map id)
struct MapCalDoor { int q[8] = {}; float cx = 0, cz = 0; int to = 0, mapid = 0; };
struct MapCalRoom { bool ok = false; int bounds[4] = {0, 0, 0, 0}; std::vector<std::array<int, 8>> cams; std::vector<MapCalDoor> doors; };
// 09.11.2026 (S27, S27b): a room on the map. On a plate of the game's map - its own, or for a room the map has none of (stages 7
// to 9) the plate of the room it is a copy of: its coordinates go to the plate by a quarter turn, then per axis piecewise
// linear through its doors (the door zones on their marks, the bounds on the plate's edges). Not on the game's map: as they
// are, ox, oy its (0, 0). Map units: a pixel of the game's map (square) is 500
struct MapRoom {
    std::string stem;
    const DiscFile* f = nullptr;
    int id = 0;
    char stage = 0;
    int block = -1;                    // its block of the page (map_blocks_)
    int plate = -1, twin = -1;         // its plate (map_plates_); the room whose plate it is (-1: its own)
    int q = 0, pairs = 0;              // the quarter turn; doors on their marks
    std::vector<std::array<float, 2>> bx, by;   // the turned axes -> the plate: right -> map x, up -> -(map y of 480)
    float sx = 0, sy = 0;              // the block's place: map units = sx + map x * 500, sy + map y / 2 * 500
    float ox = 0, oy = 0;              // not on a plate: the room's (0, 0) on the map
    int box[4] = {0, 0, 0, 0};         // its floors' box x0, z0, x1, z1 (its own mm)
    MapGeo geo;                        // its floor plan (drawn while it has no picture)
    std::vector<std::vector<std::array<float, 2>>> poly;   // where it is on the map (map units): its plate's polygons, else its box
    float pb[4] = {0, 0, 0, 0};        // their box
    float lb[4] = {0, 0, 0, 0};        // the box of its biggest polygon (its name at its corner)
    std::vector<std::array<float, 4>> edges;   // its outline: the polygons' edges no two of them share
    std::vector<std::array<float, 4>> marks;   // its plate's door marks (map units)
    long long sig = 0;                 // when the work folder's script of it was written (0 - none): its picture made again after
    void at(float x, float z, float& mx, float& my) const;   // a point of the room (its own mm) on the map
};
// 09.11.2026 (S33): the map's helpers the 3D levels share (ui_map.cpp): 0xSRR of a room's name (-1: not a room), the middle of a
// door zone, the door back of a door (in the room it leads to), a room's quarter turn on the game's map, a point turned by it
int map_room_code(const std::string& stem);
void quad_mid(const int* q, float& x, float& z);
const MapDoor* door_back(const std::vector<MapDoor>& bd, int a_id, const MapDoor& d);
int map_quarter(int key, bool flag);
void map_rot(int q, float x, float z, float& r, float& u);
// 09.11.2026 (S33, the player: "one floor in full 3D - the rooms door to door, then cut from one room what goes into the other,
// of what z-fights keep one"; ui_level.cpp): a level of the Room map - a block's rooms joined door to door. A room there: its
// turn and shift (level = map_rot(q, own x, z) + t, y + t), how it was put (0 the first, 1 by a door, 2 where the game's map
// has it), its name's place, its floors (x0 z0 x1 z1 y of the level), its triangles: all, kept, cut, twins.
// 09.11.2026 (S35, the player: "let me move these rooms, put them together into one map"): q t mid floors - where the room is
// now (moved by hand); q0 t0 mid0 floors0 - where the build put it (the level's triangles are kept as put there)
struct LevelRoom {
    std::string stem;
    const DiscFile* f = nullptr;
    int id = 0, q = 0, how = 0, q0 = 0;
    float t[3] = {0, 0, 0}, mid[3] = {0, 0, 0}, t0[3] = {0, 0, 0}, mid0[3] = {0, 0, 0};
    std::vector<std::array<float, 5>> floors, floors0;
    int tris = 0, kept = 0, cut = 0, twins = 0;
    std::string by;   // how 1: the room and door it was joined by, and on what ("ST101, its door @0012 - the same triangles")
};
// a level built: its triangles (high: Ceilings off hides it; room: whose), the pictures (decoded pages, freed once drawn), the
// rooms, the doors' joins (the two rooms, their doors' points as built, in the tree), the log of how it was put together, what
// it was built from (sig)
struct LevelJoin {
    int a = 0, b = 0;
    float pa[3] = {0, 0, 0}, pb[3] = {0, 0, 0};
    bool tree = false;
};
struct LevelOut {
    int block = -1;
    std::string name, log;
    unsigned long long sig = 0;
    std::vector<View3D::LevelTri> tris;
    std::vector<uint8_t> high;
    std::vector<int> room;
    std::vector<std::vector<uint32_t>> pics;
    std::vector<LevelRoom> rooms;
    std::vector<LevelJoin> joins;
    int joined = 0, by_map = 0, cut = 0, twins = 0, edges = 0, loops = 0;
    float loop_med = 0, loop_max = 0;
};
bool door_line(const ScriptAtom& a);   // a ZONE line of a door (type 0, its 48 bytes)
int line_room_kind(const ScriptAtom& a);   // 08.11.2026 (S22e): the Room tab's kind of a Script line (3 to 7; -1: none)
struct ScnOp;

// 01.11.2026 (player: "the most user-friendly making of any mod, everything manipulated in the 3D view"): one state of a room's
// edits for undo / redo (ui_history.cpp). The script and the texts are shared by the states while they stay the same. The
// enemies are the placement panel's (where the scenario moved one, the panel's own values: enemies_panel).
struct EditSnap {
    std::shared_ptr<const std::vector<std::string>> texts;
    std::shared_ptr<const std::string> script;
    json enemies, items, pieces;
    Bytes cams;         // 01.11.2026 (4.2.12): the camera records (RoomEdit::cams)
    Bytes coll, steps;  // 01.11.2026 (4.2.13): the collision section and the footstep zones (RoomEdit::coll, steps)
    json disp;          // 06.11.2026: the player's display of the room (RoomEdit::disp)
    std::shared_ptr<const CamMesh> ccam;   // 08.11.2026 (S22g): the camera collision (RoomEdit::ccam), shared while it stays the same
    std::vector<RoomLight> lights;         // 09.11.2026 (S32): the light sources (RoomEdit::lights)
    RoomLook look;                         // 12.11.2026 (S38h): the room's look (RoomEdit::look)
    std::vector<PolyUV> polys;             // 10.11.2026 (S37): the polygons' textures (RoomEdit::polys)
    std::string what;   // the change that led away from this state (the Undo button and the status say it)
    // 01.11.2026 (player: "Ctrl+Z undoes every action in turn"): that change's number in the one history of the rooms and All
    // texts (App::hist_serial_), the editor it was made in (Undo shows it there)
    uint64_t serial = 0;
    Kind k = K_NONE;
};

// правка комнаты в приложении (ui_edit.cpp): тексты, враги, предметы, скрипт — до «Сохранить в mods»
struct RoomEdit {
    bool loaded = false;
    std::vector<std::string> texts, texts_orig;
    json enemies, items;          // записи (с copy_of — новые, removed — убранные)
    std::string script, script_orig;
    json pieces;                  // 06.10.2026: CREATE commands of the script (pieces.h), place and turn edited here
    std::string pieces_src;       // 01.11.2026: the script text the pieces are of (an edit of a piece goes into the script at once)
    json pieces_orig;             // 01.11.2026: the pieces of the game's script (As in the game of the pieces)
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.12): the room's camera records, 68 bytes each (the Cameras view, ui_cams.cpp: only the
    // eye and the target of a fixed camera change); cams_orig - the game's
    Bytes cams, cams_orig;
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.13): the room's collision as the build writes it (build_collision: 17 rows, the floors
    // and the walls; the Collision view, ui_coll.cpp) and its footstep zones (20 bytes each, no count; the Footsteps view);
    // *_orig - the game's
    Bytes coll, coll_orig, steps, steps_orig;
    // 06.11.2026 (ROOM_DISPLAY_PLAN.md R1-R4, R7): the player's display of the room (roombake.h bake_doc_new: pieces, marks,
    // rules he set) - in the history, saved by the header's Save into RoomBake/display (his studio: the mod's own data; a public
    // one's into mods\<package>\bake\display, S116); disp_saved - as last
    // saved or read, disp_on - read once
    json disp, disp_saved;
    bool disp_on = false;
    bool dirty_texts = false, dirty_enemies = false, dirty_items = false, dirty_script = false, dirty_pieces = false, dirty_cams = false;
    bool dirty_coll = false, dirty_steps = false;
    // 08.11.2026 (S22g, player: "tools to edit the collision, my added collision, in these rooms; or its automatic making and
    // its editing"): the room's camera collision (camcoll.h, ui_camcoll.cpp) - ccam as edited, ccam_orig the game's (its pack
    // or exported_rooms/collision); ccam_name - the file the mod writes (work package's collision\), ccam_from - where the
    // shown one came from, ccam_note - what the game drops of it or a later package that wins over it
    CamMesh ccam, ccam_orig;
    std::string ccam_name, ccam_from, ccam_note;
    bool ccam_mod = false;            // the work package has its file (Revert removes it)
    bool dirty_ccam = false;
    // 09.11.2026 (S32, the player: "the real light sources of the room under a filter of their own, the whole transform, the type,
    // the size of the source, the colour; by default as the mod has them"): the room's lamp table as a list (lights.h, ui_lights.cpp);
    // lights_orig - the game's; 10.11.2026 (S36): what the game takes with no lights.json of the mod - RoomBake\lights\STxxx.json
    // (Bake lights, the game's auto-types), else the disc's table (lights_disc)
    std::vector<RoomLight> lights, lights_orig, lights_disc;
    // 12.11.2026 (S38h): the room's look (lights.json "look": the shadows' strength, the painted shading, the smooth edges, the
    // reflected light); look_orig - what the game takes with no lights.json of the mod (the RoomBake file's, else none)
    RoomLook look, look_orig;
    bool dirty_lights = false;
    // 27.12.2026 (S204): the files its lights came from, as they were when read (App::lights_files); lights_at - looked at last;
    // lights_next - the last number given to a lamp (RoomLight::uid); lights_clash - a number changed here and outside too (Save says so)
    std::string lights_key;
    double lights_at = -1;
    int lights_next = 0;
    bool lights_clash = false;
    // 10.11.2026 (S37): the polygons of the room mesh with their texture changed, by rec (polygon_uv.json; ui_polyuv.cpp)
    std::vector<PolyUV> polys;
    bool dirty_polys = false;
    std::string msg;
    std::string msg_seen;         // 01.11.2026 (review): the message the view's toast shows, since msg_t (ImGui time)
    double msg_t = 0;
    std::string msg_no;           // 01.11.2026 (review): the last refusal (say_no) - the toast shows it orange while msg is it
    // 22.12.2026 (S182, the audit): a part (save_edit's number) whose file in the mod does not read, or not all of it - why ("": it
    // reads): in orange over its page and as a toast when the room is read; its Save puts that file aside (.bak) first. The game's
    // was shown without a word, and the next Save wrote it over the modder's file
    std::string bad[10];
    bool script_newer = false;    // 01.11.2026 (review): script.txt of a newer Studio - read only (its text still edits)
    // 10.10.2026: the scenario view of the script (ui_scenario.cpp), rebuilt whenever `script` changes
    ScriptImage scn_im;               // the game's script, decomposed once
    bool scn_im_ok = false;
    std::string scn_from;             // the text the model was built from
    std::vector<ScriptAtom> scn_atoms;
    Scenario scn;
    std::string scn_err;
    int scn_ev = -1;                  // the event (region) shown
    std::string scn_sel;              // the picked command ("@XXXX" / "#N"); "else:@XXXX" - the ELSE line of an IF
    bool scn_text = false;            // the script as text (hex) instead of the list
    std::string scn_tbuf, scn_tkey;   // the text of the picked message while it is edited (and whose it is)
    // 14.10.2026: the room view follows the scenario: enemies whose command differs from the game's stand where the scenario
    // puts them (offset -> their placement values before); the bytes of item zones the view was built with
    std::map<int64_t, json> scn_mirror;
    std::set<std::string> scn_open;   // 14.10.2026: scene blocks opened with More (their commands as lines)
    std::string scn_view_sig;
    // 01.11.2026 (player: "see all the sections at once and switch between the states of the room, one moment of the story and
    // another"): the room's states (room_states.h) for the script text they are of; state_view - the one the view shows
    // (-1: all of them at once)
    RoomStates states;
    std::string states_from;
    bool states_ok = false;
    int state_view = -1;
    // 15.11.2026 (S65, the audit's cleanup): the scenes over the view (S50: the scenes walked from the state shown, the one picked,
    // its step, Play) went in S54 - the events play in Display's Script; their state here went with them
    int new_in_branch = 0;   // the player's new pieces the room's start makes past its first branch (in some states only)
    // what the view shows of the script's CREATEs (the pieces' "at"): the state picked (a room with more than one); nullptr -
    // every one of them (All states)
    const std::set<int64_t>* shown_now() const {
        if (state_view >= 0 && state_view < (int)states.list.size() && states.list.size() > 1) return &states.list[(size_t)state_view].shown;
        return nullptr;
    }
    // 13.11.2026 (S53): with no step or state picked (All states, a room of one state) - every CREATE some state leaves shown
    // (a piece the game changes that none of them shows - an event's own, the safe of ST204 - only a scene shows); nullptr - none
    const std::set<int64_t>* shown_any() const {
        if (shown_now() || states.list.empty()) return nullptr;
        return &states.any;
    }
    // 01.11.2026: undo / redo (ui_history.cpp): the state as last recorded, the states before it, the undone ones; saved - what
    // the work folder holds (the * of Save to mods is "differs from it"); hist_next - the name of the next change
    EditSnap hist_now, saved;
    bool hist_on = false;
    double hist_t = -1;               // when the last change was seen: changes closer than 0.4 s are one step
    std::vector<EditSnap> undo, redo;
    std::string hist_next;
    Kind hist_k = K_NONE;             // the room's editor shown last (a change is a step of it)
    bool keep = false;                // 17.12.2026 (S166): lights pasted into it - it stays in memory (its Undo) while the studio is open
    bool unsaved() const {
        return loaded && (dirty_texts || dirty_enemies || dirty_items || dirty_script || dirty_pieces || dirty_cams || dirty_coll || dirty_steps ||
                          dirty_ccam || dirty_lights || dirty_polys);
    }
};
// 01.11.2026 (review: "a refusal shows white"): a command that did nothing says why - the view's toast orange and longer
inline void say_no(RoomEdit& E, const std::string& why) { E.msg = E.msg_no = why; E.msg_seen.clear(); }
// (S182) the file of a part that does not read (RoomEdit::bad)
inline void part_bad(RoomEdit& E, int what, const char* file, const std::string& why) {
    E.bad[what] = std::string(file) + " of the mod does not read (" + (why.empty() ? std::string("not JSON") : why) + "): the game's is shown. Save keeps that file as " + file + ".bak";
}
// 16.12.2026 (S156): a double click as slow as Windows takes one (ImGui's own is 0.3 s): Camera collision's and Light sources'
// Ctrl+double click on the room's polygons (ui_camcoll.cpp)
float dbl_click_time();
std::string char_title(const LibChar& c, const Library& lib);   // a person of the catalog as the tree names it, its model ("Costume 1") (ui_tree.cpp)
std::string model_title(const LibActor& a);
// the enemies as the placement panel has them: an enemy whose command the scenario changed stands where the scenario puts it
// in E.enemies (the view shows it there) - here it has the panel's own values again (scn_mirror)
json enemies_panel(const RoomEdit& E);
std::string item_title(int id);   // an item's name as the editors show it (the marks of the disc's text as plain signs)
const char* item_group_title(int g);   // (S187) item_group's names: Weapons, Ammo... (ui_edit.cpp)
bool reset_dot(const std::string& tip);   // the arrow of a changed value at its right: true - pressed (ui_tables.cpp)
int test_stage(const std::string& stem);   // 09.11.2026 (S26): a room's stage by its name ("ST10D" - 1); -1 - not a room's
const char* scn_label(const char* en);   // 02.11.2026 (4.2 rest, F16): a Script line field's label in the UI's language (ui_scenario.cpp)
// 01.11.2026 (review): the line over a part a newer Studio's script.txt keeps read only; what Reset to game... does to a part
// kept in `file` (have: the work folder has it)
void script_newer_line(const RoomEdit& E);
std::string reset_text(bool have, const char* file);
// 08.11.2026 (S18, audit D4: colours by meaning; ui_look.cpp): orange - the main action, a pick, a switch that is on, the open tab,
// a ticked box; the rest grey; anything off - BeginDisabled
bool checkbox(const char* label, bool* v);              // ImGui::Checkbox with a light frame (an empty box was dark on dark)
bool section_header(const char* label, int flags = 0);  // a section's header: grey, an orange strip at its left
bool primary_button(const char* label, bool can);       // the main action: orange when it can run, else off as any button
void push_on_color();                                   // a switch that is on (a button's colour; pop 1)
void push_grey_header();                                // a list row that is a header, not picked (pop 1)
// 08.11.2026 (S18, audit D11: one text field): a game's text for reading - its lines, the font's signs, the game's codes as boxes
// (the mouse on one says what it does); one_line - a new line as a pilcrow (a table's row). Returns the height it took
float text_rich(const std::string& s, unsigned col, bool one_line);
bool text_codes_only(const std::string& s);       // nothing but the game's codes and spaces (voiced lines, pauses)
std::string text_codes_of(const std::string& s);  // each code of the game it holds, once ("{0800}{103C}")
// 08.11.2026 (S19, audit D5): the one hint line of moving things in the 3D views - the same words in the same order at the top
// of every editor's panel, what an editor has not left out: "Drag: move. Shift: height. Q/E: turn. <more>. Right click: <menu>."
std::string move_hint(bool height, bool turn, const char* more, const char* right);
// 10.11.2026 (S37k, the player: "this is 506... you found three cameras here, but there are many more; why only three?"):
// the game's camera handlers (ui_cams.cpp) - what a record does, and its eye and target with Regina's feet at `reg`
enum CamKind { CAMK_NONE, CAMK_FIXED, CAMK_FOLLOW, CAMK_TURN, CAMK_RAIL, CAMK_HOLD, CAMK_UNKNOWN };
int cam_kind(const uint8_t* rec);
bool cam_eval(const uint8_t* rec, const float reg[3], float eye[3], float tgt[3], int* end = nullptr);   // false: holds a view, or not decoded (end: room_vm.h vm_cam_eval)
void cam_hold_move(const uint8_t* rec, const float step[3], float eye[3], float tgt[3]);   // a holding one: her step moves it
// one view of a camera of the game (App::game_cams): the records switching to it, Regina at the middle of its zones and the
// view there - the view's drop-down, the Cameras page's list, its zones' tooltip and its right click name them alike
struct GameCam {
    std::vector<int> recs;
    int num = 0, kind = 0, level = 0, dup = 1, src = -1;   // dup: the n-th view of its number, "(2)"; src: a holding one's view
    bool edit = false, ok = false;                         // edit: a fixed one the Cameras page moves; ok: it can be looked through
    float b[4] = {0, 0, 0, 0};                             // its zones' box: x0, z0, x1, z1
    float reg[3] = {0, 0, 0}, eye[3] = {0, 0, 0}, tgt[3] = {0, 0, 0};
    int src_rec = -1;                                      // (S97) a holding one: the first record of the view it keeps (src)
    float src_b[4] = {0, 0, 0, 0};                         // and that view's zones' box
};
std::string game_cam_name(const GameCam& g, bool kind);   // "Camera 4 (2)"; kind: and what it does (" - follows Regina")
std::string game_cam_tip(const GameCam& g);               // what it does, for a tooltip
// 01.11.2026 (the player: "do not overload the interface with text"): one short dim line of the main moves, the whole list in
// its tooltip and in the (?) at its end (ui_edit.cpp)
void hint_line(const char* line, const char* all);
// 07.11.2026 (4.8, V13): the check of the shape's cut by place (ui_rooms.cpp, --shot-probe) - "ok ..." or "FAIL ..."
std::string shape_places_check();

// 01.11.2026 (STUDIO_REVIEW_1101 4.2.14): a kind of another room in the room view as the build gives it (App::fk_prepare). how:
// 0 this room's model, it wears the same pictures; 1 the kind's model, its pictures where the build puts them (kind_pics_view);
// 2 this room's model of the body (the kind's pictures find no place here); 3 the kind's model, its pictures in free places of
// the view only (the game draws it from kinds\); 4 no model to draw
struct FkDraw {
    const FileContent* src = nullptr;                          // whose model is drawn (this room's own: Loaded::c)
    uint32_t model = 0;
    int how = 4;
    std::map<uint32_t, std::pair<uint16_t, uint16_t>> remap;   // how 1, 3: tpage << 16 | clut -> the page and palette drawn
    std::string where;                                         // how 1: the build's words ("page at 640,0, palettes in row 509")
};

struct Loaded {
    FileContent c;
    std::vector<TexCrop> crops;   // все текстуры файла без повторов (меши и модели)
    bool crops_done = false;
    json enemies, items, doors, zones;   // расстановка комнаты (по запросу)
    bool placement_done = false;
    uint64_t used = 0;
    // каталог: наборы движений из других файлов на модели этого (Регина — общие, оружие, комнаты) и текстуры по частям
    std::vector<std::unique_ptr<Bytes>> ext_blocks;
    std::map<int, int> ext_set;                       // набор каталога → индекс в c.motion_sets
    std::map<int, std::vector<TexCrop>> part_crops;   // часть (модель / 10000 + меш) → её текстуры
    RoomEdit ed;
    Vram view_vram;                                   // 06.10.2026: the room's video memory with CORE's pictures (item box)
    bool view_vram_ok = false;
    // 01.11.2026 (4.2.14): the kinds of other rooms whose pictures view_vram holds (App::fk_prepare): the room and its kinds in
    // the build's order; (its room, its model) -> how it is drawn
    std::string fk_sig;
    std::map<std::pair<std::string, uint32_t>, FkDraw> fk_draw;
    // 08.11.2026 (STUDIO_REVIEW_1101 item 25): the pieces of other rooms in the view as the build gives them (App::fk_prepare):
    // "ROOM GROUP" -> its triangles (its own coordinates) with the pages and palettes the build gives them; where its pictures
    // went (the build's words; "" - no free place: the game shows it in wrong colors)
    std::map<std::string, std::vector<MTri>> fp_tris;
    std::map<std::string, std::string> fp_where;
};

class App {
public:
    bool init(SDL_Window* win, int argc, char** argv);
    void frame();
    void shutdown();
    // 22.12.2026 (S183, the audit: every start was anew - a small window in the middle of the first screen, "Pick something on the left"):
    // the studio's window as it was left (main.cpp shows it; settings ui.window: left, top, right, bottom, maximized) and the last room
    // (ui.last_room). out_of_sight - minimized, none of the views' own windows up; at_work - a build, a bake or a sound goes on
    void window_show();
    void window_note();
    bool out_of_sight() const;
    bool at_work();
    bool win_shown_ = false;
    bool busy() const {
        return lxc_.on || !lxc_.req.empty() ||   // 17.12.2026 (S166): lights pasted (a tour's idle waits for it)
               lmb_.on ||   // 16.12.2026 (S159): Light maps: all rooms (a run's end shot, a tour's idle wait for it)
               (gb_ && !gb_->done.load()) ||   // 16.12.2026 (S161): the view's light map baking (the end shot, idle wait for it)
               (gw_ && !gw_->done.load()) ||   // (S162) and a map for the game finishing behind the view's live light
               !gb_left_.empty() ||   // 21.12.2026 (S177): the maps for the game left behind, still finishing
               !shades_.empty() ||    // 26.12.2026 (S199): contact shadows baking, or not written yet
               ((sel_.k == K_LIGHTS || ((sel_.k == K_SCRIPT || sel_.k == K_DISPLAY) && scene_lamps())) && ride_wait_) ||   // 25.12.2026 (S193): the room's
               (ride_job_.valid() && ride_job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) ||          // rides looked for
               job_ != nullptr || !do_export_.empty() || do_convert_ || (lib_job_ && !lib_.ready) || !do_export_folder_.empty() || do_export_pick_ ||
               !do_hd_import_.empty() ||
               (do_test_ && test_room() != nullptr) ||   // 31.10.2026: --test-in-game waits for the doors of the rooms
               test_req_.f != nullptr || (test_here_on_ && test_room() != nullptr) ||   // 01.11.2026: a test waits for its build
               (view_mods_ && view_mod_pending_ && frame_no - view_mod_at_ <= 1) ||   // 31.10.2026: the 3D view still reads pictures of mods
               (view_mods_ && (mv_load_.waiting() > 0 || mv_gl_pending_)) ||   // 01.11.2026 (item 20): and models of mods
               (view_mods_ && mv_scanner_.busy()) ||   // 02.11.2026 (item 20, the rest): the folders of mods still looked at
               (sel_folder_ == kPageTexts && (!tx_loaded_ || !tx_import_req_.empty())) ||   // All texts: still reading
               (sel_folder_ == kPageTexLib && !tl_ready_.load()) ||   // 15.12.2026 (S142): All textures still read
               faces_reading() ||                                   // 25.12.2026 (S192): the faces still read, a face alive prepared
               (sel_folder_ == kPageMap && (map_want_ || map_busy_.load() || map_ready_.load() || !map_have_ || !map_drop_req_.empty())) ||   // 01.11.2026: the room map
               (sel_folder_ == kPageMap && map_3d_ && (map_lv_busy_.load() || (map_lv_want_ >= 0 && map_lv_.block != map_lv_want_))) ||   // 09.11.2026 (S33): a level built
               (!map_probe_.empty() && map_probe_step_ < 1000) ||   // 09.11.2026 (S27): --map-probe
               find_running_.load() ||                             // 09.11.2026 (S27): the index of the game (the keypads)
               (door_probe_step_ > 0 && door_probe_step_ < 9) ||   // 01.11.2026: --door-probe
               (door_lock_probe_ > 0 && door_lock_probe_ < 100) ||   // 02.11.2026 (4.2 batch1 F14): --door-lock
               (outline_probe_ >= 0 && outline_probe_step_ < 100) ||   // 02.11.2026 (4.2 rest, F11): --outline-probe
               (!history_probe_room_.empty() && history_probe_step_ < 100) || (multi_probe_ && multi_probe_step_ < 100) ||   // 02.11.2026 (4.2.15, 4.2.19)
               flag_probe_ == 1 ||                                // 02.11.2026 (4.2.16): --flagnames-probe
               (lights_out_step_ >= 0 && lights_out_step_ < 100) ||   // 27.12.2026 (S204): DCME_PROBE_LIGHTS_OUT
               (cams_glide_step_ >= 0 && cams_glide_step_ < 100) ||   // 29.12.2026 (S205): DCME_PROBE_CAM_GLIDE
               (tab_probe_ > 0 && tab_probe_ < 100) ||            // 02.11.2026 (4.2.18): --table-edit-probe
               (tab_merge_probe_ > 0 && tab_merge_probe_ < 100) || (tab_hist_probe_ > 0 && tab_hist_probe_ < 100) ||   // 02.11.2026 (4.2.18 rest)
               (units_probe_ > 0 && units_probe_ < 100) ||        // 02.11.2026 (4.2.22): --units-probe
               (grp_probe_ > 0 && grp_probe_ < 100) ||            // 02.11.2026 (4.2 rest, b2b_wording): --group-drag-probe
               (manip_step_ > 0 && manip_step_ < 100) ||          // 02.11.2026 (item 23, S1.0): --manip-probe
               (txj_probe_ > 0 && txj_probe_ < 100) ||            // 02.11.2026 (4.2 rest, b2b_wording): --text-line, --text-jump-probe
               (cam_keys_ >= 0 && cam_keys_step_ < 100) ||        // 02.11.2026 (4.2 batch1 F8): --cam-keys
               (coll_clip_probe_ > 0 && coll_clip_probe_ < 100) ||   // 02.11.2026 (4.2 batch1 F10): --coll-clip-probe
               scn_blk_probe_ == 1 ||                             // 02.11.2026 (4.2.17): --scn-blocks-probe
               scn_mus_probe_ == 1 || scn_chdel_probe_ == 1 ||    // 02.11.2026 (4.2 rest, b2b): --scn-music-probe, --scn-chance-del-probe
               steps_snd_probe_ == 1 ||                           // 02.11.2026 (4.2 rest, F15): --steps-sound-probe
               cheats_probe_ == 1 ||                              // 01.11.2026 (item 21): --cheats-probe
               calc_probe_ == 1 ||                                // 06.11.2026 (4.6): --disp-probe waits for the game's calculation
               (!rep_probe_.empty() && rep_probe_step_ < 100) ||   // 08.11.2026 (S23): --replace-probe
               (!mm_probe_.empty() && mm_probe_step_ < 100) ||     // 09.11.2026 (S24): --mymod-probe
               (!find_probe_.empty() && find_probe_step_ < 100) ||   // 09.11.2026 (S25): --find-probe
               (!ts_probe_.empty() && ts_probe_step_ < 100) ||     // 09.11.2026 (S26): --tstate-probe
               (!pr_probe_.empty() && pr_probe_step_ < 100) ||     // 12.11.2026 (S41): --presets-probe
               (!rc_probe_.empty() && rc_probe_step_ < 100) ||     // 12.11.2026 (S42): --repcheck-probe
               (!rt_probe_.empty() && rt_probe_step_ < 100) ||     // 12.11.2026 (S43): --retarget-probe
               (!cr_probe_.empty() && cr_probe_step_ < 100) ||     // 12.11.2026 (S44): --collroom-probe
               (!dec_probe_.empty() && dec_probe_step_ < 100) ||   // 09.11.2026 (S28): --dec-probe
               (!split_probe_.empty() && split_probe_n_ >= 0) ||   // 09.11.2026 (S29): --split-probe
        (!list_probe_.empty() && list_probe_n_ >= 0) ||       // 09.11.2026 (S31): --list-probe
        (!lights_probe_.empty() && lights_probe_n_ >= 0) ||   // 09.11.2026 (S32): --lights-probe
        (!piece_probe_.empty() && piece_probe_n_ >= 0) ||     // 10.11.2026 (S36): --piece-probe
        (!poly_probe_.empty() && poly_probe_n_ >= 0) ||       // 10.11.2026 (S37): --poly-probe
        (!yours_probe_.empty() && yours_probe_n_ >= 0) ||     // 10.11.2026 (S37c): --yours-probe
        (!zone_probe_.empty() && zone_probe_n_ >= 0) ||       // 10.11.2026 (S37c): --zone-probe
        (!mtab_probe_.empty() && mtab_probe_n_ >= 0) ||         // 11.11.2026 (S37r): --maptab-probe
        (!vcam_probe_.empty() && vcam_probe_n_ >= 0) ||       // 10.11.2026 (S37k): --view-cams-probe
        (!look_probe_.empty() && look_probe_n_ >= 0) ||       // 12.11.2026 (S38h): --look-probe
        (!layer_probe_.empty() && layer_probe_n_ >= 0) ||     // 12.11.2026 (S39): --layer-probe
        (!sp_probe_.empty() && sp_probe_n_ >= 0) ||           // 12.11.2026 (S48): --scnpages-probe
        (!play_probe_.empty() && play_probe_n_ >= 0) ||       // 13.11.2026 (S57): --play-probe
        (!grow_probe_.empty() && grow_probe_n_ >= 0) ||       // 30.11.2026 (S94): --grow-probe
        (!incam_probe_.empty() && incam_probe_n_ >= 0) ||     // 02.12.2026 (S96): --incam-probe
        (!mcam_probe_.empty() && mcam_probe_n_ >= 0) ||       // 02.12.2026 (S97): --movecam-probe
        (!csplit_probe_.empty() && csplit_probe_n_ >= 0) ||   // 02.12.2026 (S98): --camsplit-probe
        (!cmerge_probe_.empty() && cmerge_probe_n_ >= 0) ||   // 03.12.2026 (S99): --cammerge-probe
        (!dwalk_probe_.empty() && dwalk_probe_n_ >= 0) ||     // 03.12.2026 (S100): --doorwalk-probe
        (!cfill_probe_.empty() && cfill_probe_n_ >= 0) ||     // 03.12.2026 (S102): --cutfill-probe
        (!bview_probe_.empty() && bview_probe_n_ >= 0) ||     // 03.12.2026 (S103): --bakeview-probe
        (!sm_probe_.empty() && sm_probe_n_ >= 0) ||           // 09.12.2026 (S113): --smooth-probe
        (!cside_probe_.empty() && cside_probe_n_ >= 0) ||     // 06.12.2026 (S106): --cutside-probe
        (!sfor_probe_.empty() && sfor_probe_n_ >= 0) ||       // 06.12.2026 (S106, the review): --sidesfor-probe
        (!ppoly_probe_.empty() && ppoly_probe_n_ >= 0) ||     // 05.12.2026 (S104): --piecepolys-probe
        (!pb_probe_.empty() && pb_probe_n_ >= 0) ||           // 09.12.2026 (S116): --packbake-probe
        (!emn_probe_.empty() && emn_n_ >= 0) ||               // 10.12.2026 (S118): --emnoise-probe
        (!dbl_bake_.empty() && dbl_bake_n_ >= 0) ||           // 21.12.2026 (S180): --doubles-bake
        (!lbody_list_.empty() && lbody_n_ >= 0) ||            // 21.12.2026 (S181): --late-body-list
        (!modes_probe_.empty() && modes_probe_n_ >= 0) ||     // 13.12.2026 (S124): --modes-probe
        (!mr_probe_.empty() && mr_probe_n_ >= 0) ||           // 13.12.2026 (S127): --mods-read-probe
        (!ds_probe_.empty() && ds_probe_n_ >= 0) ||           // 14.12.2026 (S132): --dino-start-probe
        (!qu_probe_.empty() && qu_probe_n_ >= 0) ||           // 14.12.2026 (S133): --queue-probe
        (!lift_probe_.empty() && lift_probe_n_ >= 0);         // 14.11.2026 (S60): --lift-probe
    }
    int idle_frames = 0;   // кадров подряд без работы (снимок — когда итог уже нарисован)
    bool quit = false;
    std::string shot_path;   // проверка без человека: --shot <png> после N кадров
    int shot_after = 0;
    std::string snap_path;   // 07.11.2026: a picture of the studio at this frame (a --shot check: --panel-probe), then cleared
    bool edit_probe_ = false;   // --edit-probe: правка мышью без человека (метка 0 → экран → пол, сдвиг на 1 м), отчёт рядом со снимком
    bool slow_mods_ = false;    // 31.10.2026 --slow-mods: the 3D view reads pictures of mods one per frame in a checking shot too
    int frame_no = 0;
    void on_drop(const char* path);
    void pop_render(bool shoot);   // 06.11.2026: the views' own windows drawn (main.cpp; --pop-probe: their pictures, pop.txt)
    int names_only(int argc, char** argv);   // --names: mods\names.txt без окна (сборка пакета игры, rebuild.ps1)
    int lamp_walk(int argc, char** argv);    // 25.12.2026 (S197) --lamp-walk: checks, no window (ui_ride.cpp)

private:
    SDL_Window* win_ = nullptr;
    Settings set_;
    std::string exe_dir_;
    // автоматизация для проверок: --do-export NAME|all, --do-convert, затем снимок/выход после работы
    std::string do_export_;
    bool do_convert_ = false;
    // 06.10.2026: --export-folder <key> (a folder of the tree: sec:weapons, characters/dinos, sound/songs...) and --export-pick
    // (what --select/--item picked) - Export of the picked thing, as the button does
    std::string do_export_folder_;
    bool do_export_pick_ = false;
    fs::path settings_dir_;
    // 03.12.2026 (S103, the review): where Ask the game keeps its bakes, places and answers; empty - settings_dir_\calc (a probe:
    // its own folder, the player's left as they are)
    fs::path calc_home_;
    fs::path calc_home() const { return calc_home_.empty() ? settings_dir_ / "calc" : calc_home_; }
    Disc disc_;
    std::string disc_err_;
    std::map<const DiscFile*, std::unique_ptr<Loaded>> cache_;
    uint64_t use_clock_ = 0;
    Sel sel_, built_;
    std::string info_;   // что выбрано — для строки состояния
    // 3D
    View3D v3d_;
    bool anim_play_ = true;
    float anim_time_ = 0;
    Uint64 last_ticks_ = 0;
    // 2D
    unsigned img_tex_ = 0;
    int img_w_ = 0, img_h_ = 0;
    float img_zoom_ = 0, img_x_ = 0, img_y_ = 0;   // zoom 0 — вписать при показе
    // звук
    Audio audio_;
    std::vector<int16_t> pcm_;
    int pcm_ch_ = 1, pcm_rate_ = 44100;
    double play_from_ = 0;   // откуда играть (секунды)
    // видео
    std::vector<StrFrame> vframes_;
    int vshown_ = -1;
    double vtime_ = 0;
    bool vplay_ = false;
    // выгрузка / конвертация
    std::unique_ptr<std::thread> job_;
    ExportLog log_;
    ConvertReport conv_;
    bool job_is_convert_ = false;
    bool show_errors_ = false;
    bool errs_max_ = false, errs_restore_ = false;   // (S64) the report window: Full window; back to its place and size
    float errs_pos_[2] = {0, 0}, errs_size_[2] = {0, 0};   // (S64) its place and size before Full window
    std::string errs_text_;                          // (S64) the report as one text (its box shows it, Copy all copies it)
    std::string status_;
    // проверки без человека
    std::string start_select_, start_item_;
    bool no_cull_ = false;
    int script_sel_ = 0;

    void load_settings();
    void save_settings();
    void open_image(const std::string& path);
    Loaded* load(const DiscFile* f);
    void ensure_crops(Loaded& L);
    void ensure_placement(Loaded& L);
    void select(const Sel& s);
    void build_selection();
    void free_image();
    void set_image(int w, int h, const uint32_t* px);
    void apply_pose(const FileContent& c, const ActorPart& a, const MotionSet& ms, const Motion& mo);
    std::string describe(const FileContent& c);
    // каталог диска без повторов (library.h) — строится в своём потоке после открытия образа
    Library lib_;
    std::unique_ptr<std::thread> lib_job_;
    std::atomic<int> lib_done_{0}, lib_total_{0};
    std::map<const DiscFile*, std::vector<int>> lib_fx_, lib_ins_;   // уникальные эффекты / инструменты по первому файлу
    void start_library();
    // 06.10.2026 (player: "an added enemy comes once; killed - never again; like items"): flags the whole game uses (built
    // after the catalog, same thread) - a new item / enemy gets a free one when added, kept in its json, so it stays put
    std::atomic<bool> flags_ready_{false};
    std::set<int> flags7_, flags45_;
    int flags_bits7_ = 512;
    json core_item_;                                   // 01.11.2026: the disc's common box item (PlacementCtx), with flags_ready_
    Bytes core_item_b_;                                // its 44 bytes (the limits count as the build does)
    uint32_t stage_kinds_[10] = {};                       // per stage: bit k - kind k has behaviour code (placement.h)
    int new_flag(bool enemy);                             // -1: not ready / none free
    std::set<int> flags_used(bool enemy);                 // 01.11.2026: what new_flag picks around (the game and every mod)
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.16): flags by name instead of two numbers (ui_flags.cpp). Every use of each flag in the
    // game - the items' taken flags, the enemies' death flags (rooms and stage rosters), the door locks, the flag lines of every
    // room's script - read in the catalog's thread after the flags (fdict_ready_); a flag is named by its first use ("Med Pak
    // taken, ST103"), unused ones "free". The modder's own names: flags.json of the work folder (notes: no undo step)
    struct FlagUse { uint8_t how = 0; int16_t sub = -1; int zone = -1, a = -1, b = -1; std::string room; };
    std::map<int, std::vector<FlagUse>> fdict_;           // bank * 1000 + bit -> its uses, the telling ones first
    int fdict_bits_[16] = {};                             // the bits of each bank (the program's table; 0 - unknown)
    std::atomic<bool> fdict_ready_{false};
    double fdict_ms_ = 0;                                 // how long it took (the probe says)
    std::map<int, std::string> flag_names_;               // flags.json: bank * 1000 + bit -> the modder's name
    fs::path flag_names_at_;                              // the folder it was read from (another work folder: read again)
    std::string flag_names_err_;
    // 02.11.2026 (b2 fixes, findings 4 and 9): the whole file as read (a rename changes only its own key, after reading the file
    // again when its size or time changed), that size and time; names typed with no work folder yet ("" - erased), written into
    // the first one met
    json flag_names_doc_;
    uint64_t flag_names_sig_ = 0;
    std::map<int, std::string> flag_names_wait_;
    char flag_find_[64] = {}, flag_name_buf_[96] = {};
    int flag_bank_ = -1, flag_name_key_ = -1;             // the picker's bank; the flag the Name box is open for
    bool flag_name_focus_ = false;
    void fdict_build();                                   // in the catalog's thread
    void flag_names_sync();                               // every frame: flags.json of the work folder, read once per folder (again when changed)
    fs::path flag_names_dir() const;                      // that work folder; empty - none (no base and no mods folder)
    void flag_names_load(const fs::path& w);              // flags.json of w into flag_names_doc_ and flag_names_
    bool flag_names_save(const std::map<int, std::string>& ch);   // names set ("" - erased); false: not written (flag_names_err_ says why)
    std::map<int, std::string> flag_hay_;                 // the picker's search: each row's words (made when it opens)
    std::set<int> flag_mod_used_[2];                      // flags_used(false / true) of this frame (flag_mod_frame_)
    int flag_mod_frame_[2] = {-1, -1};
    std::string flag_use_text(const FlagUse& u, bool name = false);   // name: as a flag's name (a noun: "ST100, event 6"), else as a use
    std::string flag_name(int key);                       // "" - no use and no name of the modder (the numbers stay)
    std::string flag_title(int key, bool* is_free = nullptr);   // the name shown (02.11.2026: the other uses only in its tooltip)
    // 02.11.2026 (4.2 rest, b2b fixes): a key item flag of bank 11 by its item, with the room of its first use where items of one
    // name hold several bits ("ID Card, ST10B"; the item's number while that is shared too); "" - no item holds it. Read once a
    // disc, once the flags' uses are read (open_image clears it)
    std::map<int, std::string> key_flag_titles_;
    std::string key_flag_title(int bit);
    // 02.11.2026 (b2 fixes, finding 16): the room signals (bank 3) the shown room uses (its lines as edited; once a frame)
    std::set<int> flag_sig_here_;
    int flag_sig_frame_ = -1;
    const std::set<int>& flag_signals_here();
    std::string flag_tip(int key);                        // every use, then "Flag 7/12"
    bool flag_pick(const char* label, int& key, int bank_lo, int bank_hi, int bits, float w);   // the picker; true - changed
    bool flag_name_box(int key);                          // the Name box of a flag (flags.json); true - saved
    int flag_probe_ = 0;                                  // --flagnames-probe: 1 running, 2 done (<shot>.flagnames.txt)
    int flag_probe_open_ = 0, flag_pick_n_ = 0;           // --flag-open N: the N-th picker of a frame opens for the shot
    void flag_probe_tick();
    // 02.11.2026 (4.2.16): what an address of a script line is in its room: a piece's mesh group (the Pieces list's number), a
    // motion of the catalog (its name, as the tree and names.txt), a model (who); "" - not found, the address stays
    std::string scn_ptr_name(const FileContent& c, const ScriptAtom& a, const ScnField& f, uint32_t v);
    void make_new(json& c, bool items);                   // a new copy: its own flag, seen, a real item
    // 06.10.2026: an enemy is a look (kind + model + the picture it wears) with a role (enemy / scene) and a raptor's temper
    void enemy_look_role(Loaded& L, json& e, bool& changed);
    bool enemy_record_look(Loaded& L, const json& o, uint64_t& key, uint64_t& look, int& nmot);
    // 01.11.2026: every look of the game once (the enemy drop-down, Add here of the 3D view); a record takes one with a role
    // (enemy: hunts and fights; people stay as the game has them) and a variant
    struct EnemyLook { int kind = 0; uint64_t key = 0, look = 0; std::string name; const LibSpecies* full = nullptr; };
    std::vector<EnemyLook> enemy_looks();
    void enemy_apply_look(Loaded& L, json& e, const EnemyLook& l, bool enemy, int variant);
    std::map<std::pair<const DiscFile*, uint32_t>, std::pair<bool, uint64_t>> look_cache_;   // (room, model) -> its look
    int ext_set(Loaded& L, int lib_set);                 // индекс набора каталога в L.c.motion_sets (−1 — нет)
    const std::vector<TexCrop>& part_crops(Loaded& L, int part);
    // панели
    void top_bar();
    void tree();
    // 08.11.2026 (STUDIO plan item 23, the Room view, its first part): the left column's tabs Library | Room; Room - the Outliner
    // of a room (every object by kind, a row opens its sheet with it picked); a click on a model in the 3D view picks it in its
    // own sheet (room_jump: the pick is made once that sheet's view is up, viewport_edit)
    void left_column();
    void room_outliner();
    void room_jump(const DiscFile* f, int what, int idx);
    bool room_tab_ = false;
    // 11.11.2026 (S37r, the player: "take the map out on its own now: I page through every time to get to the map and pick a room
    // on it"): a third tab, Map - the Room map in one click (Ctrl+M too), its rooms by block on the left. ltab_shown_: the tab the
    // bar shows (0 Library, 1 Room, 2 Map; it was S18 D4's room_tab_shown_), ltab_asked_: the tabs asked of the bar (a bit a tab)
    // not shown yet; map_tab_: the Map tab wanted - on when the map comes up (any way), off when it goes or another tab is clicked;
    // map_page_was_: the map was up the frame before
    int ltab_shown_ = 0, ltab_asked_ = 0;
    bool map_tab_ = false, map_page_was_ = false;
    float ltab_rect_[3][4] = {};   // the tabs on the screen (x0, y0, x1, y1; --maptab-probe clicks them)
    void map_open();     // the Map tab, the Room map in the view (read again unless it is up)
    void map_column();   // the Map tab: the map's blocks, their rooms (a click opens one; a block's name puts the map on it)
    char map_find_[64] = "";
    int map_list_hov_ = -1, map_fit_block_ = -1;   // a row's room under the mouse (lit on the map); the block to put the map on
    std::string mtab_probe_, mtab_log_;   // --maptab-probe <dir> (checks): Ctrl+M, a row lit and clicked, the tabs, a block's name
    int mtab_probe_n_ = -1, mtab_probe_fail_ = 0, mtab_probe_t_ = 0;
    double mtab_probe_s_ = 0;
    float mtab_probe_row_[4] = {}, mtab_probe_blk_[4] = {}, mtab_probe_zoom_[3] = {};
    void mtab_probe();
    const DiscFile* room_tab_f_ = nullptr;
    char room_find_[64] = "";
    const DiscFile* jump_f_ = nullptr;
    int jump_what_ = -1, jump_idx_ = -1;   // 0 enemies, 1 items, 2 pieces
    bool edit_model_click(Loaded& L, int what, float mx, float my);   // a click on the view of an edit sheet: the model there (false: none)
    std::string room_probe_, room_log_;   // --room-probe <dir> (checks)
    int room_probe_n_ = 0;
    void room_probe(Loaded& L, int what);
    // 08.11.2026 (S22a, D8, PLAN_43 S2-S4): the room on one screen - whatever of it the view shows is picked there on any of its pages
    // (the marks of the other kinds with their eye on, the models of actors, items and pieces, the zones of doors and zones); another
    // kind's thing opens its page with it picked (its panel: the inspector). The Room tab (the Outliner) - the one list of the room
    struct RoomHit { int kind = -1, idx = -1; std::string key; int pt = -1; };   // kind: 0 actors, 1 items, 2 placed pieces, 3 doors,
                                                                     // 5 lights, 6 effects and sounds (S22b: the Script's lines with a
                                                                     // place); idx: a record; 3-6 - the line's atom, key - its scn_key;
                                                                     // 4 zones, S22c: 7 cameras, 8 collision, 9 footsteps (idx: see kRoomShot)
                                                                     // S22e: pt - the Script page's point of its line (-1: its zone)
    struct DzRow { int atom = -1; std::string key, title; bool dim = false; int n = 0; };   // a door's or zone's line as the Script
                                                                                   // says it (dim: S22c, a wall off; n: S22f, a scene's keys)
    struct DzTitleCache { const DiscFile* f = nullptr; std::string src; bool ready = false; std::vector<DzRow> rows;
                          int lang = -1; bool lib = false, fd = false; };   // S22e: made again for the language, names ready
    DzTitleCache dz_tcache_[2];                                      // 0 zones, 1 doors (made again when the script changes)
    void room_open(const DiscFile* f);                               // a room picked in Library or on the map: the Room tab, its page
    // 15.11.2026 (S65, the audit's A1: "a room always opens on Actors"): the page a room opens on - the one the last room was on
    // (settings ui.room_page; none, or the room has no such page - Actors). A checking run (--shot) opens on Actors as before,
    // but for DCME_PROBE_ROOM_PAGE (ui.cpp)
    Kind room_page_for(const FileContent& c) const;
    void room_page_note(Kind k);                                     // a room's page now up: kept for the next room
    bool room_page_on_ = true;
    bool room_hit(Loaded& L, int active, float mx, float my, RoomHit& h);   // what of the room is at the view's point (active: the page)
    void room_pick(Loaded& L, int active, const RoomHit& h);         // it picked (another kind: its page opened)
    bool room_mark_at(Loaded& L, int active, float mx, float my, int& kind, int& idx);   // a mark of another kind (its eye on)
    bool edit_model_hit(Loaded& L, float mx, float my, int& kind, int& idx);           // the model of an actor, item or piece
    std::vector<char> room_live(Loaded& L, int what);                // the records the view shows (not removed; pieces: placed, in state)
    bool room_row_live(Loaded& L, int what, int i);
    void room_row_click(Loaded& L, int what, int i);                 // a row of the Room tab (Ctrl, Shift as the lists')
    void room_lines_others(Loaded& L, int active, std::vector<float>& lines);   // the other kinds' marks (their eye on), dim
    void room_pick_dz(Loaded& L, bool doors, const std::string& key);           // a door or zone picked: its page
    void dz_lines(Loaded& L, bool doors, std::vector<float>& lines, const float* col, int hov, const float* hcol);   // hov: an atom
    bool dz_titles(Loaded& L, bool doors, std::vector<DzRow>& out);  // the lines as the Script says them (false: the script not read)
    std::string room_title(Loaded& L, int kind, int idx);            // the name of the thing (idx: a record, or a line's atom)
    void room_hov_name(float x0, float y0, float x1, float y1, float ax, float ay);   // room_hov_t_ at the mouse (ax, ay), in the view
    bool room_layer_[12] = {true, true, true, true, false, true, true, false, false, false, false, true};   // the eyes: 0 actors,
                                                                         // 1 items, 2 pieces, 3 doors, 4 zones, 5 lights (the Script's
                                                                         // lines), 6 effects and sounds, 7 cameras, 8 collision,
                                                                         // 9 footsteps (S22c: off at first), 10 the camera collision
                                                                         // (S22g, off at first), 11 the light sources (S32, on)
    int room_hov_k_ = -1, room_hov_i_ = -1;                          // the thing of another kind under the mouse (yellow, named)
    int room_list_k_ = -1, room_list_i_ = -1;                        // the Room tab's row of another kind under the mouse
    int rd_hov_k_ = -1, rd_hov_i_ = -1;                              // (S22e) the Script drawer's line under the mouse: the next
    std::string rd_hov_key_;                                         // frame's room_list_* (a door or zone line: its dz_list_hov_)
    int room_open_kind_ = -1;                                        // the kind the Room tab opens once (a pick in the view)
    std::string room_hov_t_, dz_list_hov_, room_seen_;               // its name; the Room tab's door or zone row under the mouse (its
                                                                     // page open); the pick the Room tab showed its row of
    std::string rv_probe_, rv_log_;                                  // --room-view-probe <dir> (checks, S22a)
    int rv_probe_n_ = 0;
    void rv_probe();
    // 08.11.2026 (S22b, D8, PLAN_43 S5-S6): the Script's lines with a place in the room - lights (5), effects and sounds (6) - are
    // rows of the Room tab and marks in the view of the room's pages (a click: Script with the line picked). The Script drawer: the
    // room's events and lines under the view of a room's page (the status bar's Script, Ctrl+J); on the Script page the lines are
    // edited there and the panel shows the picked line's fields; on the other pages they are to look at (a click opens one in Script)
    bool sl_rows(Loaded& L, int kind, std::vector<int>& out);       // the atoms of kind 5 or 6 (false: the script not read)
    static bool sl_point(const ScriptAtom& a, float& x, float& y, float& z);   // its place
    bool sl_titles(Loaded& L, int kind, std::vector<DzRow>& out);   // as the Script says them
    bool line_titles(Loaded& L, const std::vector<int>& rows, DzTitleCache& C, std::vector<DzRow>& out);   // (made again when the
                                                                     // script changes)
    DzTitleCache sl_tcache_[3];                                      // 0 lights, 1 effects and sounds, 2 event shots (S22c)
    void room_pick_line(Loaded& L, const std::string& key);         // a line picked: the Script page with it, in sight
    bool drawer_page();                                              // a room's page with a view the drawer goes under
    void drawer_grip(float x, float y, float w, float gap, float dh, float lo, float hi);   // the drawer's top edge
    bool scn_drawer_on_ = false, drawer_hov_ = false, scn_drawer_edit_ = false;   // open; the mouse over it; its lines rebuilt the
                                                                     // model this frame (the panel's fields wait a frame).
    // 16.11.2026 (S73, the player: "Remove"): no button and no key open the drawer now - scn_drawer_on_ is set by the old checks only
    std::string scn_open_key_;                                       // a line clicked in the drawer of another page: opened next frame
    float drawer_h_now_ = 0, drawer_view_h_ = 0;                     // its height, the view's over it (checks)
    std::string rd_probe_, rd_log_, rd_row_key_;                     // --room-drawer <dir> (checks, S22b)
    int rd_probe_n_ = 0;
    float rd_row_xy_[2] = {-1, -1};                                  // the drawer's third line on another page (the probe clicks it)
    void rd_probe();
    std::string one_probe_, one_log_;                                // --one-timeline <dir> (checks, S22b2) with --item script --scn-sub N
    int one_probe_n_ = 0;
    void one_probe();
    // 08.11.2026 (S22c, D8, PLAN_43 S7): Cameras (7: the fixed cameras' views, idx - a view's first record; the event shots 0x2E,
    // 0x4C - lines of the Script, idx kRoomShot + its atom, key its scn_key), Collision (8: floors, then walls; idx (wall << 20) |
    // (row << 12) | i) and Footsteps (9: zones; idx - a zone) are rows of the Room tab and marks in the view of the room's other
    // pages (their eye on; off at first); a click on one opens its page with it picked (a shot: Script with its line). Their own
    // pages stay as they were
    static constexpr int kRoomShot = 1 << 20;
    bool layer_rows(Loaded& L, int kind, std::vector<DzRow>& out);   // its rows (false: not a room)
    void layer_pick(Loaded& L, int kind, int idx, bool look = true);   // picked: its page with it (a camera: look - through it)
    bool layer_sel(Loaded& L, int kind, int idx);                    // the pick of its page
    void cams_rows(Loaded& L, std::vector<DzRow>& out);
    void cams_marks(Loaded& L, int hov, const float* col, const float* hcol, std::vector<float>& lines);
    void cams_mark_pts(Loaded& L, std::vector<float>& out);          // id, x, y, z: the views' eyes and targets, the shots'
    bool cams_zone_hit(Loaded& L, float mx, float my, int& view, std::vector<int>* all = nullptr);   // the zone of a fixed camera at
                                                                     // the view's point: its view (S22e, all: every view there)
    bool cams_mid(Loaded& L, int idx, float g[3]);                   // a record's zone middle, a shot's eye (checks)
    void coll_rows(Loaded& L, bool zones, std::vector<DzRow>& out);
    void coll_marks(Loaded& L, bool zones, int hov, const float* col, const float* hcol, std::vector<float>& lines);   // col: floors'
    bool coll_hit(Loaded& L, bool zones, float mx, float my, int& idx, std::vector<int>* all = nullptr);   // (S22e) all: every record
                                                                     // there, the nearest first
    bool coll_mid(Loaded& L, bool zones, int idx, float g[3]);       // its middle (checks)
    struct LayerCache { const DiscFile* f = nullptr; Bytes key; int lang = -1; std::vector<DzRow> rows; };
    LayerCache layer_cache_[3];                                      // the rows of 7-9 (made again when their bytes change)
    void ccam_marks(Loaded& L, int hov, const float* col, const float* hcol, std::vector<float>& lines);   // (S22g) the camera
                                                                     // collision's edges in another page's view (hov: a part)
    int layer_cam_ = -1;                                             // the camera looked through when the marks were drawn
    std::string lp_probe_, lp_log_;                                  // --layers-probe <dir> (checks, S22c)
    int lp_probe_n_ = 0;
    void lp_probe();
    // 08.11.2026 (S22d, PLAN_43 S8, ux 3.5 and 5.3): one right-click menu in every view of a room - the page's own items, then Add
    // here with the other kinds at the point (room_add_menu); a pick of another page's kind is asked of that page (room_add_, the
    // page opened), which does it its own way once it is up, as its own menu does (room_add_due). The "+" of a group of the Room
    // tab: one of that kind at the floor the view looks at (an enemy or an item follows the mouse then, until a click); a group's
    // right click: Add, Pick all, Show only this, Export. Ctrl+click on an eye: only that layer (again: the eyes as they were)
    struct RoomAdd {
        const DiscFile* f = nullptr;
        Kind k = K_NONE;            // the page that does it
        int what = -1;              // 0 an enemy (look), 1 an item (id), 3 a Script line (op), 4 an enemy's scene (id: its kind),
                                    // 8 a floor (id 0) or a wall (id 1), 9 a footstep zone (id 2); -1 an action of the page (act:
                                    // 'P' paste at the point, 'V' the Script's paste, 'A' pick all)
        EnemyLook look;
        int id = -1;
        const ScnOp* op = nullptr;
        char act = 0;
        float at[3] = {0, 0, 0};
        bool floor = false;
        bool follow = false;        // (the "+") an enemy or an item follows the mouse until a click
        bool mid = false;           // (the "+") at the floor the view's middle looks at once the page is up (room_add_mid)
        int frame = -1;
    };
    RoomAdd room_add_;
    bool ra_plus_ = false;                                           // the "+" list is drawn (room_add_ask: mid, follow)
    int ra_open_ = -1;                                               // (--room-add-probe) opens the "+" of a kind, 100 + kind its right click
    void room_add_mid(const Loaded& L, RoomAdd& a);                  // its point from the view now (a.mid)
    int scn_into_back_ = -1;                                         // the Script view's Add to while another page's line goes in
    void room_add_menu(Loaded& L, int head, const float at[3], bool on_floor);   // head: 0 nothing, 1 a line, 2 "Add here"
    void room_add_items(Loaded& L, int kind, const float at[3], bool on_floor);  // the list of one kind (Room tab kinds 0-9)
    // 22.12.2026 (S187, the audit 4.7: "one row Add on every page, one rule"): room_plus_items - the list of the Room tab's "+";
    // room_add_row - a page's row Add with it (a floor and a wall, a footstep zone - as buttons), under its hint line. A click: at the
    // floor the view looks at; the right click in the view: there. A door or a zone added from its own page is picked there again
    // (scn_page_back_: the page that asked; scn_page_go_: its line is in, back there)
    void room_plus_items(Loaded& L, int kind);
    void room_add_row(Loaded& L, int kind);
    void coll_add_row(Loaded& L, bool zones);
    bool lights_fit_asked(Loaded& L, int id);   // the "+" of Light sources with polygons picked: fitted to them, as the page's Add
    Kind scn_page_back_ = K_NONE, scn_page_go_ = K_NONE;
    void room_add_ask(Loaded& L, const RoomAdd& a);                  // its page does it (opened if another)
    bool room_add_due(const Loaded& L, Kind k);                      // a request for this page (an old one is dropped)
    void room_paste_item(Loaded& L, const float at[3], bool on_floor);   // Paste here of what another page pastes (ui_coll.cpp)
    void scn_add_items(Loaded& L, int kind, const float at[3], bool on_floor, bool here);   // the Script's lines with a place: kind
                                                                     // -1 by categories, 3-7 a group's; here - the Script page's menu
    void coll_add_items(Loaded& L, int kind, const float at[3], bool flat);   // 8 a floor and a wall, 9 a footstep zone, -1 both
                                                                     // (flat: a group's list; else the menu's rows)
    bool room_solo_back_[12] = {};                                   // the eyes before Ctrl+click showed one layer (room_solo_k_)
    int room_solo_k_ = -1;
    void room_solo(int kind);
    std::string ra_probe_, ra_log_;                                  // --room-add-probe <dir> (checks, S22d)
    int ra_probe_n_ = 0;
    void ra_probe();
    std::string ds_probe_, ds_log_;                                  // 14.12.2026 (S132): --dino-start-probe <dir> (checks)
    int ds_probe_n_ = 0;
    void ds_probe();
    std::string qu_probe_, qu_log_;                                  // 14.12.2026 (S133): --queue-probe <dir> (checks)
    int qu_probe_n_ = 0;
    void qu_probe();
    // 08.11.2026 (S22e, PLAN_43 S9): a click again on the same spot (under 3 px; the room, the view, its camera and the rooms' undo
    // steps as they were) picks the next thing there, "2 of 3 here: ..." in the toast. The Room view's pages (Actors ... Zones) take
    // every kind the view shows there, Script the lines of its event, Cameras its cameras, Collision and Footsteps their records
    struct RoomCycle { const DiscFile* f = nullptr; int page = -1, vw = 0, vh = 0, at = -1; float x = 0, y = 0, eye[3] = {}, tgt[3] = {};
                       uint64_t serial = 0; std::vector<RoomHit> hits; bool down = false, again = false, fresh = false; };
    RoomCycle cyc_;                                                  // again: this press is a click again (the pages leave it to it)
    std::vector<RoomHit> cyc_own_;                                   // the Script page's lines at the mouse as a click takes them
    int room_page_kind() const;                                      // the room view's page as a kind (0-5, 7-9; -1: none)
    std::vector<RoomHit> room_hits_all(Loaded& L, int page, float mx, float my);   // every thing there, as a click takes them
    bool room_hit_picked(Loaded& L, const RoomHit& h);               // it is the pick now
    void room_cycle(Loaded& L, bool hov, float x0, float y0, bool after);   // before the page (the press), after it (let go)
    float view_img_[2] = {-1, -1};                                   // the room view's image corner on the screen (probes)
    int room_menu_n_ = 0;                                            // (S37m) the room view's right-button menu opened (probes)
    int tcache_builds_ = 0;                                          // the titles made again (line_titles, layer_rows; checks)
    std::string pl_probe_, pl_log_;                                  // --polish-probe <dir> (checks, S22e)
    int pl_probe_n_ = 0;
    int pl_row_want_ = -1, pl_row_atom_ = -1;                        // the Script drawer's line of that kind (line_room_kind) seen,
    float pl_row_xy_[2] = {-1, -1};                                  // its middle on the screen
    void pl_probe();
    std::string crawl_dir_, crawl_log_;                              // --ui-crawl <dir> (checks, S22f): real clicks on the Room tab (ui_crawl.cpp)
    int crawl_n_ = 0;
    void crawl_tick();
    void crawl_feed();
    void tour_tick();   // 16.11.2026 (S75; checks, the tutorials' pictures): DCME_TOUR=<script> with --shot (ui_crawl.cpp)
    void tour_feed();
    std::wstring flt_;                                    // фильтр, в нижнем регистре
    std::string start_filter_, start_open_;               // проверки без человека: --filter, --open characters,regina
    float look_[3] = {0, 0, 0};                           // --look x,z,half (mm): a room view fitted to that spot
    bool look_on_ = false;
    float view_eye_[6] = {0, 0, 0, 0, 0, 0};            // 13.12.2026 (S125c): --view-eye - a room view from that eye to that spot
    bool view_eye_on_ = false;                          // (mm of the room, Y down)
    float regina_req_[4] = {0, 0, 0, 0};                  // --view-regina x,y,z,degrees: View as Regina there (checks)
    bool regina_on_ = false;
    bool fmatch(std::initializer_list<std::string> parts) const;
    bool section(const char* key, const char* folder, const char* en, const char* ru, const ExportReq* req = nullptr);
    // 06.10.2026: export of what is picked. A folder of the tree (section or group) is picked by its key - what it holds is
    // gathered while the tree is drawn (the filter applies); an item - its request is set when it is picked
    std::string sel_folder_;
    std::map<std::string, ExportReq> folder_req_;
    bool folder_branch(const std::string& key, const char* id, const std::string& label, const std::string& hint, const ExportReq& req);
    ExportReq pick_req_;
    int last_actor_ = -1;                                // 08.10.2026: the model picked last - a common motion goes out with it
    ExportReq motions_req(const std::vector<int>& mots, int owner, const std::string& what, const std::string& tag);   // these motions with a model
    std::string anim_open_;                              // --anim-open <character>: picked in the tree, the pack list open (--shot)
    ExportReq item_req(const Sel& s);                    // the default request of a picked item
    void pick_folder(const std::string& key);
    void export_menu(const ExportReq& r);                // the right-click menu of a node: Export (what and how many)
    const ExportReq* picked_req();                       // what "Export selected" takes now (nullptr - nothing)
    void start_export_req(const ExportReq& r);
    std::string tex_dir(const DiscFile* f, int part);    // where a picture of this model / mesh / room goes under source
    // (S192) the same of this texture of the file f, under its own name (convert_tex.h texture_home): textures/<FILE> when that name is not its
    // own in the model's folder
    std::string tex_home(const std::string& dir, const DiscFile* f, const TexCrop& c) const;
    void tree_char(int ci);                              // (S141) one row: its model with its textures; under it models, motions
    void tree_model(int ai);
    void tree_motions(const LibActor& on, const std::vector<int>& mots, const char* id, const char* en, const char* ru,
                      const ExportReq& req);   // req - what Export of the motions takes (the model that carries them / the scene)
    void tree_mesh(int i);
    // 31.10.2026 (player 10.10: "a texture folder picked - a grid of thumbnails on the right, one texture - it alone on the right;
    // the 3D view in the middle does not close", ui_textures.cpp): Sel{f, K_PTEX, part, -1} - the grid of the owner's textures
    // next to its 3D view, b >= 0 - one texture
    std::vector<int> owned_crops(Loaded& L, const DiscFile* f, int part);   // the textures of this part's grid (its owner's; S141: a room's twin's)
    void tex_panel(Loaded& L);
    // 15.12.2026 (S142, the player: "all the textures to be looked at in one place, clicked, and nothing would take me anywhere: a
    // library of the textures by filters - the characters, the rooms' textures, all the UI textures and so on"): Library > textures
    // - All textures (ui_textures.cpp view_texlib): every texture of the game once (under its owner, Library::tex_owner, in
    // Library's order), the items' and the screens' pictures, the Interface's; read in the background (texlib_start, ui_tree.cpp)
    // the first time the page is up; a click picks one there (Replace... at the top takes it), nothing else changes
    struct TlItem {
        int group = TL_CHARS;            // its filter
        std::string where, owner;        // its owner as Library names it (Regina, ST100, DOOR00...); Library::tex_owner's key ("" - a picture)
        std::string label;               // the texture's file name, the picture's name
        const DiscFile* f = nullptr;     // the file it is in (a texture: its owner's)
        int part = -1;                   // a texture: the owner's part (a model; 10000 + a mesh); a picture: its index in f's images
        std::string ui;                  // an Interface picture: its id
        TexCrop c;                       // the picture (a screen's made smaller: the whole one is read when it is picked)
        int w = 0, h = 0;                // its size in the game
    };
    std::vector<TlItem> tl_items_;
    std::unique_ptr<std::thread> tl_job_;
    std::atomic<bool> tl_ready_{false}, tl_stop_{false};
    std::atomic<int> tl_done_{0}, tl_total_{0};
    int tl_group_ = -1;                  // the filter (-1: all)
    char tl_find_[64] = "";
    int tl_pick_ = -1, tl_scroll_to_ = -1, tl_req_of_ = -2, rep_tl_ = -2;   // rep_tl_: the pick rep_refresh last looked at
    bool tl_top_ = false, tl_start_done_ = false;
    const DiscFile* tl_want_f_ = nullptr;   // (S147) texlib_show: the picture to pick when the list is read (its file, its index)
    int tl_want_part_ = -1;
    Sel tex_grid_keep_;                  // (S147) < Textures pressed on this grid: its one texture is not opened again
    // 15.12.2026 (S144, the player: "make the gallery tiled after all, so there is no strip of tiny pictures; and switchable: a
    // list, tiles"; "the tiles' size adjustable - a slider from x1, as now, up to x10"): 0 List (a row a picture: its owner, its
    // name, its size), 1 Tiles (a grid across the page, its owner and its size under each); the size of each, x1 .. x10 (Tiles x1
    // - S142's cell, 88 px; List x1 - a 44 px picture; the slider, Ctrl + wheel) - settings.json ui "tl_view", "tl_scale"
    int tl_view_ = 1;
    float tl_scale_[2] = {1, 1};
    bool tl_view_read_ = false;
    unsigned tl_big_ = 0;                // a picked screen's picture at its size
    int tl_big_of_ = -1;
    ExportReq tl_req_;                   // what the header's Export takes on the page: the one picked
    void texlib_start();
    void texlib_stop();
    void view_texlib();
    std::string texlib_title();
    void texlib_show(const DiscFile* f, int part);   // (S147) All textures with that picture of an item or a screen picked
    Sel texlib_sel();                    // what Replace... takes on the page (Sel(): none, or an Interface picture: iface_pic_picked)
    // 15.12.2026 (S144, the player: "the right button on the textures row - export all the textures; all the weapons', all the
    // items'"): what Export takes for these pictures (tl_items_ indices); the menu of the textures row of Library (g -1: all and
    // each filter) and of a filter of the page (g: its own)
    ExportReq tl_req_of(const std::vector<int>& idx, const std::string& label);
    void texlib_export_menu(int g);
    struct TexPic { unsigned tex = 0; int w = 0, h = 0; bool changed = false; fs::file_time_type t{}; uint64_t checked = 0, used = 0; };
    std::map<std::string, TexPic> tex_pics_;   // GL pictures: "g" + hash - the game's, "m" + path - a PNG of the work folder
    const TexPic& tex_game_pic(const TexCrop& c);
    // name - the file's name when it is not the crop's own (the window of the texture's owner, owner_win)
    const TexPic* tex_mod_pic(const fs::path& dnew, const fs::path& dold, const TexCrop& c, int* budget, std::string* path_out = nullptr,
                              const std::string& name = std::string());
    void tex_pics_free();
    void tex_pics_gc();                        // pictures not shown for a while go (every frame; it looks every 300 frames)
    // 31.10.2026: the 3D view with the pictures of mods (ui_textures.cpp view_mod_tex): the parts it draws, the windows that
    // have a picture in the work folder, the owner's place of a shared texture (hash -> folder and file name; dir empty - none)
    std::vector<int> view_parts(Loaded& L);
    void view_mod_tex(Loaded& L);
    struct OwnerWin { std::string dir, name; };
    std::map<std::string, OwnerWin> owner_win_;
    const OwnerWin* owner_win(const std::string& hash);
    bool view_mods_ = true;                    // the toggle in the corner of the 3D view; (S187) the one of every page
    void mods_switch(const char* tip = nullptr);   // (S187) its tick on a page with no view: a texture, the Interface (key M there too)
    std::string view_mod_key_;                 // what the windows were found for (file and parts)
    int view_mod_at_ = 0, view_mod_n_ = 0;     // when (frame), how many windows have a picture
    bool view_mod_pending_ = false;            // pictures or owners still to read (a frame budget ran out)
    // 01.11.2026 (STUDIO_REVIEW_1101 item 20): the models of mods in the 3D views as the game draws them (ui_mods.cpp): the layers
    // it reads (the game's order: the last pack that is on wins), every model's place under mods (names.txt order) and the build's lists (index.txt); the
    // files read in their own thread (mods_view.h), their pictures put into GL one model a frame. Looked at again on a change
    // of the view, the toggle and about every 2 s (folder stamps; a model's folder read again only when its stamp changed)
    struct MvCand { std::string dir, id, node; int what = 0, lib = -1, gi = -1; };   // what: 0 a character, 1 a mesh, 2 a room body
    struct MvInst {                                                      // a model of mods at a place: turn (9, rows), place (mm)
        MvEntryP e; float m[12]; std::string how;
        uint8_t pkind = 0; int powner = -1; uint16_t pgroup = 0; uint32_t prec = 0;   // 01.11.2026 (item 20 review): whose, for a click (PickTri)
    };
    struct MvActorAt { size_t from = 0, to = 0; uint64_t key = 0; float m[12]; std::string how; };   // an enemy in the room view
    struct MvCached { MvEntryP e; double used = 0; };
    ModLoader mv_load_;
    // 02.11.2026 (item 20, the rest; finding #7 of the item 20 review): the folders of mods are looked at in their own thread
    // (mods_scan.h: the layers, the build's lists, the model folders, the pictures and sounds the game takes); the UI thread
    // only takes the finished look (mods_rescan, every frame) and asks again about every 2 s while a view shows mods
    ModScanner mv_scanner_;
    MvScanP mv_scan_;                                                    // the last look (null - none yet)
    int mv_want_frame_ = -10;                                            // a view showed mods in this frame
    std::vector<fs::path> mv_layers_;
    std::vector<std::string> mv_layer_names_;
    std::map<std::pair<int, uint64_t>, std::vector<MvCand>> mv_names_;   // (0 actor / 1 group, key) -> its places under mods
    std::map<std::pair<int, uint64_t>, MvEntryP> mv_res_;                // resolved since the last look (null - the game's own)
    std::map<std::string, MvCached> mv_cache_;                           // by file, node and the model compared with
    std::vector<MvInst> mv_inst_;                                        // the room view's models of mods (room_view_tris)
    std::vector<std::pair<int, uint64_t>> mv_room_keys_;                 // every model the room view draws
    std::string mv_room_sig_, mv_applied_, mv_probe_text_;
    unsigned mv_gen_ = ~0u, mv_inst_ver_ = 0, mv_inst_put_ = ~0u;
    int mv_scan_no_ = 0, view_mod_models_ = 0, mv_hidden_tris_ = 0;
    double mv_scan_t_ = -100;
    double mv_off_t_ = -1;                                               // 01.11.2026 (item 20 review): toggled off since (the models kept 30 s)
    std::string mv_leaf_note_;                                           // ... a leaf's model of mods: the status bar's note
    MvEntryP mv_leaf_e_;
    MvEntryP mv_leaf_wait_;                                              // 08.11.2026 (S23): ... one this view does not draw (FBX / OBJ)
    bool mv_leaf_grey_ = false;                                          // the note says so (grey)
    int mv_leaf_frame_ = -10;
    bool mv_names_ok_ = false, mv_gl_pending_ = false, mv_fit_done_ = false;   // fit: a leaf's view fitted to its model of mods
    bool mods_probe_ = false;                                            // --mods-probe: what the view drew from mods (<shot>.mods.txt)
    std::string mv_probe_mark_;                                          // --mods-probe: the record it picked (the panel shows its mark)
    std::vector<std::string> mv_drawn_;                                  // what the view draws from mods (the probe's lines)
    void mods_rescan();
    MvEntryP mods_model(int kind, uint64_t key);                         // what the game draws for a model: null - its own
    MvEntryP mods_entry(const fs::path& file, const std::string& rel, const std::string& node, bool actor, const DiscFile* cf, int cpart,
                        int cgroup, uint64_t stamp);
    bool mods_gl(MvEntry& e);                                            // its pictures into GL (true - done)
    void mods_free();                                                    // every entry and its GL pictures (toggle off, quit)
    std::string mods_keys_sig(const std::vector<std::pair<int, uint64_t>>& keys);   // the models of keys and which are ready
    void mods_tick(Loaded& L);                                           // with the 3D view, every frame
    void mods_room(Loaded& L, std::vector<MTri>& out, const std::vector<int>& src, size_t n_room, size_t n_box, const json& all,
                   const std::vector<MvActorAt>& actors);
    uint64_t mods_core_box_key();                                        // the common item box of CORE (its group), 0 - none
    MvEntryP mods_of_enemy(Loaded& L, const json& e);                    // the panels' mark: an enemy / item / piece from mods
    MvEntryP mods_of_item(Loaded& L, const json& e);
    MvEntryP mods_of_group(Loaded& L, int gi);
    MvEntryP mods_of_door(const uint8_t* door, std::string* scene_file);   // 02.11.2026 (item 20, the rest): the door line's model
    void mods_mark(const MvEntryP& e);                                   // "Model from mods": its path in the tooltip, its folder
    int mods_failed();                                                   // 01.11.2026 (item 20 review): models of mods that cannot be read
    void mods_corner_tip();                                              // ... the corner toggle's tooltip: what is drawn from where
    void mods_scan_note();                                               // 02.11.2026 (b2 fixes): in a tooltip - why the last look failed
    void mods_leaf_note();                                               // ... the status bar: a leaf's model from mods
    void mods_probe_write();
    // 02.11.2026 (item 20, the rest): the pictures and sounds of the selection as the game takes them from mods (ui_mods_media.cpp)
    struct MvMedia {
        Sel sel;                                     // the selection it was built for
        int state = 0;                               // 0 the game's own, 1 from mods, -1 cannot be read (the game's own, as in the game)
        MvFile file;                                 // what it shows or plays
        std::string what, err;                       // how (the tooltip, the probe); why it cannot be read
        int look = 0;                                // looked up by: 1 a screen's pixels, 2 a sample's bytes, 3 a song, 4 an XA channel, 5 a movie
        uint64_t key = 0;
        uint32_t n = 0;
        std::string stem;
        int ch = 0, w = 0, h = 0;                    // ch: the XA channel; w, h: the picture shown
        std::string sig;                             // the files of mods it was built from (another: built again)
    };
    MvMedia mv_media_;
    std::map<std::string, std::pair<uint64_t, std::shared_ptr<FileContent>>> mv_native_;   // a file of the game in mods: read once per stamp
    std::string mv_media_probe_text_;
    void mods_media_apply(FileContent& c);                               // build_selection: the picture / sound from mods
    void mods_media_tick();                                              // the media views, every frame: built again on a change
    std::string mods_media_sig();
    void mods_media_corner(float x, float y);                           // the Mods toggle (M) and the "From mods" line
    const FileContent* mods_native(const DiscFile& f);                   // the file of the game the game reads from mods (null - the disc's)
    void mods_media_probe_write();                                       // --mods-probe in a media view: <shot>.media.txt
    float tex_cell_ = 96;                      // a cell of the grid, px (Ctrl + wheel)
    // 20.11.2026 (S79): whose texture sides the room's Textures set (Sides for) - "" the room's, "*" every cutscene's, else a
    // cutscene's id; of tex_scope_f_ (another room - the room's again)
    std::string tex_scope_;
    const DiscFile* tex_scope_f_ = nullptr;
    std::string tex_img_key_;                  // what img_tex_ holds in the texture panel
    void tree_room(const DiscFile& f);
    void tree_file(const DiscFile& f);
    void tree_sound();
    void tree_tables();   // 08.11.2026 (S21, audit D8): the root Game tables (ui_tree.cpp)
    Sel first_content(const DiscFile& f);
    const DiscFile* open_req_ = nullptr;   // раскрыть узел файла в следующем кадре
    void viewport();
    void viewport_body();   // 08.11.2026 (S17): the screen picked on the left (what viewport() drew before the header)
    // 08.11.2026 (S17, D3: "one header and one bar of actions on every screen"): what the screen is, then Save (every change,
    // Ctrl+S), Undo, Redo and Revert to game... of the screen's part; the screen says what that takes back (revert_decl) and the
    // header is drawn after it, in the line kept for it
    struct RevertDecl {
        bool set = false, on = false;
        std::string id, what;
        std::function<void()> fn;
        bool has_note = false;           // 08.11.2026 (S23): its own grey line instead of "Undo brings it back."
        std::string note;
        // 16.11.2026 (S70, the audit's B13: three ways back - Undo, Display's Back to saved, Revert to game...): the header's
        // Revert has two items - To last save (what the screen says with revert_saved_decl: the changes since the last save
        // go, Undo brings them back) and To the game... (revert_decl, asks first as before)
        bool saved_on = false;
        std::string saved_what;
        std::function<void()> saved_fn;
    };
    RevertDecl rv_;
    void revert_saved_decl(bool on, const std::string& what, std::function<void()> fn);
    void edit_to_saved(Loaded& L, int what);   // a part of the room as it was saved last (what - as revert_edit's)
    void to_saved_probe();                     // (checks) DCME_PROBE_TO_SAVED in a --shot run
    void revert_decl(const char* id, bool on, const std::string& what, std::function<void()> fn);
    // 08.11.2026 (S23, D9 "Replace - yes"; the critic: "Replace... at a model, a picture and a sound (glTF, PNG, WAV)"): Replace...
    // on the header - your file instead of the picked model, texture, screen or item picture, sample, song, speech or movie of
    // the game, put where the game takes it from the mod (ui_replace.cpp); Revert to game... puts it into the Recycle Bin
    struct RepTarget {
        int kind = 0;                    // 0 none, 1 a model, 2 a texture, 3 a screen picture, 4 an item picture, 5 a sample, 6 a song, 7 speech (XA), 8 a movie,
                                         // 9 a picture of the Interface's map screen (S140)
        fs::path dir;                    // its folder in the work package
        std::string name;                // the file there (a model: its id - the extension is the picked file's)
        std::string id, what;            // a model's id; what it is in words ("model", "texture" ...)
        std::string why;                 // no target: why
        std::string note;                // the tooltip's last lines (the build, the model's parts, the size)
        bool build = false;              // the game takes it after Rebuild mod (Replace starts it)
        std::vector<fs::path> have;      // what of it the work package has now (Revert to game takes these)
        std::vector<fs::path> before;    // a texture: its other places in the package, read before it (Replace puts them away)
        TexCrop crop;                    // a texture: the game's pixels (a picture the same as them changes nothing)
    };
    RepTarget rep_;
    Sel rep_sel_;
    std::string rep_folder_;             // (S140) the page key it was found for (an Interface picture: sel_folder_)
    int rep_at_ = -1000;                 // the frame rep_ was found in
    std::string rep_file_;               // the file waiting for the box (Create New Mod first)
    std::string rep_last_dir_;           // where the dialog opened last
    void rep_refresh(bool now);          // rep_ for the selection (about twice a second; now - at once)
    float replace_width();               // the header's button with its gap (0 - none)
    void replace_button();
    void replace_start(const std::string& file, bool asked = false);   // the box first when no mod; empty file - the dialog
    bool replace_apply(const std::string& file);
    bool replace_face(const std::string& file);   // 25.12.2026 (S191): a changed face_<id>.json (faces.h) into characters\<model>\ of the mod
    void replace_revert();
    // 15.12.2026 (S140, the audit 15.12 Sh1): a file dropped on the window that is no disc image - a picture, a model, a WAV, an MP4
    // (drop_kind: Replace's kinds 2, 1, 5, 8; (S191) 10 face contours; 0 another file): Replace... of what is picked with it; the disc is
    // never closed by it
    int drop_kind(const fs::path& p) const;
    void drop_replace(const std::string& path, int dk);
    bool rep_bin(const fs::path& p);     // into the Recycle Bin (a probe: into its bin folder)
    // the models the game could take in dir but keep, then the files they (and more) named that no model left there names
    int rep_drop_models(const fs::path& dir, const std::string& id, const fs::path& keep, int& extra, std::string& err,
                        const std::vector<fs::path>& more = {});
    void rep_after(bool build, bool tex = false);   // the views look again; the build when the game needs it (S146 tex: the index)
    std::string rep_note_;               // what Replace put there: said again with the build's result
    // 15.12.2026 (S146, the audit 15.12 O2; the player: "yes, do B2"): textures\index.txt kept by the studio itself - asked for by
    // Replace and Revert of a texture or an Interface picture (no Rebuild) and by the window taking the focus again (a PNG edited
    // elsewhere); one run at a time in the background, never next to a job of the mod (convert_tex.h tex_index_update)
    TexIndexCache tix_cache_;
    std::unique_ptr<std::thread> tix_job_;
    std::atomic<bool> tix_done_{false}, tix_stop_{false};
    bool tix_want_ = false;
    int tix_res_ = 0;
    int convert_n_ = 0;                  // Rebuild mod's runs (--replace-probe: none after a texture)
    std::string tix_said_;
    void tix_ask() { tix_want_ = true; }
    void tix_tick();                     // each frame: the run ended - said; one asked for - started when nothing else holds it
    void tix_halt(bool reset);           // the run stopped (asked again after); reset: another image - nothing of it kept
    bool tix_busy() const { return tix_want_ || tix_job_ != nullptr; }
    std::string rep_probe_, rep_log_;    // --replace-probe <dir> (with --select, --item, --mods <a temporary folder>)
    int rep_probe_step_ = 0, rep_probe_wait_ = 0, rep_probe_fail_ = 0;
    void replace_probe();
    // 12.11.2026 (S42): a model checked before it goes in (modelcheck.h, ui_repcheck.cpp): something off - a box with its lines,
    // Replace anyway or Cancel; nothing - in at once, the check said in the status bar; the probe of S23 logs the lines, goes on
    ModelCheck rep_chk_;                 // the last check
    std::string rep_ask_;                // the file the box asks about
    bool rep_ask_open_ = false, rep_ask_up_ = false;   // the box to open; the box is up
    int rep_ask_press_ = 0;              // the probes: 1 Replace anyway, 2 Cancel, 3 Put it on the game's bones... (S43)
    bool rep_check(const std::string& file);   // true: in now; false: the box asks first
    void rep_check_popup();
    std::string rc_probe_, rc_log_;      // --repcheck-probe <dir> (with --select CORE.DAT --item model:0, --mods <a temporary folder>)
    int rc_probe_step_ = 0, rc_probe_wait_ = 0, rc_probe_fail_ = 0;
    void repcheck_probe();
    // 12.11.2026 (S43): a character with a skeleton of its own put on the game's bones (retarget.h, ui_retarget.cpp): the check's
    // box offers it, a window gives each bone of the game a joint of the file, the glTF it makes goes in place (checked first)
    bool rep_ref(ModelRef& ref);         // the game's model the selection's Replace... goes in place of (false: none)
    ModelRef rt_ref_;
    RtModel rt_model_;                   // the file as read
    std::vector<int> rt_map_;            // each bone of the game: its joint of the file (-1: none)
    std::string rt_file_, rt_out_, rt_note_;   // the file; the glTF made of it; what was done (for the status bar)
    bool rt_fit_ = true;                 // scaled to the game's height
    bool rt_open_ = false, rt_up_ = false;   // the window to open; the window is up
    int rt_press_ = 0;                   // --retarget-probe: 1 Put it in, 2 Cancel
    void retarget_open(const std::string& file);
    void retarget_popup();
    void retarget_apply();
    std::string rt_probe_, rt_log_;      // --retarget-probe <dir> (with --select CORE.DAT --item model:0, --mods <a temporary folder>)
    int rt_probe_step_ = 0, rt_probe_wait_ = 0, rt_probe_fail_ = 0;
    void retarget_probe();
    // 09.11.2026 (S24, D9 "the My mod panel - yes"): My mod on the header - what the work folder changes in the game, row by
    // row, each with Show and Revert..., next to Save, Test in game and Build .zip... (mymod.h, ui_mymod.cpp)
    std::shared_ptr<const MmLook> mm_;                          // the rows shown (for mm_->root)
    std::shared_ptr<MmLook> mm_done_;                           // the look's result (its thread)
    std::shared_ptr<const MmCheck> mm_check_, mm_check_out_;    // the check the rows were made with; the look's
    std::unique_ptr<std::thread> mm_job_;
    std::atomic<bool> mm_running_{false}, mm_cancel_{false};
    std::atomic<int> mm_stage_{0};
    double mm_t_ = -100;                                        // ImGui time of the last look
    bool mm_want_ = false;                                      // a look at once (a save, a build, Replace, Revert)
    std::string mm_msg_;
    MmRow mm_ask_row_;                                          // Revert...: the row its box asks about
    bool mm_ask_open_ = false;
    int mm_looks_ = 0;                                          // the looks taken (the probe waits for the next)
    void mm_changes();                          // the rows, in the window Mods (S187; was a window My mod)
    void mymod_tick();
    void mymod_stop();
    void mymod_after_job();                                     // a build's check is the look's; a look at once
    void mm_show(const MmRow& r);
    bool mm_revert(const MmRow& r, std::string& msg);
    std::string mm_probe_, mm_log_;                             // --mymod-probe <dir> (with --mods <a temporary folder>)
    int mm_probe_step_ = 0, mm_probe_wait_ = 0, mm_probe_fail_ = 0, mm_probe_looks_ = 0;
    const DiscFile *mp_room_ = nullptr, *mp_song_ = nullptr, *mp_same_ = nullptr, *mp_other_ = nullptr;
    int mp_part_ = -1;
    bool mp_ccoll_ = false;
    std::string mp_actor_, mp_tex_changed_, mp_tex_same_, mp_pic_;
    const DiscFile* mp_pic_f_ = nullptr;
    void mymod_probe();
    // 09.11.2026 (S25, D9 "search across the game - do it"): Find in game on the header (Ctrl+F) - the rooms, items, enemies,
    // flags, texts, keypad codes and script lines of the whole game; a row opens its place, a line - the Script page with it
    // (gamefind.h, ui_find.cpp). The index is read in a thread of its own (again after a build and for another work folder)
    char find_q_[96] = "";
    std::string find_q_done_ = "\x01";                // the query the hits are of ("\x01": none yet)
    double find_q_t_ = 0;                             // ImGui time of the last key in the field
    bool show_find_ = false, find_focus_ = false, find_focus_win_ = false, find_stale_ = false;
    bool find_codes_want_ = false;                    // 09.11.2026 (S27): the Keypad codes table is drawn - its keypads want the index
    std::shared_ptr<const FindIndex> find_ix_;        // the index searched
    std::shared_ptr<FindIndex> find_done_;            // the thread's
    std::unique_ptr<std::thread> find_job_;
    std::atomic<bool> find_running_{false}, find_cancel_{false};
    std::atomic<int> find_n_{0}, find_total_{0};
    struct FindHit { int kind = 0, id = 0; std::string label; std::vector<int> lines; };   // kind: kFind*
    enum { kFindRoom, kFindItem, kFindEnemy, kFindFlag, kFindText, kFindProgram, kFindCode, kFindLine, kFindKinds };
    std::vector<FindHit> find_hits_;
    int find_more_[kFindKinds] = {};                  // the hits of each group not shown
    int find_reads_ = 0;                              // indexes taken (the probe waits for the next)
    std::string find_msg_;
    void find_field(float limit);                     // the header's field, up to x = limit (a button when there is no room)
    void win_find();
    bool find_bar_ = false;                    // (S187) the top bar's field is on the screen: the window has none of its own
    float find_bar_at_[2] = {0, 0};            // its lower left corner: the window opens under it
    void find_tick();
    void find_stop();
    void find_run();                                  // the hits of find_q_
    void find_go(const FindHit& h);                   // a header row picked: its place
    bool find_go_line(int line);                      // a line: the Script page with it (false: not in the room's script now)
    std::string find_line_label(int line, bool room);
    std::string find_probe_, find_log_;               // --find-probe <dir> (checks)
    int find_probe_step_ = 0, find_probe_wait_ = 0, find_probe_fail_ = 0, find_probe_reads_ = 0, find_probe_line_ = -1;
    std::string find_probe_text_;
    void find_probe();
    void screen_header();
    std::string screen_title();
    void view_3d(const FileContent& c);
    void view_image();
    void view_audio();
    void view_video();
    void view_texts(const FileContent& c);
    void view_script(const FileContent& c);
    // 10.10.2026: the scenario of a room script (ui_scenario.cpp): events, commands as readable lines, fields, markers
    void scenario_panel(Loaded& L, int part = 0);   // part (S22b): the Script drawer's parts, see ui_scenario.cpp
    bool scenario_sync(Loaded& L);            // the model from the script text when it changed
    // 02.11.2026 (4.2 rest, F16): a room's subroutines by what starts them ("Room start", "Camera 3", "Event 5", a scene by its
    // name) - the Script view's list and the pieces panel; ui: the list's names, else the line phrases' (English both, S117)
    std::map<int, std::string> sub_titles(Loaded& L, bool ui);
    // 08.11.2026 (S21): one field of a script line - the Script panel's and the Doors / Zones panel's (true: changed, the caller
    // commits); the names its lines are said with (sub_title: the caller's, kept while nm is used)
    bool scn_field_ui(Loaded& L, ScriptAtom& a, const ScnField& f, const ScnCtx& nm, const std::map<int, std::string>& sub_ui);
    void scn_ctx_room(Loaded& L, ScnCtx& nm, ScnRoomNames& rn, const std::map<int, std::string>& sub_title);
    bool scenario_commit(Loaded& L);          // the edited model -> the script text (false: it does not assemble, undone)
    void scenario_refresh(Loaded& L);
    void scenario_view_sync(Loaded& L);   // 14.10.2026: enemy models and item models of the view after the scenario changed         // the markers of the shown event in the 3D view
    int scn_sub_req_ = -1;                    // --scn-sub N (checks): show the event of subroutine N
    std::string scn_sel_req_;                 // --scn-sel @XXXX (checks, 14.10): pick that line of the event
    bool scn_clip_sweep_ = false;             // --scn-clip-sweep (checks, 01.11): Ctrl+C, Ctrl+D of every line, <shot>.clip.txt
    void scn_clip_sweep(Loaded& L);
    int scn_add_req_ = -1;                    // --scn-add-scene in|leap (checks, 14.10): Add > Enemy appears, once the game is read
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): the ready blocks of "+ Add" (scn_scenes.h): the block whose small form opens next
    // frame, the form's values (the next block starts from them), seconds or frames for a wait, the words of a new message
    int scn_blk_open_ = -1;
    ScnBlock scn_blk_;
    std::string scn_blk_flag_room_;   // 10.12.2026 (S121): the room its flag was offered or picked in; auto - offered, not picked
    bool scn_blk_flag_auto_ = false;
    bool scn_blk_secs_ = true, scn_blk_new_text_ = false;
    float scn_blk_s_ = 1.0f;
    char scn_blk_words_[256] = "New message";
    // checks: --scn-blocks-probe - each block added to Room start of the shown room, built, read back, compared, then one of them
    // added as from the form (one undo step) and undone (<shot>.scn_blocks.txt); --scn-blocks-menu: "+ Add" open for the shot;
    // --scn-block-form N: the form of block N open for the shot
    int scn_blk_probe_ = 0, scn_blk_form_req_ = -1;
    bool scn_blk_menu_req_ = false, scn_blk_form_look_ = false;   // the latter: --scn-block-form 6 shows its camera's view too
    void scn_blocks_probe(Loaded& L);
    // a block into the shown event where "+ Add" puts a new line (one undo step); words: a message with a new text of these
    // words (nullptr: b.text); false + why
    bool scn_block_add(Loaded& L, const ScnBlock& b, const char* words, std::string& why);
    bool scn_block_form(Loaded& L, const std::string& into);   // the small form of block scn_blk_.kind (its popup open; into: where
                                                               // it goes); true - added
    // 02.11.2026 (4.2 rest, 17f): the songs the Room music block offers - each the first song (part 1) of a music file of the
    // game, named as the tree names it, with the music values that load a file holding it so (group << 4 | variant of the
    // program's table, in its order: the first is the block's); read once the library is ready
    struct BlkTune {
        struct File { int value = 0x0FFF; const DiscFile* f = nullptr; int seq = 0; };
        std::string name;
        std::vector<File> files;
    };
    std::vector<BlkTune> blk_tunes_;
    int blk_tunes_groups_ = 0;     // groups of the program's table read
    bool blk_tunes_ok_ = false;
    const std::vector<BlkTune>& blk_tunes();
    int scn_mus_play_ = -1;        // the music value whose song the form's play button plays (-1: none)
    std::string scn_mus_what_;     // that song: its file and place (checks)
    // the song of a music value through the song player (render_song, as the tree's songs); speakers false - rendered only
    // (checks); false - nothing to play
    bool scn_music_play(int value, bool speakers, size_t* frames = nullptr);
    // checks: --scn-music-probe - the songs read, music blocks added to Room start, built, read back, the play button's song, one
    // undo step (<shot>.scn_music.txt); --scn-chance-del-probe - a chance block's If deleted (its setup lines with it, one undo
    // step), a lone line deleted (<shot>.scn_chance_del.txt)
    int scn_mus_probe_ = 0, scn_chdel_probe_ = 0;
    void scn_music_probe(Loaded& L);
    void scn_chance_del_probe(Loaded& L);
    // the list's Delete of the picked line: a chance block's If takes its setup lines with it (scn_chance_lines); false - nothing
    // deleted. pc: the block's percent (-1: a line alone)
    bool scn_delete_line(Loaded& L, const std::string& key, int* pc = nullptr);
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): the Script view's right-click menu - a new command at the clicked point (game mm: on
    // the game's floor, else at the picked command's height); the panel adds it with the code of "+ Add", the view only asks
    float scn_click_[3] = {0, 0, 0};
    bool scn_click_on_ = false;
    bool scn_menu_line_ = false, scn_look_req_ = false;   // (08.11.2026, S19) the right click was on a mark: its line's actions first;
                                                         // the menu's Look at it (done by the view next frame, as F)
    const ScnOp* scn_here_op_ = nullptr;
    int scn_here_scene_ = -1;
    // 01.11.2026 (review): where that menu adds (its first line): 0 the top of Room start (scn_rs_ev_ - its event), 1 the
    // picked line's place (as "+ Add"); the panel names them
    int scn_into_ = 0, scn_rs_ev_ = -1;
    std::string scn_into_name_[2];
    // the command under the mouse in the view, else the line under it in the list: its marks and its line light up
    std::string scn_hov_key_, scn_hov_drawn_, scn_list_hov_;
    // 14.10.2026: places of the scenario dragged in the 3D view (ui_scenario.cpp scenario_viewport); 02.11.2026 (item 23, S1.2)
    // on manip_ (its own handles until S1.2): scn_pt_ the point of the picked line (scn_pt_key_) the tool sits on;
    // scn_back_ the bytes of the dragged line (atom scn_back_at_) at the drag's start - put back by Esc or a right press (F5)
    bool scenario_viewport(bool hovered, float img_x, float img_y);
    int scn_pt_ = 0, scn_back_at_ = -1;
    // 23.12.2026 (S188): the line that holds an actor of the run where it is at the playhead (scenario_3d actor_line), its last answer:
    // of that run, tick, actor and event
    std::shared_ptr<const RoomTimeline> scn_al_tl_;
    int scn_al_tick_ = -1, scn_al_k_ = -1, scn_al_ev_ = -1, scn_al_ = -1;
    std::string scn_pt_key_;
    Bytes scn_back_;
    bool scn_scroll_ = false;
    std::string scn_ev_seen_;   // 08.11.2026 (S22f): the event the Script's list last showed picked (room/event): a new one scrolls there
    // 08.11.2026 (review item 26: "a timeline for scenes - the camera's shots, the actors' moves, the waits - with a preview in
    // the view"; ui_scn_timeline.cpp): the Script sheet's picked event run by the room VM as Display's Script runs it (the room
    // start, then the event's subroutine; the state's flags, Display's Wait ticks): its commands and those of the subroutines it
    // starts, continues as or runs on lanes - Camera, an actor each, Wait (a Wait's end drags its frames), Text, Other; a key
    // picks its line, the playhead puts the actors and the camera of that tick in the view (Camera view looks through it)
    struct ScnTl {
        const DiscFile* f = nullptr;
        std::string sig;
        std::shared_ptr<const RoomTimeline> tl;
        int ev = -1, sub = 0;                           // the event (E.scn.regions) and the subroutine it was run for
        int from = 0, to = 0;                           // the ticks shown, both in
        std::set<int> mine;                             // atoms of the event and of the subroutines it starts (E.scn_atoms)
        std::map<int, int> kind;                        // an actor slot of a lane -> its kind (-1 unknown)
        bool began = true;                              // the subroutine began in the run
        // 23.12.2026 (S188): the cutscene the event is a piece of (tl->scenes; -1 none: a routine that goes on or starts in the middle
        // of it) - from, to and mine are that whole cutscene's
        int piece = -1;
        double ms = 0;
    };
    ScnTl stl_;
    // 08.11.2026 (S22b2, D8): one run and one playhead with Display's Script - stl_.tl is scr_.tl (scr_fresh), the playhead and
    // Play are scr_tick_ and scr_play_ (scr_advance moves it on, on any page); run_sync keeps what runs and the event in step
    // 14.11.2026 (S62, the player: "make the timeline unfold by default"): the Script page's Timeline shown from the start
    bool stl_on_ = true, stl_cam_ = false;              // shown, the view through the game's camera
    // 11.11.2026 (S38e, the player: "when the script plays, hide by default the dummies of the models just placed in the room -
    // they are extra"): while the view shows the run's actors at the playhead (scn_tl_overlay), the room's own (Actors, in their
    // rest pose) leave it; Placed actors on the Timeline shows them (settings.json "ui": {"timeline": {"placed": 1}})
    bool stl_actors_on(const Loaded& L) const;          // the Script page, the Timeline's run of the event picked
    bool placed_actors() const;
    void placed_actors_put(bool on, bool save = true);
    bool view_dummies_off_ = false;                     // the view's mesh was built without them (room_mesh)
    int stl_cam_tick_ = -1;                             // the tick Camera view was put at
    int stl_want_tick_ = -1;                            // the playhead after the next run (a key opened another event)
    float stl_h_ = 0;                                   // its height last frame (the list of commands gives it room)
    int stl_drag_ = -1, stl_drag_v0_ = 0, stl_drag_v_ = 0;   // a Wait's end dragged: its atom, its frames at the start and now
    double stl_drag_x0_ = 0;                            // (S37g) the tick under the mouse at the grab (a zoom keeps the end there)
    bool stl_scrub_ = false;
    // 10.11.2026 (S37g, the player: "the timeline cannot be scaled ... to show five seconds over the whole length"): the part of
    // the event the strip shows - its first tick past the event's start and its span in ticks (0: the whole event); the event
    // it is of (a new one opens whole); the playhead last frame; the bar under the lanes dragged (0 its middle, 1 / 2 its left /
    // right end, -1 none) with the mouse and the part at the grab; a right or middle drag moving it along (its button, -1 none);
    // the strip last frame - the lanes' left and width, the rows' top, a row's height, the bar's top (for --stl-probe); the end
    // of the Wait n the probe asks about (its atom - the probe's, -1 none; x, y - where the strip drew it)
    double stl_vb_ = 0, stl_vn_ = 0;
    std::string stl_v_sig_;
    int stl_v_tick_ = -1, stl_bar_ = -1, stl_pan_ = -1;
    float stl_bar_x0_ = 0;
    double stl_bar_v0_[2] = {};
    float stl_geo_[5] = {}, stl_end_xy_[3] = {-1, 0, 0};
    VmState stl_st_;                                    // the state at the playhead when stl_.tl is not scr_.tl (a run behind)
    int stl_st_tick_ = -1;
    float stl_look_[7] = {};                            // the view before Camera view: eye, target (mm), fovy
    bool stl_look_saved_ = false;
    bool scn_tl_fresh(Loaded& L);                       // run again when the event, the script, the flags or Wait ticks changed
    const VmState* stl_state();                         // the state at the playhead
    bool scn_timeline(Loaded& L);                       // the strip in the Script panel; true - a Wait changed (the model rebuilt)
    // 08.11.2026 (S22f, player: "the timeline must be at the bottom, and its window can be taken out - a pop-up"): the Timeline
    // along the bottom of the studio, under the tree, the view and the panel, or in a window of its own (kPopTl). The Script
    // page asks for it each frame (want; f - its room) and the strip is drawn below the view the frame after (last: its room
    // kept). ev_title - the picked event's name; row_x1 - the right end of the timeline's first row (the name and Pop out go
    // right of it). ui_scn_timeline.cpp
    bool stl_dock_want_ = false, stl_dock_last_ = false;
    const DiscFile* stl_dock_f_ = nullptr;
    std::string stl_ev_title_;
    bool stl_dock_disp_ = false;                        // (S37v) Display's Script asked for it this frame: its timeline there
    std::string scr_dock_title_;                        // (S37v) its name there: what runs
    float stl_row_x1_ = 0;
    float tl_dock_height(float avail);                  // the strip's height (the player's, else as tall as its rows)
    void tl_dock(float h, float gap, float hi);         // the strip (its top edge: taller or lower, up to hi)
    void tl_dock_frame_end();                           // out: its own window; then the asks of this frame are the last
    void tl_dock_body(Loaded& L, bool own);             // the timeline, its event's name and Pop out / Back
    void stl_pick(Loaded& L, int ev);                   // a key clicked: its line picked, the playhead on it
    bool stl_wait_set(Loaded& L, int atom, int frames); // a Wait n gets n = frames (one step of the history)
    void stl_camera(bool on);                           // Camera view on (the view kept to come back) or off (it comes back)
    void scn_tl_overlay(Loaded& L, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1);   // the actors and the camera in the view
    void tl_overlay(Loaded& L, const RoomTimeline& tl, const VmState& st, const std::map<int, int>* lanes, bool cam, std::string* why,
                    float img_x, float img_y, const ImVec2& r0, const ImVec2& r1);   // (S37v) a run's actors and camera at a tick in the view
    void cam_mark(ImDrawList* dl, const float eye[3], const float tgt[3], const std::string& name, float img_x, float img_y);   // (S98) a camera in v3d_
    std::string cam_name_of(Loaded& L, int cam);        // (S98) a room's camera by its name in the game ("Camera 1", not its record's index)
    std::string stl_probe_, stl_log_;                   // --stl-probe <dir> (checks) with --select ST --item script --scn-sub N
    int stl_probe_n_ = 0;
    void stl_probe();
    // --scn-drag-probe dx,dy (checks): the mouse takes the handle of the picked command (a zone's middle or the point) on
    // frame 40, presses, drags it dx,dy pixels and lets go; report <shot>.scn.txt (bytes before / after, the script line)
public:
    void input_probe();
private:
    bool scn_probe_ = false;
    float scn_probe_d_[2] = {0, 0}, scn_probe_t_[2] = {-1, -1}, scn_probe_t0_[2] = {-1, -1};
    std::string scn_probe_before_, scn_probe_key_;   // --scn-probe-key @XXXX: aim at the marker of that command (not picked)
    int scn_probe_actor_ = -1;                          // 13.12.2026 (S125): --scn-probe-actor K - the drag probe takes actor K of the run
    int scn_probe_marks_ = 0;                           // 13.12.2026 (S125): --scn-probe-marks 1|2 - Marks for a cutscene, Edit Mesh
    // правка комнаты (ui_edit.cpp)
    fs::path room_mods_dir(const DiscFile& f) const;
    void ensure_edit(Loaded& L);
    // 0 тексты, 1 враги, 2 предметы, 3 скрипт; build - then Convert all (01.11.2026: false - the caller builds once after all)
    bool save_edit(Loaded& L, int what, bool build = true);
    void revert_edit(Loaded& L, int what, bool build = true);   // build false: no build after it (My mod's Revert builds itself)
    // 01.11.2026: undo / redo of a room's edits and nothing unsaved lost (ui_history.cpp)
    void edit_history();                       // every frame: the picked room's settled change is recorded; Ctrl+Z / Ctrl+Y
    void edit_undo(Loaded& L);
    void edit_redo(Loaded& L);
    void edit_restore(Loaded& L, const EditSnap& s);
    void edit_saved(Loaded& L, int what);      // the work folder holds this part now (as save_edit's what)
    void undo_buttons();                       // Undo / Redo of the header (the one history: the step may be elsewhere)
    // 01.11.2026 (player: "Ctrl+Z undoes every action in turn, Ctrl+Shift+Z brings them back, as in any editor"): one history
    // over the rooms in memory and All texts - each step has its number (hist_serial_); Undo takes the newest step wherever it
    // is and shows its room and editor, Redo the oldest undone; a new step drops what was undone everywhere
    uint64_t hist_serial_ = 0;
    const DiscFile* hist_last_ = nullptr;      // the room edit_history looked at last (a change not recorded is a step when left)
    void hist_record(Loaded& L, std::string name);   // the room's change - the newest step
    bool room_flush(Loaded& L);                // the room's change not recorded yet - a step now (false: none)
    void hist_flush();                         // what is not recorded yet (the picked room, All texts) - steps now
    void hist_drop_redo();
    // the step Undo / Redo takes (false: none; room null and texts false: a table's step - 02.11.2026, 4.2.18); serial - its number
    // (S192) face: a step of the section Faces (room null, texts false)
    bool hist_top(bool redo, Loaded*& room, bool& texts, std::string* what = nullptr, uint64_t* serial = nullptr, bool* face = nullptr);
    void hist_undo();
    void hist_redo();
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.19): the window of the one history (Edit > History..., Ctrl+H): its steps oldest at the
    // top, the current one marked, the undone ones dim; hist_jump - undo or redo up to the step numbered serial (0: all undone),
    // its room and editor shown
    bool show_history_ = false;
    uint64_t hist_win_cur_ = ~0ull;            // the current step the window scrolled to last
    std::string hist_win_note_;                // 02.11.2026 (b2 fixes): why a click did not go there (shown until the next step)
    uint64_t hist_win_note_at_ = 0;
    void win_history();
    void hist_jump(uint64_t serial);
    struct HistRow { uint64_t serial = 0; std::string what, room, tab, face; bool done = false; Loaded* L = nullptr; Kind k = K_FILE; int row = -1; };   // (S192) face: "<id>:<costume>"
      // tab: a table's key, row: its first row (02.11.2026, 4.2.18 rest)
    std::vector<HistRow> hist_rows();          // every step of the one history by its number (L null: All texts)
    float history_probe_xy_[2] = {-1, -1};     // checks: the middle of the row the probe clicks (screen)
    void probe_feed();                         // the mouse and keys of --multi-probe and --history-probe (input_probe)
    void multi_probe_view(Loaded& L, int what, float img_x, float img_y);
    // checks: --history-probe ROOM (4 steps in the --select room and ROOM, the window open, a jump to step 2; <shot>.history.txt),
    // --multi-probe (a box picks 3 marks, the group dragged and turned, one undo; <shot>.multi.txt)
    std::string history_probe_room_;
    int history_probe_step_ = 0, history_probe_at_ = 0;
    std::vector<uint64_t> history_probe_serials_;
    void history_probe_tick();
    bool multi_probe_ = false;
    int multi_probe_step_ = 0, multi_probe_at_ = 0;
    float multi_probe_pts_[4] = {0, 0, 0, 0};  // the mouse of the step running: from x, y to x, y (screen)
    bool multi_probe_shift_ = false;           // the box is drawn with Shift held
    bool multi_probe_ctrl_ = false;            // Ctrl held for the click
    std::vector<int> multi_probe_idx_;         // the records the box should pick
    std::string multi_probe_log_;
    void hist_show(Loaded& L, Kind k);         // the step's room and editor in sight (within a room the view stays)
    bool keep_view_next_ = false;              // the next room view built keeps the camera (another editor of the same room)
    // 01.11.2026 (player: "Ctrl+C, Ctrl+V ... the standard commands of any editor"): the clipboard is the system's - JSON with
    // "dcme_clipboard" (an enemy, an item, lines of a script; All texts - the text itself); the Edit menu of the top bar, its
    // actions as their keys (act_ask: 'C' copy, 'U' cut, 'V' paste, 'P' paste at the point of the view's menu, 'D' duplicate,
    // 'X' delete, 'N' pick none)
    std::string clip_put(json j, const std::string& title);   // the short title
    const json& clip_get();                    // what the Studio copied (null: nothing, or text of something else)
    std::string clip_kind(const json& j);      // what it holds in words ("Shotgun is an item") - why it does not paste here
    const std::string& clip_app();             // (review) this window's mark on its copies: lines that point at lines it added
    json clip_;
    std::string clip_raw_;
    int clip_frame_ = -1;
    std::string paste_raw_;                    // (review) the copy the pastes beside count from, in which room, how many so far
    const DiscFile* paste_file_ = nullptr;
    int paste_n_ = 0;
    std::string cut_raw_;                      // (review) the clipboard of this window's last Cut: its first paste brings it back
    json paste_back_, follow_back_;            // (review) what that paste brought back, as it was (Esc of the copy following the mouse)
    std::string clip_app_;
    int clip_paste(Loaded& L, int what, float x, float y, float z, bool on_floor, std::string& why);   // the new entry (-1: why)
    json scn_clip_make(Loaded& L, std::string& why);                                      // the picked line (null: why)
    bool scn_clip_paste(Loaded& L, const json& j, std::string& why, bool beside = false);   // beside: right after the picked line
    // (review) an item that is off says why (*_note); Paste names what it pastes; Delete of a record of the game is Remove
    struct EditCan {
        bool cut = false, copy = false, paste = false, dup = false, del = false, none = false;
        bool all = false;                      // 02.11.2026 (b2 fixes, finding 18): Pick all; Arrange of a group (what: 0..2, -1 none)
        int arrange = -1;
        std::string paste_note, paste_title, copy_note, dup_note, del_note, del_name;
    };
    EditCan edit_can();                        // what the Edit menu can do in the editor shown
    void edit_menu();
    bool edit_menu_req_ = false;               // --edit-menu (checks): the Edit menu open for the shot
    bool mods_menu_req_ = false;               // --mods-menu (checks, 08.11.2026 S17): the window Mods open for the shot (S187)
    int act_frame_ = -10;
    void act_ask(char c) { act_req_ = c; act_frame_ = frame_no; }
    bool view_hov_ = false, popup_was_ = false;   // the room view under the mouse this frame; a popup was open the frame before
    // 22.12.2026 (S183, the audit: Esc closed none of the studio's windows - Game and folders, Mods, Cheats, Find in game, History...): Esc
    // closes the window it is in. A field being typed in and a list open in it take Esc first; the view does not get that Esc.
    // win_esc - right after the window's Begin; esc_tick - at the frame's start, by the windows drawn the frame before
    struct EscWin { void* w; bool* open; };
    std::vector<EscWin> esc_wins_;
    void win_esc(bool& open);
    // 22.12.2026 (S187, the review): a number or a name typed into a field goes into its thing letter by letter, and ImGui gives it once
    // more in the frame the field is left - by then a press in the view had picked another lamp or actor, and the same field was that
    // one's: it took what was typed for the first. A press outside a field being typed ends it before anything else of the frame
    void typed_tick();
    void esc_tick();
    std::string change_name(Loaded& L, const EditSnap& a, const EditSnap& b);   // what changed from a to b, in words
    int unsaved_rooms(std::string* names = nullptr);
    // 22.12.2026 (S182): all Save saves and what is not saved of it - the rooms, All texts, the program's tables, the base of all
    // rooms' light (it had a Save of its own only: changed and not saved, it went with the studio closed, nothing asked)
    int unsaved_all(std::string* names = nullptr);
    bool base_dirty();
    bool save_room(Loaded& L);                 // every changed part of the room, no build (false: one did not save)
    int save_all(bool build);                  // every room with changes (-1: one did not save), then one build
    void unsaved_popup();                      // quitting with changes: save / don't save / cancel
    void edit_view_refresh(Loaded& L);         // the view and the markers after the state of the edits changed under them
    void work_changed();                       // another package to work in: rooms without unsaved changes read from it
    bool switch_stop(const fs::path& to);      // (S182) unsaved parts of rooms the package or mode at `to` has files of its own for: Save first (said; true)
    bool quit_ask_ = false;                    // the box opens (quitting, or ask_image_ waits)
    std::string ask_image_;                    // another disc image to open once the box is answered
    bool image_asked_ = false;                 // open_image: the box was answered
    int quit_after_save_ = 0;                  // 1: save once the running job is done, 2: quit once the build is done
    // 22.12.2026 (S182): a light map for the game still baking when the studio closes: a window says so and waits (it was joined on
    // closing, the window dead meanwhile); Close now - it is let go, its room's Light sources page bakes it the next time
    bool quit_maps_ = false, quit_maps_drop_ = false;
    void quit_now();
    void quit_maps_popup();
    bool test_after_build_ = false;            // Test in game: the changes saved, the game once they are built
public:
    void request_quit();                       // the window's close button (main.cpp)
private:
    void edit_bar(Loaded& L, int what, bool dirty);
    bool text_cell(const char* id, std::string& s, unsigned col);   // 08.11.2026 (S18, D11): a text to read, a click - its field
    unsigned tc_edit_ = 0;   // the text_cell in its field (ImGuiID)
    bool tc_focus_ = false;
    bool save_button(int n, const std::string& names);   // 08.11.2026 (S17): the header's Save of every change, plain while nothing is new
    // 01.11.2026 (review): the last message of a room editor over the bottom of its view (x, y: its bottom left); r - where it
    // is (x0, y0, x1, y1; all 0 - none); draw false - only that
    void view_toast(Loaded& L, float x, float y, float w, bool draw, float r[4]);
    void placement_panel(Loaded& L, bool items);
    // 06.10.2026: правка расстановки мышью во вьюпорте (ui_edit.cpp); true — мышь занята правкой (не вращать вид)
    bool viewport_edit(bool hovered, float img_x, float img_y);
    // 01.11.2026 (player: "in the 3D viewport you can move, create, add everything there is in the game"): a new record at a
    // place - any look of the game (a room without an enemy to copy too), any item (a copy of an item of the room); the index
    int add_any_enemy(Loaded& L, const EnemyLook& l, float x, float y, float z);
    int add_any_item(Loaded& L, int src, int id, float x, float y, float z);
    std::string entry_title(Loaded& L, const json& e, int what);   // a record as the list and the labels of the view name it
    // 01.11.2026 (review): the titles of a list as the list, the labels of the view, the menu's copies and Undo show them - the
    // same title twice numbered (#1, #2...); pieces: the placed leads (the others "")
    std::vector<std::string> entry_titles(Loaded& L, const json& arr, int what);
    bool view_labels_ = true;                          // names over the marks of the room editors (the corner of the view)
    bool focus_done_ = false;                          // F: an editor turned the view to its pick this frame
    // 01.11.2026: the view through a camera of the game (the corner of a room view): its id (-1: the studio's own), the frame
    bool room_view_sel(const FileContent& c) const;    // the selection shows the room (its floor fits the view)
    void view_fit(const FileContent& c);               // double click, F with nothing picked: the room's floor, else all
    // 15.12.2026 (S144, the player: "I set the view in the viewport; whatever I click next - Regina's costumes, the models of
    // Weapons - it must not reset, its place and its turn"): the camera of the views of a model or a mesh (not a room's) - kept
    // when the player leaves one (build_selection), put back on the next one (View3D::set_cam: the same view on a thing of about
    // its size, scaled to another); a room fits its floor as before; F or a double click fits the view to what it shows (view_fit)
    View3D::Cam obj_cam_;
    bool obj_cam_ok_ = false, obj_built_ = false;      // obj_built_: the view built shows a model or a mesh
    unsigned obj_cam_gen_ = ~0u;                       // the view (View3D::gen) it was put back on: a model of mods does not fit it
    bool obj_view(const FileContent& c) const;         // sel_ shows a model or a mesh of c, not a room
    // the drop-down at x, y (screen), w wide; draw false (S98: Edit Mesh, whose panel picks the camera) - --view-cam N only
    void view_cam_corner(const FileContent& c, float x, float y, float w, bool draw = true);
    void view_look_corner(float x, float y, float w);   // (S37k) the room's look: Solid, No backs, X-ray, Wireframe
    int view_cam_ = -1, view_cam_req_ = -1;            // view_cam_req_: --view-cam N (checks)
    // 02.12.2026 (S98, the player: "I still cannot pick the view from the camera and the Studio View at once, so that I pick the
    // polygons and look at the view from the camera too... why do you breed duplicates of systems, buttons... I would like to pick
    // the camera: on the left the view from the camera, on the right the studio's view, where I pick the polygons"): on Edit Mesh
    // the camera of the game Original looks through (view_cam_) is the left view's (scr_scene_view), the studio's own view (v3d_)
    // stays free; on another page the view looks through it again, as before
    bool cam_pane_ = false;                             // Edit Mesh of a room this frame: a camera looked through is the left view's
    bool pane_shown_ = false;                           // the left view drawn this frame (beside the free one or in its own window)
    float pane_cam_[6] = {0, 0, 0, 0, 0, 0};            // its camera: eye, target (disp_cam_now of view_cam_, the walk's at once)
    bool pane_cam_ok_ = false;
    float pane_free_[6] = {0, 0, 0, 0, 0, 0};           // the studio's view as Edit Mesh left it for another page (its eye, target)
    const DiscFile* pane_free_f_ = nullptr;             // the room it is of (none: nothing to bring back)
    // 03.12.2026 (S99, the review): Edit Mesh's view too narrow for two (no cam_pane_) through a fixed camera - its record, room and
    // bytes 44..57 (changed by its numbers, Undo or Redo: the view through it again)
    int one_look_idx_ = -1;
    const DiscFile* one_look_f_ = nullptr;
    uint8_t one_look_key_[14] = {};
    void look_game(const float e[3], const float t[3]);   // through a camera of the game: v3d_, on Edit Mesh the left view
    void view_moved();                                   // the studio's view moved by the user: off the camera (not Edit Mesh's)
    void game_view_eye(float e[3], float t[3]) const;    // the eye and target of the view through the camera of the game
    View3D& game_view3d();                               // that view: the left one while it is drawn, else v3d_
    // 10.11.2026 (S37k): through a moving camera of the game - Regina's spot it is shown with (her mark in the view);
    // --view-cams-probe <dir>: each camera of the list, a shot of it, the list in views.txt (checks)
    float view_cam_reg_[3] = {0, 0, 0};
    bool view_cam_reg_on_ = false;
    bool view_walk_ = false;   // (S37u) walked by the keys in this camera's view: she is at cams_reg_, facing cams_reg_yaw_
    std::string vcam_probe_;
    int vcam_probe_n_ = -1;
    // (S37k) every camera of the room as views, by number (ui_cams.cpp): of recs, else of the records the views look through
    const std::vector<GameCam>& game_cams(const FileContent& c, const Bytes* recs = nullptr);
    void game_cam_look(const GameCam& g);   // the view through it (a moving one: with her mark)
    // 02.12.2026 (S97): the camera of record r as the game runs it with Regina at R (null: where its view shows her, the middle of
    // its zones - at); a holding one with the view of the camera she comes in from, moved by her step. false: none to look through
    bool room_cam_at(const FileContent& c, int r, const float* R, float e[3], float t[3], float* at = nullptr, int* end = nullptr);
    // (S97) Play of Edit Mesh: Regina to and fro through the zones of the view of record cam_play_rec_ (cam_play_line), the view
    // through its camera after her (view_walk; the arrows or W A S D take her over)
    bool cam_play_ = false;
    int cam_play_rec_ = -1, cam_play_dir_ = 1;
    const DiscFile* cam_play_f_ = nullptr;
    float cam_play_s_ = -1;                             // her place along its line (mm from its start); -1: from where she is
    void cam_play_set(Loaded& L, int rec, bool on);
    bool cam_play_step(Loaded& L, const FileContent& c);   // a frame of it; false: off (or stopped now)
    bool cam_play_line(const FileContent& c, int r, float u0[2], float u1[2]);   // the line Play walks; false: too small to walk
    std::vector<GameCam> game_cams_;
    Bytes game_cams_key_;
    int cams_look_req_ = -1;   // 08.11.2026 (S22f): a camera record picked from another file or page - looked through once built
    // 03.12.2026 (S99, the player: "merge Cameras with Edit Mesh"): a room with Edit Mesh has its cameras there (the panel's Cameras,
    // ui_cams.cpp disp_cams) - its Cameras page opens Edit Mesh; a camera picked from the Room tab is looked through once the page
    // knows its two views (view_3d: disp_look_req_ of disp_look_req_f_); disp_cams_open_ - the panel's Cameras unfolded then;
    // cams_page_keep_ - the old Cameras page for the old checks only (--item cams, --cam-probe, --cam-keys, --units-probe,
    // --cams-walk, --manip-probe cam)
    int disp_look_req_ = -1;
    const DiscFile* disp_look_req_f_ = nullptr;
    bool disp_cams_open_ = false;
    bool cams_page_keep_ = false;
    bool cams_merged(const DiscFile* f);                // a room whose cameras are Edit Mesh's (it has mesh groups)
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.12): the Cameras view edits the fixed cameras (ui_cams.cpp): the eye and the target of
    // each dragged in the view (Shift: the height), its switch zones in its colour, its numbers in the panel. The "Regina" mark:
    // dragged over the floor, the view goes through the camera of the zone she stands in (the game's rule)
    void cams_load(Loaded& L);                          // RoomEdit::cams: the work folder's cameras.json, else the game's
    bool cams_save(Loaded& L, const fs::path& dir);     // cameras.json of RoomEdit::cams (Save to mods)
    std::vector<CameraRec> cams_now(const FileContent& c);   // the records the views look through: the edited ones once read
    void cams_lines(Loaded& L, std::vector<float>& lines);   // zones, eye - target lines, frames, in each camera's colour
    bool cams_viewport(const FileContent& c, bool hovered, float img_x, float img_y, float w, float h);   // true - took the mouse
    void cams_panel(Loaded& L);
    void cams_look(Loaded& L, int rec);                 // the view through that record's camera
    void cams_regina_set(Loaded& L, bool on);
    // the camera of her zone (the game's rule); apply: looked through; (S205) walk: she walked there - a camera that goes over does
    void cams_regina_step(Loaded& L, bool apply = true, bool walk = false);
    void cams_regina_look();                            // (S37o) the view through her camera (cams_reg_cam_)
    bool cams_regina_walk(Loaded& L, const FileContent& c);   // (S37o) the arrows walk and turn her
    // 11.11.2026 (S37u): the keys' walk of her place cams_reg_ (start: before her first move or turn; step: at each 50 mm of it);
    // view_walk - the keys walk her through a camera's view of the other pages; view_walk_probe - --poly-probe --item coll (true: done)
    bool regina_walk(Loaded& L, const FileContent& c, const std::function<void()>& start, const std::function<void()>& step);
    void view_walk(Loaded& L, const FileContent& c);
    bool view_walk_probe(Loaded& L, int n, const fs::path& dir, const std::function<void(const std::string&)>& line,
                         const std::function<void(bool, const std::string&)>& check);
    // 03.12.2026 (S100, the player: "transitions between the doors when I steer Regina in Edit Mesh's cameras: I step on a door's
    // trigger and it takes me to the room the door leads to; if the door has several triggers, a choice where to take her next,
    // which variation of the room"): on Edit Mesh a step of hers by the keys (view_walk) into a door's zone - a door line of the
    // room's script (ui_doors.cpp), on her floor - takes her through it: its room's Edit Mesh at the next frame's start (frame), she
    // at its arrival, facing its way, the view through the camera of her zone there (with View as Regina on: the ME camera over her
    // shoulder) (door_walk_arrive) - she walks on. The door: the
    // lines she steps into and the lines of the same door (door_same: the story's other ways of it); not a step inside a door she is
    // at (out of it and in again - again). Their ways (where to and the arrival) once each: one - at once, several - the choice
    // (door_walk_ui: 1 to 9, Esc or Stay here - she stays where she is)
    struct DoorWay { int to = 0, zone = 0, at[4] = {0, 0, 0, 0}; std::string key; };   // 0xSRR, its door, x y z and facing of 4096, its line
    std::vector<DoorWay> door_ways_;                 // the choice: its ways, of room door_ways_f_ (door_ways_open_: to be opened)
    const DiscFile* door_ways_f_ = nullptr;
    bool door_ways_open_ = false, door_ways_me_ = false;
    int door_ways_frame_ = -10;                      // the frame the choice was drawn last (the checks)
    float door_mid_[2] = {0, 0};                     // the middle of Edit Mesh's view: the choice opens there
    DoorWay door_go_;                                // a way taken: its room's Edit Mesh picked at the next frame's start, she
    const DiscFile* door_go_f_ = nullptr;            // arrives there as the view is built (nullptr: none)
    bool door_go_me_ = false, door_go_sel_ = false;  // (me: the ME camera on)
    int door_go_frame_ = 0;
    DoorWay door_came_;                              // the way she came by last, the frame and where she was put (the checks)
    int door_came_frame_ = -10;
    float door_came_at_[4] = {0, 0, 0, 0};
    std::vector<int> door_lines_at(Loaded& L, const float p[3]);   // the atoms of the door lines on her floor with p in their zone
    bool door_walk_step(Loaded& L, const float prev[3], bool me);   // her step from prev: true - a door taken (gone or the choice)
    std::vector<DoorWay> door_ways_of(Loaded& L, std::vector<int> door);   // a door's lines: their ways once each, the script's order
    void door_walk_take(Loaded& L, const std::vector<int>& door, bool me);   // one way - go, several - the choice
    void door_walk_go(const DoorWay& w, bool me);
    void door_walk_put(Loaded& L, const float at[4], bool me);   // she at x y z facing at[3] (radians), the view through her camera
    void door_walk_arrive(Loaded& L);
    void door_walk_ui();                                          // the choice (frame: the popups' place)
    std::string dwalk_probe_, dwalk_log_;   // --doorwalk-probe <dir> (checks, S100; <dir>/RoomBake - its own copy): a door of one way,
    int dwalk_probe_n_ = 0;                 // walking on there, the choice of a door of two (Stay, out and in again, the second way), View as Regina's
    void dwalk_probe(Loaded& L);
    // 11.11.2026 (S37p, the player: "an option so that Regina's model shows instead of this marker, in the walk, in the scene,
    // to turn it on and off"): her model of CORE where she stands, turned her way, in the game's motions of what the arrows
    // do (stand, walk, run, back, a turn on the spot; 0.2 s from one to the next); the panel's Model box (settings.json
    // ui.cams.reg_marker: the marker instead). false: none (the marker)
    bool cams_figure(Loaded& L);
    int cams_phase(Loaded& L);                          // the camera phase of the state the view shows
    void cams_probes(Loaded& L);                        // --cam-probe, --regina-at
    // 02.11.2026 (4.2 batch1 F8): the view's eye and target into the camera of record `first` (one step), then through it;
    // the right button's camera items (the camera of the zone there, look through, from the view)
    bool cams_from_view(Loaded& L, int first);
    void cams_menu(Loaded& L);
    // 03.12.2026 (S99): Edit Mesh's Cameras - every camera of the room under Original / Modern, in Modern too (a click: Original
    // through it); the picked fixed one moved there (From view, More) and in the studio's view (its eye and target dragged, its
    // zones); disp_cam_first - the first record of that fixed one's view (-1: none - Modern, a moving one, Page through)
    void disp_cams(Loaded& L, const std::vector<GameCam>& gviews);
    int disp_cam_first(Loaded& L);
    void disp_cam_zones(Loaded& L, float img_x, float img_y);   // the picked camera's zones in the studio's view (Zones)
    void disp_cam_handles(Loaded& L, ManipSpec& spec);  // its eye (a dot) and target (a ring) as the tool's handles there
    void disp_cam_drag(Loaded& L, const ManipOut& mo);  // a drag of one of them: every record of its view, one step
    std::string disp_cam_tip(Loaded& L);                // the tooltip of a handle under the mouse or in a drag ("": none)
    int disp_cams_frame_ = -1, disp_cams_rows_ = 0;     // the section drawn: its frame, its rows (--cammerge-probe)
    std::map<int, std::array<float, 4>> disp_cams_rect_;   // each row's box on the screen by its first record (--cammerge-probe)
    int disp_cam_hand_frame_ = -1, disp_cam_zone_frame_ = -1, disp_cam_zone_n_ = 0;   // the handles and zones drawn (the probe)
    int cams_sel_ = -1;                                 // the picked camera (its first record)
    const DiscFile* cams_room_f_ = nullptr;             // 08.11.2026 (S22f, audit): the room of cams_sel_ (another room built: none picked)
    int cams_drag_ = -1, cams_drag_part_ = 0;           // the camera dragged (its first record): 0 its eye, 1 its target
    Bytes cams_back_;                                   // 02.11.2026 (S1.3): the cameras at a drag's start (Esc, a right press: back)
    Bytes cams_lines_key_;                              // what the view's lines were made of
    int cams_look_idx_ = -1;                            // the record looked through and its bytes 44..57 (changed: look again)
    uint8_t cams_look_key_[14] = {};
    bool cams_regina_ = false, cams_reg_drag_ = false;
    const DiscFile* cams_reg_f_ = nullptr;              // the room her place is of
    float cams_reg_[3] = {0, 0, 0};                     // her feet (game mm)
    float cams_reg_last_[3] = {0, 0, 0};                // (S37k) her feet a step before (a holding camera moves with her)
    int cams_reg_rec_ = -1, cams_reg_sub_ = -1, cams_reg_look_ = -1;   // the record of her zone, its camera, the one looked through
    float cams_free_[6] = {0, 0, 0, 0, 0, 0};           // the Studio's view before her (eye, target)
    // 11.11.2026 (S37o): the camera of her zone as the game runs it (eye, target), apart from the view - a drag runs it under a
    // still view, the view goes through it when let go; ok: one there, rec: its record
    float cams_reg_cam_[6] = {0, 0, 0, 0, 0, 0};
    bool cams_reg_cam_ok_ = false, cams_reg_eat_ = false;   // eat: a drag put back - the press stays hers until let go
    int cams_reg_cam_rec_ = -1;
    // 29.12.2026 (S205, the player in ST10C: "the change from one camera to another is at once in the studio, and in the game it is an
    // interpolation... if it interpolates there, let them interpolate, one going over into the other; if they change at once, then at
    // once in the studio too"): a camera of the room whose record has the bit 0x40 (120 of the disc's 1008, in 42 rooms) does not cut
    // as she walks into its zone: the eye and the target go from where they are to their places, each at its speed (vm_cam_glide), 30
    // ticks a second - the rest cut, as before. cams_reg_to_ - their places by the record (a holding camera moves these on),
    // cams_reg_cam_ - where they are; cams_reg_end_ - a 36's end; cams_reg_off_ - how far she took the target of a 34 or 35 with her
    // (they come on at their record's place and hold as 32 and 33 from there)
    struct CamGlide {
        bool on = false, go[2] = {false, false};   // go: the eye, the target on its way (there: with its place at once)
        int spd[2] = {0, 0}, acc[2] = {0, 0};
        double at[6] = {0, 0, 0, 0, 0, 0};         // at the last tick
        float part = 0;                            // of a tick gone since
        float gone = 0;                            // the ticks since it came on (checks)
    } cams_glide_;
    float cams_reg_to_[6] = {0, 0, 0, 0, 0, 0}, cams_reg_off_[3] = {0, 0, 0};
    int cams_reg_end_ = 0;
    void cams_reg_put(const float e[3], const float t[3]);   // her camera there, at once
    void cams_glide_start(const uint8_t* rec);               // a camera comes on: goes over or cuts
    void cams_glide_run(const FileContent& c);               // each frame after her walk
    void cams_glide_probe(Loaded& L);                        // DCME_PROBE_CAM_GLIDE (checks)
    int cams_glide_step_ = -1;
    float cams_reg_yaw_ = 0;                            // (S37o) where she faces (radians; forward: sin, cos on x, z)
    float cams_reg_grab_[2] = {0, 0};                   // (S37o) a drag: her feet less the mouse's point on her floor at the press
    float cams_reg_back_[9] = {};                       // (S37o) a drag's start: her feet, her camera (Esc, a right press: back)
    int cams_reg_back_i_[4] = {-1, -1, -1, 0};          // its record, camera, camera's record, ok
    // 11.11.2026 (S37p): what the arrows do this frame (go: 1 forward, -1 back; turn: 1 right, -1 left; run: Shift); her model
    // shown (the marker not drawn), its motion (in CORE's set), its time, the blend from the pose shown before; checks: its
    // soles against her feet, its height (mm), where its toes point against her facing (degrees)
    int cams_walk_go_ = 0, cams_walk_turn_ = 0;
    bool cams_walk_run_ = false, cams_fig_shown_ = false;
    int cams_fig_m_ = -1;
    float cams_fig_t_ = 0, cams_fig_mix_ = 1;
    FramePose cams_fig_from_{}, cams_fig_now_{};
    float cams_fig_low_ = 0, cams_fig_top_ = 0, cams_fig_toes_ = 0;
    // 11.11.2026 (S37q, the player: "if somewhere else Regina herself shows, and other characters, put them there" - not the
    // doors' posts): a frame's figures - the Cameras page's Regina (cams_figure), View as Regina and a moving camera's spot of
    // her (ui_view.cpp), the Script Timeline's actors at the playhead (scn_tl_overlay) - one list (a new frame's first add
    // starts it again), put into the view before its next render (fig_commit; none added - the view's figure goes). One switch
    // for all: Model on Cameras, Models on the Timeline (settings.json ui.cams.reg_marker: the markers)
    std::vector<View3D::FigTri> figs_, figs_set_;
    std::vector<View3D::FigTri> figs_scene_set_;        // 11.11.2026 (S38e): what the view through the game's camera was given
    int figs_fr_ = -1;
    const DiscFile* figs_f_ = nullptr;                  // the room whose video memory pictures them
    void fig_commit();
    void fig_commit_to(View3D& v, std::vector<View3D::FigTri>& set);   // (S38e) the same into another view (set: what it has)
    bool fig_models() const;
    void fig_models_put(bool on, bool save = true);
    // a model in a pose (bone transforms: pose_bones or rest_bones) at its feet (game mm), turned by yaw (radians; its +z where
    // it faces: sin, cos on x, z), into the frame's figures; only the vertices of its polygons. low, top: its lowest and highest
    // y; toe: (Regina's) where her feet point, summed (checks)
    void fig_add(Loaded& L, const Model& md, const std::vector<BoneXf>& bx, const float at[3], float yaw, float* low = nullptr,
                 float* top = nullptr, float* toe = nullptr);
    bool regina_stand_fig(Loaded& L, const float at[3], float yaw);   // her model standing there (CORE's 26), looped by the clock
    // a Timeline actor at the playhead: its model in what the run has it play (VmActor::play) at `tick`; false - no model (the
    // marker then). top: its highest y; why: its model and motion in words (--stl-probe)
    bool vm_actor_fig(Loaded& L, int k, const VmActor& a, int tick, float* top, std::string* why = nullptr);
    std::string stl_fig_why_[kVmActors];
    int cam_probe_ = -1;                                // --cam-probe N (checks): camera N moved, undone, redone, saved
    // 02.11.2026 (4.2 batch1 F8): --cam-keys N (checks): camera N picked, Ctrl+Shift+F by ImGui's input over the view, Ctrl+Z
    int cam_keys_ = -1, cam_keys_step_ = 0, cam_keys_at_ = 0;
    float cam_keys_xy_[2] = {0, 0};
    void cams_keys_feed();
    void cams_keys_probe(Loaded& L, float x0, float y0, float vw, float vh);
    bool regina_probe_ = false;                         // --regina-at x,z[,x2,z2] (checks): the mark there, then walked there
    float regina_probe_at_[4] = {0, 0, 0, 0};
    int regina_probe_n_ = 0;
    // 11.11.2026 (S37o): --cams-walk <dir> (checks): the Zones box, a drag and one put back by ImGui's mouse, the arrows; in: what
    // the feed holds down - 1 the left button, 2 Up, 4 Down, 8 Left, 16 Right, 32 Esc, 64 Shift
    std::string cams_walk_;
    int cams_walk_step_ = 0, cams_walk_at_ = 0, cams_walk_in_ = 0, cams_walk_sent_ = 0;
    float cams_walk_xy_[2] = {0, 0};
    void cams_walk_feed();
    void cams_walk_probe(Loaded& L, const FileContent& c, float x0, float y0, float vw, float vh);
    // 09.11.2026 (S32): the Light sources page (ui_lights.cpp) - the room's lamp table (lights.h) as bulbs in the view: a point
    // light (a sphere or a capsule source, its reach), the ambient light, a directional light; dragged and turned in the view, the
    // numbers in the panel; Save to mods writes lights.json (the build puts the table back into the room, convert.cpp)
    void lights_load(Loaded& L);                        // RoomEdit::lights: the work folder's lights.json, else the game's
    bool lights_save(Loaded& L, const fs::path& dir);   // lights.json (as the game's: the file goes)
    // 27.12.2026 (S204): the lights of a room in memory follow their file when it changes outside the studio (ui_history.cpp); at_once -
    // now (a room picked, its lights about to be saved, baked or copied), else twice a second; lights_files: the files they are read from
    void lights_poll(Loaded& L, bool at_once);
    std::string lights_files(Loaded& L);
    void lights_out_probe();                           // DCME_PROBE_LIGHTS_OUT (checks)
    int lights_out_step_ = -1;
    void lights_lines(Loaded& L, std::vector<float>& lines);   // the picked one's reach, source and direction, posts to the floor
    // 25.12.2026 (S193, the player of ST60F's lift: "there are lifts in the game that work by running these wall polygons round, hiding
    // and showing them in time ... I placed the lights at the lamps drawn on the wall ... I want the lamps to ride with this scenery";
    // "I must have a choice where to go, to the first floor, to the second, and the segments put in or taken away as the game's scripts
    // do it. The same with the corridors"): the rides of a room on the Light sources page (ui_ride.cpp; rides.h) - its big pieces that go
    // while she stands, found by running its script from every door with every answer: the list over the view, Play, the time, the floors
    struct RideList {
        std::string sig, script, err;                   // sig: the room, its script and its doors; script: the room and the script alone
        std::vector<RoomRide> v;
        std::vector<std::string> name;                  // "1F to B1", "Story: 1F to B3"
        std::vector<ScriptAtom> atoms;                  // the script it was found in
        std::vector<char> big, cams;                    // the groups that are big pieces; the slots a camera orders (ride_cam_sorts)
        std::set<uint32_t> gps;                         // the groups that ride in some ride
        int runs = 0;
        double ms = 0;
    };
    struct RideCopy {                                   // a piece of the room at the place its CREATE gives it: a lamp hangs on one
        int gi = -1, lead = -1, copies = 1;             // its group; its entry of RoomEdit::pieces; at how many places the room has it
        int ring = 1, turn[4] = {0, 0, 0, 0};           // how many of its group are turned as it is: the sections of a ring; its turn, its motion
        int all = 1;                                    // (S195) as many, the later versions' too
        std::vector<int> as;                            // (S195) the copies of its piece made anew, or of the one it was made of, at this place (dc_lamp_anew)
        uint32_t gp = 0;
        int at[3] = {0, 0, 0};
        bool late = false, turned = false, rides = false;   // a later version of the room; turned or animated; it goes in some ride
        std::vector<int> tris;                          // its triangles in the view's list (view_tris_)
        std::map<uint64_t, int> by;                     // ride_tri_key -> its triangle
        float lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};     // its box from that place
    };
    struct RideAt {                                     // a big piece after a tick, as the game follows it (dc_lmst_ride_now)
        int gi = -1, copy = -1, p[3] = {0, 0, 0};       // the place it stood at last (its light, its lamps are of that one); where it is
        int made = -1;                                  // the place its CREATE gave it
        uint8_t on = 0, way = 0, jumped = 0, fade = 20; // way: on its way; jumped: put to the ring's other end since
        int lamp[3] = {0, 0, 0};                        // where the lamps of its place are then (dc_lamp_ring), fade - how lit: 0..20
    };
    struct RideLamp {                                   // where a lamp is now (its move, mm), how much of it is lit
        float d[3] = {0, 0, 0}, lit = 1.f;
        int in = 2;                                     // the piece it hangs on: 2 - there and drawn, 1 - there, not drawn, 0 - gone
        int on = -1;                                    // (S195) the copy it hangs on now: its own, else that piece made anew
    };
    struct RideLit { int best = -1; std::map<uint64_t, int> top; };   // a riding group: its brightest place, each polygon's (copies)
    struct RideGo {                                     // (S195) how a piece goes now: the copy whose place it is of (-1 no big piece), on its way
        int home = -1, carries = 1;                     // (own - still in the light of that place), its lamps with it (ride_carries), off its place
        bool way = false, own = false, away = false;
        const RideLit* lit = nullptr;
    };
    std::map<int, std::set<int>> ride_vers_;            // a ring's group -> the groups that are versions of its section (the walls with a door)
    std::shared_ptr<const RideList> ride_list_;
    const DiscFile* ride_list_f_ = nullptr;
    std::future<std::shared_ptr<const RideList>> ride_job_;
    const DiscFile* ride_job_f_ = nullptr;
    bool ride_wait_ = false;   // for the doors of the rooms (a run starts at one)
    int ride_pick_ = -1;                                // the ride shown, -1 - the room as it stands
    const DiscFile* ride_f_ = nullptr;                  // of that room
    std::string ride_id_, ride_sig_;                    // its name for the script (RoomRide::id), the list it is of
    bool ride_play_ = false;
    double ride_t_ = 0;                                 // the playhead: a tick of the run
    int ride_from_ = 0, ride_to_ = 0;                   // what of the run is shown
    std::shared_ptr<const RoomTimeline> ride_tl_;
    std::map<int, std::shared_ptr<const VmState>> ride_st_;      // the last states asked
    std::map<int, std::shared_ptr<const RidePainted>> ride_pt_;  // what is painted over at a tick
    std::map<int, std::vector<RideAt>> ride_track_;     // a slot -> its big piece, tick by tick
    std::string ride_track_k_;
    int ride_back_state_ = -1;                          // the state of the view and Dynamic before it
    bool ride_back_dyn_ = true;
    std::string ride_copy_k_;                           // the view's mesh and the list ride_copy_ is of
    std::vector<RideCopy> ride_copy_;                   // [0] - the room's body no CREATE names
    std::vector<int> ride_tri_;                         // each triangle's copy, -1 none
    std::map<int64_t, int> ride_of_at_;                 // a CREATE (VmSection::at) -> its copy
    std::vector<std::array<float, 9>> ride_base_;       // pick_tris_'s places as room_mesh set them
    unsigned ride_base_gen_ = 0;
    std::vector<DcLampPoly> ride_poly_;                 // the polygons of the light map (dc_lampride.h)
    std::string ride_poly_k_;
    std::map<int, RideLit> ride_lit_;
    std::string ride_lit_k_;
    std::vector<int> ride_ids_;                         // (S195) gb_poly_ with what a piece made anew takes of the former one (ride_lend)
    std::vector<int> ride_own_;                         // each lamp's copy (-1: it hangs on nothing)
    std::vector<char> ride_over_;                       // (S207) 1 - a light over its piece (ride_over_of)
    std::string ride_own_k_;                            // the lamps and the mesh it is of
    std::vector<RideLamp> ride_lamp_;                   // each lamp of the room now
    std::vector<float> ride_xf_;                        // the moves of the sections drawn now (12 floats: set_moves)
    std::vector<int> ride_at_xf_;                       // a copy -> its move there (-1 at its place, -2 not drawn)
    std::string ride_shown_;                            // what of it the view has
    std::vector<float> ride_row_;                       // (S194) the lamps' row the view has now (relight_live_row's, their way home in it)
    std::vector<uint8_t> ride_stands_;                  // each triangle: 1 - it stands while they ride, its light goes after them; empty - all at home
    int ride_hot_ = -1;                                 // the piece under the mouse in Hangs on: outlined
    float ride_x0_ = 0, ride_y0_ = 0;                   // the view's corner (the checks' dump)
    std::vector<RoomLight> ride_was_;                   // the lamps at a drag's start, where they stand
    std::vector<int> ride_was_own_;
    bool ride_on(const Loaded& L) const { return ride_pick_ >= 0 && ride_tl_ && ride_f_ == L.c.file; }
    bool ride_here(const Loaded& L) const { return ride_list_ && ride_list_f_ == L.c.file && !ride_list_->v.empty(); }
    bool ride_fresh(Loaded& L);                         // the room has rides (the list is there; else it is being found: false)
    void ride_set(Loaded& L, int pick);                 // a ride picked, -1 - the room as it stands
    void ride_leave();
    std::shared_ptr<const VmState> ride_state(int tick);
    void ride_copies(Loaded& L);
    void ride_track(Loaded& L);
    void ride_light(Loaded& L);
    void ride_polys(Loaded& L);
    int ride_piece(Loaded& L, const RoomLight& l, bool rule = false);     // the copy a lamp hangs on, where it stands; rule: by the rule alone
    void ride_bind(Loaded& L);                          // ride_own_: what each lamp hangs on
    std::vector<int> ride_hang(Loaded& L, bool shown = false);   // ride_own_ as it is now, empty - a room with no rides; shown - the lamps are where the view has them
    void ride_frame(Loaded& L);                         // each frame of the page: the pieces and the lamps where they are now
    void ride_lamps(Loaded& L);                         // ride_lamp_ now
    void ride_bar(Loaded& L, ImVec2 p, ImVec2 sz);       // the list, Play, the floors and the time over the view
    ImVec2 ride_bar_size(Loaded& L, float room);        // in one row or two, 0 - the room has no rides
    void ride_lamp_ui(Loaded& L, const std::vector<int>& G);   // the lamp panel's Hangs on, On every section
    std::string ride_copy_name(const RideCopy& c) const;
    std::vector<int> ride_mates(const std::vector<RoomLight>& V, const std::vector<int>& own, int i) const;   // the same lamp on the ring's other sections
    void ride_follow(Loaded& L, const std::vector<RoomLight>& was, const std::vector<int>& own, const std::vector<int>& moved);
    int ride_every(Loaded& L, const std::vector<int>& G, bool on, std::string* why = nullptr);   // on - on each section of its ring, off - alone
    // where they are now (shown - where the view has them in a ride, null - where they stand); was, own - before it: they keep to their ring
    void ride_drop(Loaded& L, const std::vector<int>& G, const std::vector<RoomLight>* shown, const std::vector<RoomLight>* was, const std::vector<int>* own);
    bool ride_is(int c) const { return c > 0 && c < (int)ride_copy_.size() && ride_copy_[(size_t)c].rides; }
    int ride_near(const RoomLight& l, const std::vector<DcLampPoly>& P, int gi, float& far_) const;   // the nearest of the group gi, -1 - of what stands
    void ride_pin(Loaded& L, int i, int c);             // the lamp i goes on hanging on the copy c
    int ride_take(Loaded& L, const std::vector<char>& del);   // the marked lamps deleted, the picked ones stay picked
    void ride_done(Loaded& L, const std::vector<int>& G, const std::vector<RoomLight>& was, const std::vector<int>& own, const std::vector<RoomLight>* shown);
    void ride_settle(Loaded& L, const std::vector<int>& G, const std::vector<int>& own);         // it came to hang on a ring: on every section
    struct RideNew { int i = -1, shown = 0, src = -1; };   // a light added since the last frame; shown - its place is where the view shows it; a copy of src
    std::vector<RideNew> ride_new_;
    const DiscFile* ride_new_f_ = nullptr;
    int ride_new_at_ = 0;                               // the frame it was added in
    std::vector<RoomLight> ride_pan_was_;               // the panel's change under way: the lamps before it, what each hung on, the ones changed
    std::vector<int> ride_pan_own_;
    std::set<int> ride_pan_g_;
    const DiscFile* ride_pan_f_ = nullptr;
    int ride_pan_at_ = 0;
    bool ride_adding(const DiscFile* f) const {         // not all of it done yet
        return (!ride_new_.empty() && ride_new_f_ == f && frame_no - ride_new_at_ <= 3) || (!ride_pan_g_.empty() && ride_pan_f_ == f && frame_no - ride_pan_at_ <= 3);
    }
    void ride_new(Loaded& L);
    void ride_panel(Loaded& L, const std::vector<RoomLight>& was, const std::vector<int>& own);   // what the panel changed goes to the ring's others
    void ride_mark(ImDrawList* dl, float x0, float y0);
    // 1 - it goes with the light it was baked with, 0 - only at its place, -1 - not there either
    static int ride_carries(const std::vector<RoomLight>& V, const std::vector<int>& own, const std::vector<RideLamp>& at, const std::vector<RideCopy>& copy, const RideCopy& C);
    std::string ride_out(const Loaded& L) const;        // a digit a light: 1 - it is out on the way; "" - no ride is shown
    void ride_probe(Loaded& L);                         // checks: DCME_RIDE_DUMP=<file>
    // what the page and a scene share: the copies out of the script's pieces, how many places each has and which are versions of a
    // ring's section, the track of the big pieces of a run, what a lamp hangs on, where the lamps are at a tick (a, f of the way to b)
    static void ride_lay(const json& pieces, const RideList* list, std::vector<RideCopy>& copy, std::vector<int>& lead, std::map<int, int>& zero,
                         std::map<int64_t, int>& of_at);
    static bool ride_alike(const RideCopy& a, const RideCopy& b);
    static bool ride_twins(const RideCopy& a, const RideCopy& b);
    // (S195) the polygons of a piece made anew whose group is not baked: those of the former piece at the same corners (id - each
    // triangle's polygon, tri - its corner and edges); the light of the riding groups; how a section goes; the polygon its triangle takes
    // (from - the copy it was baked at, -1 - its own place); the lamps' row with the lamps where they are (false - all at home)
    static void ride_lend(const std::vector<RideCopy>& copy, const std::vector<std::array<float, 9>>& tri, const View3D::GameLight& G, std::vector<int>& id);
    static void ride_light_of(const std::vector<RideCopy>& copy, const std::vector<int>& id, const View3D::GameLight& G, std::map<int, RideLit>& out);
    static RideGo ride_go(const std::vector<RoomLight>& V, const std::vector<int>& own, const std::vector<RideLamp>& at, const std::vector<RideCopy>& copy,
                          const std::map<int, std::vector<RideAt>>& track, const std::map<int, RideLit>& lit, int c0, int slot, int tick);
    static int ride_take_light(const std::vector<RideCopy>& copy, const std::vector<int>& id, const View3D::GameLight& G, int c0, uint64_t key, int own, const RideGo& S,
                               int live, int& from);
    static bool ride_row(const std::vector<RoomLight>& V, const std::vector<RideLamp>& at, std::vector<float>& row);
    static void ride_count(std::vector<RideCopy>& copy, const std::vector<std::array<float, 9>>& tri, std::map<int, std::set<int>>& vers);
    static void ride_track_of(const FileContent& f, const std::vector<char>& cams, const RoomTimeline& T, int nt, const std::vector<RideCopy>& copy,
                              const std::map<int, std::set<int>>& vers, const std::map<int64_t, int>& of_at, std::map<int, std::vector<RideAt>>& out);
    static int ride_piece_of(const RoomLight& l, bool rule, const std::vector<RideCopy>& copy, const std::vector<DcLampPoly>& poly);
    // 29.12.2026 (S207, the game's rule of that day: gpu_vk_lampride.inl, LrBulb::over): a lamp is out while its piece is hidden, for it is
    // drawn on that piece. One hung on it by hand with nothing of it within DC_LAMP_REACH is a light OVER the piece (the two over the boat of
    // ST60C, 3 m over her head): it goes along and burns on where the piece is while the script hides it (the scene of her death there)
    static bool ride_over_of(const RoomLight& l, int own, const std::vector<DcLampPoly>& poly);
    static void ride_lamps_of(const std::vector<RoomLight>& V, const std::vector<int>& own, const std::vector<char>& over, const std::vector<RideCopy>& copy,
                              const std::map<int, std::vector<RideAt>>& track, const VmState& s, const RidePainted* paint, int a, int b, float f, std::vector<RideLamp>& out);
    // 25.12.2026 (S193, the player: "to be able to show the lamps, their shapes and the other marks during the cutscene ... when a lift
    // moves or the location goes ... so that I can see with my eyes where the lamps are, how they move, what becomes of them"): Lamps
    // beside Models on the timelines - the room's lights over both views at the playhead, riding with the walls they hang on
    struct RideSet {                                    // of the run a page plays: made of the room's data, not of what the view holds
        std::string key, own_k, track_k, now_k, map_k, glow_k;
        std::vector<int> poly_tri;                      // (S197) each of poly's triangle in T
        std::vector<MTri> T;                            // (S195) the room's triangles where their CREATEs put them (its copies' tris), their corner and edges,
        std::vector<std::array<float, 9>> tri;          // their polygons of the map scm_ (map_k) and flags, the light of the riding groups
        std::vector<int> id;
        std::vector<uint8_t> flag;
        std::map<int, RideLit> lit;
        std::vector<RideCopy> copy;
        std::map<int, std::set<int>> vers;
        std::map<int64_t, int> of_at;
        std::vector<DcLampPoly> poly;
        std::vector<int> own;
        std::vector<char> over;                         // (S207)
        std::map<int, std::vector<RideAt>> track;
        std::vector<RideLamp> lamp;
        RidePainted paint;                              // (S195) what another version is painted over at the tick
    };
    RideSet ride_scn_;
    void ride_room(Loaded& L, RideSet& R);
    // 25.12.2026 (S195, the player on ST60F's Timeline with My light on: "the light goes out half way ... how do I turn it back on? I set the
    // light in ST60F"): the box My light did nothing there, both views drew the game's painted light. Now a scene is lit by the room's light
    // map as a ride of the Light sources page is: each piece with its own light where the script has it, the lamps where they are then
    struct SceneMap {
        std::string key, sky_k;                         // the map it is ("" - none), the moon and the fixtures are of that one
        View3D::GameLight g;                            // its light
        std::vector<float> v12;                         // each polygon's corners as it was baked, its record of the room
        std::vector<uint32_t> rec;
        float tau = 48.f;
        bool quick = false;                             // the live light
        RoomLook look;
    };
    SceneMap scm_;
    std::string scm_bad_;                               // a map file that could not be read
    bool scm_no_ = false;                               // he has lights in the room and no map of them is baked
    bool scene_map(Loaded& L);
    struct SceneLit {                                   // of the scene's mesh at the tick (disp_mesh_)
        std::string key;
        std::vector<int> poly, lof;
        std::vector<uint8_t> flag, stands;
        std::vector<float> ld, row;
    };
    SceneLit scl_;
    std::string scl_up_[2], scl_at_[2];                 // what each view has: the map, the mesh and the tick (0 the studio's view, 1 the camera's)
    bool scene_light(Loaded& L, View3D& v, int w);      // false - the scene stays in the game's light
    const std::vector<RideLamp>* scene_lamps_at(Loaded& L);
    bool scene_lamps() const;                           // the switch (settings.json "ui": {"timeline": {"lamps": 1}})
    void scene_lamps_put(bool on);
    void scene_lamps_box(const char* id);
    const std::vector<RideLamp>* scene_lamps_now(Loaded& L);   // each light at the playhead of the run shown, null - none shown
    void scene_lamps_lines(Loaded* L, View3D& v);       // their shapes into a view before it is drawn (or none)
    void scene_lamps_bulbs(Loaded& L, const View3D& v, float x0, float y0, float w, float h);   // their marks over it
    // the room's lamps where they are now, while it lives (their numbers in RoomEdit are where they stand)
    struct RideShift {
        App& a;
        Loaded& L;
        std::vector<std::array<int, 3>> d;
        bool on = false;
        RideShift(App& a_, Loaded& l) : a(a_), L(l) { put(); }
        ~RideShift() { off(); }
        void put();
        void off();
    };
    void lights_marks(Loaded& L, int hov, const float* col, const float* hcol, std::vector<float>& lines);   // another page's view
    void lights_bulbs(Loaded& L, float x0, float y0, float w, float h, bool own, const View3D* view = nullptr,
                      const std::vector<RideLamp>* at = nullptr);   // the bulbs over the view (own: its page; at: where a scene has them, S193)
    void lights_at_lines(Loaded& L, const std::vector<RideLamp>& at, std::vector<float>& lines);   // (S193) their shapes there
    bool lights_viewport(const FileContent& c, bool hovered, float img_x, float img_y, float w, float h);   // true - took the mouse
    void lights_panel(Loaded& L);
    void lights_one_panel(Loaded& L);                   // (S184) the picked lamp's numbers, several - what they share
    void lights_emis_section(Loaded& L);                // the room's emissive areas
    void lights_menu(Loaded& L);                        // the right button's items: the picked one's Delete, Duplicate
    void lights_add_items(Loaded& L, const float at[3]);   // the Room tab's "+" and other pages' menus: Point, Spot, Ambient, Directional
    bool lights_add(Loaded& L, int type, const float at[3]);   // a light of that type at the point, picked (S145: 100 + n - template n)
    bool lights_fit(Loaded& L, int t);   // (S156) template t fitted to the room's polygons picked with Ctrl in the view: added, picked
    bool lights_fit_type(Loaded& L, int type);   // (S179) the Add row's light (LT_*) fitted to them as a template is: added, picked
    // (S156) the view's object of the room's polygons seeds (9 floats a triangle, as the view has them), each triangle once: what
    // Camera collision's Ctrl+double click takes (ui_camcoll.cpp); none - why: 1 the room's floor, wall or ceiling, 2 joined over 4 m
    // 22.12.2026 (S185, ui_pick.cpp): one pick of the room's polygons for every page - the last page that changed its pick gives it here
    // (the polygons' keys, a number that grows), the others take it when they are on; ppick_disp_, ppick_room_ - the number Edit Mesh and
    // the two pages with a pick of triangles (Light sources, Camera collision) have; ppick_rn_ - how many polygons those two show
    struct PolyPick {
        const DiscFile* f = nullptr;
        std::set<PolyKey> keys;
        unsigned gen = 0;
    } ppick_;
    unsigned ppick_n_ = 0, ppick_disp_ = 0, ppick_room_ = 0;
    int ppick_rn_ = 0;
    std::set<PolyKey> ppick_seen_;   // Edit Mesh's pick as given or taken last
    std::vector<RoomPickTri> room_object(Loaded& L, const std::vector<RoomPickTri>& seeds, int& why);   // (S156) why: 1 the room's shell, 2 over 4 m
    void room_tri_keys(Loaded& L, std::vector<PolyKey>& out);
    std::set<PolyKey> room_pick_keys(Loaded& L, int* others = nullptr);
    void room_pick_sync(Loaded& L);
    void disp_pick_sync(Loaded& L);
    bool room_pick_object(Loaded& L, std::vector<RoomPickTri>& s);
    void room_box_pick(Loaded& L, float x0, float y0, float x1, float y1, bool add);
    struct MeshHit;   // (below)
    bool room_pick_mouse(Loaded& L, bool hov, bool busy, float x0, float y0, MeshHit& h, bool& on);
    void lights_rows(Loaded& L, std::vector<DzRow>& out);
    void lights_mark_pts(Loaded& L, std::vector<float>& out);   // id, x, y, z of each bulb (a click picks it)
    std::string lights_title(Loaded& L, int i);         // "Lamp 3", "Ambient light", "Directional 1", "New point light 2"
    void lights_probes(Loaded& L);                      // --lights-probe <dir> (checks)
    void look_probes(Loaded& L);                        // (S38h) --look-probe <dir> (the room's looks, shots)
    void lights_lit(Loaded& L);                         // (S36) the view lit by the table the lights make (View3D::LitTable)
    bool lights_lit_ = true;                            // (S36) the page's Lit (off: the studio's own shading; since S130 the checks' only)
    int lights_lit_mode_ = -1;                          // Lit: 0 as in the game (S37j), 1 every lamp adds its light, 2 as the PS1 lights Regina;
                                                        // (S123) 3 Original (the painted light, the game now), 5 Unlit (each polygon's own
                                                        // colour); 14.12.2026 (S130): 6 My light + original (the painted light and what the
                                                        // lamps add over it); -1 not picked yet (light_view); 1, 2 the checks' only; 4 gone
    // 14.12.2026 (S130, the player: "a light switch in the view, like Dynamic and the drop-down Show, to see it on every page: Unlit,
    // my light, my light and the original light shown at once, just the original light, and that's all"): the Light list over the
    // view (light_list, on state_corner's bar) - one pick for every page of a room. Not picked yet: the Lights page My light, the
    // other pages Original (the room as the game draws it now)
    int light_view() const { return lights_lit_mode_ >= 0 ? lights_lit_mode_ : sel_.k == K_LIGHTS ? 0 : 3; }
    const char* light_view_name() const;               // "My light", "Original", ... (the checks' own views: their own names)
    void light_list(float w);
    // 14.12.2026 (S138, the player: "just a tick to switch My light and Original ... a tick of its own, because now it is awkward
    // to open it and click every time"): the box My light before the Light list (light_list); its rect for the checks
    // (mylight_feed: DCME_PROBE_MYLIGHT_CLICKS clicks it with ImGui's mouse)
    float mylight_box_[4] = {0, 0, 0, 0};
    void mylight_feed();
    int lights_sel_ = -1;                               // the picked light (its place in RoomEdit::lights)
    // 10.11.2026 (S37c, the player: "pick several lamps at once ... their shared parameters, the same ones set to several"):
    // two or more picked (Ctrl+click a bulb or a row, Shift+click a row, Ctrl+A); lights_sel_ is one of them - the arrows' one
    std::vector<int> lights_grp_;                       // sorted; empty - one picked or none
    int lights_press_ = -1;                             // the bulb a press in the view is on (-1: none)
    bool lights_press_in_ = false, lights_press_ctrl_ = false;   // it was picked at the press, Ctrl was down
    std::vector<int> lights_gb_;                        // the picked ones' colours at the group's Brightness drag's start (3 each)
    std::vector<int> lights_picked(int n) const;        // the group, or the one picked, or none (places under n)
    bool lights_is_picked(int i) const;
    void lights_toggle(int i);                          // Ctrl+click: it joins the picked, or leaves them
    void lights_fix_pick(int n);                        // the picks within a list of n (Undo, Revert, a delete)
    void lights_group_panel(Loaded& L, const std::vector<int>& G);   // the fields all of them have
    const DiscFile* lights_room_f_ = nullptr;           // the room of lights_sel_
    std::vector<RoomLight> lights_back_;                // the lights at a drag's start (Esc, a right press: back)
    bool lights_back_on_ = false;
    std::string lights_lines_key_;                      // what the view's lines were made of
    std::string lights_probe_, lights_probe_log_;       // --lights-probe <dir>
    int lights_probe_n_ = 0;
    // 12.11.2026 (S38h): --look-probe <dir> (--select STxxx --item lights): Lit As in the game of the real RoomBake (only read)
    // with each look of --look-set "shadow,painted,smooth,bounce;..." (bounce -1: the game's own), a shot through each view of
    // --look-cams "0,2" (none: every view)
    std::string look_probe_, look_set_, look_cams_;
    int look_probe_n_ = 0;
    std::string lights_game_mod_;                       // --lights-game-mod <lights.json> (S37j): As in the game once more with a copy of
                                                        // that file as the temporary mod's (only read)
    // 10.11.2026 (S36, the player: "then into the bake, so that the light too is set by default as in the studio"; the main
    // session's contract): Bake lights - the whole list as RoomBake\lights\STxxx.json (dc-lights-1, made_by "DinoCrisisME Studio",
    // made); the page starts from that file when the mod has no lights.json of the room; its state as the collision's (R8)
    fs::path lights_bake_file(Loaded& L, bool out = false);   // RoomBake\lights\STxxx.json; (S116) a public studio's: the package's
                                                        // bake\lights, else RoomBake's; out: the one Bake lights writes ("" - no folder, no table)
    bool lights_bake_write(Loaded& L);                  // written as the studio's (the disc's table too), E.msg says what
    // 22.12.2026 (S182, the audit's "Light sources: three buttons that bake into one", his "I agree with all of it"): Bake lights -
    // the lights put where the game reads them (the base of all rooms when changed, RoomBake's copy, the mod's lights.json), their
    // light map baked, the build; Bake all lights - every room with lights of its own the same way. One line says how the map stands
    bool lights_store(Loaded& L, bool& mod);            // before the map: false - not written, E.msg says why; mod: the mod's file written
    void lights_bake_press(Loaded& L);                  // Bake lights
    void lights_bake_all();                             // Bake all lights: the batch starts (lmb_)
    bool lights_keep_ = false;                          // lights_save writes the mod's file though the lights are as RoomBake's
    std::string lights_base_sha1();                     // the base's file as it is now ("" - none)
    std::string lk_sha_key_, lk_sha_;
    void lights_bake_row(Loaded& L);                    // the buttons and the state of the map, under the hint line
    void lights_bake_read(Loaded& L);                   // the file read again when it changes (lb_*)
    std::string lights_bake_state(Loaded& L);           // Not baked, Baked, Baked, changed since, Auto-types[, changed since], Baked, not taken
    std::string lb_file_, lb_err_;
    fs::file_time_type lb_t_{};
    bool lb_have_ = false, lb_ok_ = false, lb_auto_ = false;   // the file is there, read, the game's auto-types
    std::vector<RoomLight> lb_list_;                    // its lights
    RoomLook lb_look_;                                  // (S38h) its look
    std::string lb_made_;                               // (S37j) its made_by: auto-light, the studio's, auto-types
    // 13.12.2026 (S123, the player: "the defaults for all the rooms at once ... the base, then I go room by room"): the base of
    // every room's look - a number a room does not set itself is the base's (his studio: RoomBake\lights\_base.json; a public one:
    // the package's rooms\_lights_base.json); the panel's All rooms edits it, Save writes it
    fs::path lights_base_file();                        // where it is saved: "" - no folder for it
    fs::path lights_base_in();                          // (S182) the one the game takes: a game mode with none of its own - the mod's under it, else RoomBake's
    void lights_base_read();                            // the file read again when it changes (the panel's edits stay)
    bool lights_base_save(std::string& err);            // none set: the file goes
    // 17.12.2026 (S165, the player: "pick some light source in some room and make a new template of it ... it is added to the
    // templates, then I take it from the templates and use it in any room"): his own templates (his studio:
    // RoomBake\lights\_templates.json; a public one: the package's rooms\_lights_templates.json) after the built-in ones
    fs::path lights_tpl_file();                         // "" - no folder for it
    void lights_tpl_read();                             // the file read again when it changes (twice a second at most)
    bool lights_tpl_write(std::string& err);            // all of them into the file
    bool lights_tpl_make(Loaded& L, const RoomLight& l, const std::string& name, std::string& err);   // one of the light (a name there: replaced)
    void lights_tpl_popups(Loaded& L);                  // the windows: a new one's name, Rename, Delete
    RoomLook look_eff(const RoomLook& k);               // k with the base's numbers where it sets none
    bool look_table(RoomLook& k, const RelightJob& dj);   // (S184) the numbers: this room's and all rooms' in one table
    RoomLook lk_base_, lk_base_file_;                   // the panel's base, the file's
    std::string lk_base_path_, lk_base_err_;
    fs::file_time_type lk_base_t_{};
    bool lk_base_have_ = false;
    double lk_base_at_ = -1.0;                          // when the file was looked at (twice a second at most)
    // 10.11.2026 (S37j, the player: "you need to move the correct lighting into the studio completely, so that it shows the same
    // as the game shows it now"): Lit "As in the game" - the room's light map baked as the game bakes it (relight.h: the ambient,
    // the directional lights, the lamps with the walls' shadows, the spots, two bounces, the materials' tone) on a thread of its
    // own, the moon of a room with sky, the glowing fixtures' light; the painted light where the game has no light file to bake
    void lights_game(Loaded& L);                        // each frame of Lit "As in the game": the view's light when anything changed
    void lights_emissive(Loaded& L, View3D& v, const RoomLook& look, const std::vector<MTri>& VT, bool disp, unsigned vgen);
    int lights_game_src(Loaded& L);                     // what the game bakes: 1 auto-light, 2 the studio's bake, 3 the mod's lights.json, 0 none
    bool lights_named(Loaded& L);                       // (S187) the names of its lamps are kept: the room has lights of the player's
    void lights_game_stop();                            // the bakes joined (shutdown): a map for the game finished and written, unless quit_maps_drop_
    void lights_game_reset();                           // (S182) another disc image: the bakes let go, nothing kept of the old one's rooms
    int lights_maps_busy(std::string* rooms = nullptr, double* secs = nullptr, bool* light = nullptr);   // (S182) maps for the game still baking; light - (S199) a light map among them, not the contact shadows alone
    // 16.12.2026 (S159): the room's light map ready for the game, beside the lights it is baked from (relight.h lightmap_write): the
    // map the view shows when its lights are the saved ones; every room with lights at once (Light maps: all rooms)
    // the room's map beside the lights file the game reads; (S182) own false: a game mode's room with no lights of its own - the ones
    // under the mode and their map, only read
    fs::path lightmap_file(const DiscFile& f, fs::path* lights = nullptr, bool* own = nullptr);
    // lightmap_keep: after GameBake (S162)
    void lightmap_batch_tick();                         // each frame: the batch's next room
    // 22.12.2026 (S182): how the room's light map stands for the game - by its file's keys (the lights' and the base's), and by the
    // bake's signature when the view has the whole room; not by what the view happens to show
    enum { LMS_NONE, LMS_READY, LMS_BAKING, LMS_NOT, LMS_LIGHTS, LMS_BASE, LMS_ROOM, LMS_SHADE };   // no lights of its own, ready, baking, no map, of other lights, of another base, the room changed; (S199) the map ready, its contact shadows not
    int lightmap_state(Loaded& L);
    std::string lms_key_;                               // the files lightmap_state looked at last, what it found
    bool lms_have_ = false, lms_lights_ = false, lms_base_ = false;
    uint32_t lms_sig_ = 0;
    // (S182, the review: with a state picked or Dynamic off a map of the room as it was before an edit was "ready"): whether the map
    // is of the room itself is seen only with all of it in the view - what was seen last, for the room's step (its history) and files
    struct LmSeen {
        uint64_t serial = 0;
        double t = -1;
        std::string key;
        bool ok = false;
        uint64_t geo = 0;                               // (S199) its polygons' own key for the contact shadows (shade_geo); 0 - none of them has any
    };
    std::map<const DiscFile*, LmSeen> lms_seen_;
    bool lms_checked_ = false;                          // lightmap_state's answer of the room shown is of such a look
    std::string lms_rekey_;                             // the files whose key was written anew last (once)
    std::set<const DiscFile*> lm_asked_;                // rooms whose missing map was asked for on their page (once a run)
    struct LmKeep {
        std::string file_key;                           // the lights file looked at: its path, time, size, the bake's signature
        std::string lights_sha1, base_sha1;             // that file's SHA-1, the base's ("none")
        bool same = false;                              // the view's lights are the file's
        std::string written;                            // the key the map there has (written or found)
        bool failed = false;                            // that key's map not written (said once)
        std::string sig;                                // the bake (GameBake::sig) the map there is of: the page says "ready"
    };
    std::map<std::string, LmKeep> lm_keep_;             // by the map's path
    bool lightmap_rename(const DiscFile& f, const fs::path& mf, const fs::path& lf, const std::string& base, uint32_t msig);   // (S182)
    bool lightmap_named(const DiscFile& f, const fs::path& mf, const LightMapKey& have, const LmKeep& K, uint32_t msig);
    void lightmap_twin(const DiscFile& f, const fs::path& mf, const std::vector<RoomLight>& lights, const RoomLook& look);   // RoomBake's copy of it
    const DiscFile* lm_last_room_ = nullptr;            // the room lightmap_keep settled last (the batch waits for it):
    int lm_last_res_ = 0;                               //   1 written, 2 there already, -1 not written (lm_last_err_), -2 not saved
    std::string lm_last_err_;
    struct LmBatch {
        bool on = false;
        std::vector<const DiscFile*> rooms;             // the rooms with lights of their own
        size_t i = 0;
        int phase = 0;                                  // 0 show the room, 1 wait for its map
        double t0 = 0;
        int written = 0, kept = 0, none = 0, failed = 0;
        int shades = 0;                                 // (S199) rooms whose contact shadows were baked
        std::vector<std::string> fails;
        Sel back;                                       // the page before it, the view's light
        bool lit_back = true;
        int mode_back = -1;
        bool mod = false;                               // (S182) a mod's lights.json was written: the build at the end
        std::string states;                             // (S182, checks) DCME_MAP_STATES: a line a room
        std::string done;                               // the last batch's line
    };
    LmBatch lmb_;
    // 17.12.2026 (S166, the player: "copy from any one room onto any other room - I just point, Ctrl+C, Ctrl+V ... and a floor
    // onto a floor at once, all the matching rooms; a room that is not there is just not copied"): ui_map.cpp lights_copy_keys,
    // lights_copy_window; ui_lights.cpp lights_copy_tick
    struct LxCopyPair {
        const DiscFile* from = nullptr;
        const DiscFile* to = nullptr;
        bool snap = false;                              // the source's lights as copied (Ctrl+C on a room), else as it has them then
        std::vector<RoomLight> v, disc;                 // its lights; its table's lamps (a record kept where the target's is the same lamp)
        RoomLook look;
    };
    struct LxCopyRun {
        bool on = false;
        std::vector<LxCopyPair> pairs;
        size_t i = 0;
        int phase = 0;                                  // 0 the target shown, 1 its lights set and baked, 2 its map awaited
        double t0 = 0;
        int copied = 0, failed = 0;
        std::vector<std::string> fails;
        bool lit_back = true;
        int mode_back = -1;
        std::string done;                               // the last paste's line (the map's bar)
        std::string req;                                // --lights-copy "ST10E>ST114;ST303>ST703" (the checks)
        bool mod = false;                               // (S182) a mod's lights.json was written: the build at the end
    };
    struct LxClip {                                     // Ctrl+C on the map
        int kind = 0;                                   // 0 nothing, 1 a room's lights (as they were then), 2 a floor's rooms
        std::string name;                               // the room ("ST303") or the floor ("Floor 3")
        int block = -1;                                 // the floor's block (map_blocks_)
        LxCopyPair snap;                                // the room's lights
        std::string what;                               // whose they are
    };
    LxCopyRun lxc_;
    LxClip lxc_clip_;
    std::string lxc_line_;                              // the map's line after a refusal
    bool lxc_open_ = false;                             // the floor's window asked
    int lxc_from_blk_ = -1, lxc_to_blk_ = -1;           // its floors (map_blocks_)
    std::map<std::string, bool> lxc_pick_;              // "ST303>ST703" ticked or not by hand (else its default)
    std::map<std::string, int> lxc_n_;                  // a room's own lights as saved, counted once a window (-1 none)
    std::string lxc_ctx_;                               // the right click: its room ("" - a floor's name, plate or button)
    int lxc_ctx_blk_ = -1;                              // its floor
    int lxc_bar_hov_ = -1;                              // the floor's button under the mouse (the map's bar)
    std::string lxc_paste_;                             // Ctrl+V on a room: the room the question is about
    bool lxc_paste_open_ = false;
    bool lxc_same_ = false;                             // (S197) the room asked about is the one copied (the map's measure, or its walls)
    std::map<std::pair<std::string, std::string>, float> map_same_;   // the same rooms, both ways: how sure (map_layout)
    std::string map_same_log_;                          // the plans measured (--map-probe)
    bool lights_own_saved(const DiscFile& f, std::vector<RoomLight>* v, RoomLook* look, std::string* where);   // its mod's or Bake lights'
    bool lights_room_now(const DiscFile& f, LxCopyPair& p, std::string* what);   // as its Light sources page has them now
    bool map_same_room(const std::string& a, const std::string& b) const;   // the same plan, or bounds and camera zones
    float map_same_rank(const std::string& a, const std::string& b) const;   // how sure (0: not the same)
    void lights_copy_keys(int room, int blk);           // Ctrl+C / Ctrl+V on the map: the room, else the floor under the mouse
    void lights_clip_room(const std::string& stem);
    void lights_clip_floor(int blk);
    void lights_paste_at(const std::string& stem, int blk);
    void lights_copy_window();                          // the right click's menu, the room's question, the floor's window
    void lights_copy_start(const std::vector<LxCopyPair>& pairs);
    void lights_copy_tick();                            // each frame: the next room
    // 16.12.2026 (S161, the player: "do not recompute the light map each time I switch a light source on or off ... let it all be
    // recomputed on Bake lights, for the particular room"): the view's map baked when asked (Bake lights, Bake this room, the batch)
    // or read from its file (the room shown with no map of its mesh: the one beside its saved lights, when of these very lights)
    void lights_bake_go(Loaded& L);                     // this room's map now: read or baked (the view's light on)
    RelightJob lights_job(const std::vector<RoomLight>& lights, const RoomLook& look, int room, int src);   // as GameBake's
    LmKeep* lightmap_k(Loaded& L, const std::vector<RoomLight>& lights, const RoomLook& look, const std::string& bsig, fs::path& mf);
    LmKeep* lightmap_k(const DiscFile& f, const std::vector<RoomLight>& lights, const RoomLook& look, const std::string& bsig, fs::path& mf);   // (S177)
    bool lightmap_load(Loaded& L, const std::vector<RoomLight>& lights, const RoomLook& look, const RelightJob& J, const std::string& sig,
                       const std::array<std::string, 2>& was);
    bool gb_go_ = false;                                // asked to bake the map of gb_go_room_
    // 22.12.2026 (S182): the map for the game is of the whole room: a state picked over the view or Dynamic off - all of it for the
    // bake's start (gb_whole_: state_corner), then the view as it was
    bool gb_whole_ = false, gb_back_on_ = false, gb_back_dyn_ = true;
    std::map<const DiscFile*, int> gb_back_states_;     // the state each such room had (a batch: all of them, back at its end)
    const DiscFile* gb_go_room_ = nullptr;
    std::string gb_tried_;                              // the bake whose map file was looked at for this mesh (not again)
    bool gb_loaded_ = false;                            // the view's map was read from its file (not baked here)
    struct GameBake {                                   // a bake of the room's light map on its thread
        std::thread th;
        std::atomic<int> cancel{0}, done{0};
        RelightJob job;
        RelightMap map;
        bool ok = false;
        std::string sig;                                // what it bakes
        std::array<std::string, 2> sig_was;             // (S182) the same as the studio up to S181 signed it (a map file so signed is of it)
        std::string base_sha1;                          // (S182) the base of all rooms it took, as its file had it; base_ok - as saved
        bool base_ok = true;
        double t0 = 0;                                  // (S182) when it started
        uint64_t mesh = 0;                              // (S161) the view's mesh it bakes (its map is that mesh's)
        bool taken = false;                             // (S161) its map went into the view's light (once)
        std::vector<RoomLight> lights;                  // (S161) the lights and the look it bakes (lightmap_keep: of the saved ones?)
        RoomLook look;
        int src = 0;
        bool quick = false;                             // (S162) the view's live light (48 mm, 16 rays): shown, never written
        // 21.12.2026 (S177): a map for the game asked on the Light sources page - its room and each polygon's record as the game sees
        // it, known when it starts (lightmap_ids): left before it ends (another room or page), it finishes behind the view and is
        // written beside the room's saved lights (lightmap_left)
        const DiscFile* file = nullptr;
        std::vector<LightMapPoly> ids;
        bool ids_ok = false;
        bool left_tried = false;                        // lightmap_left looked at it (once)
    };
    std::unique_ptr<GameBake> gb_;                      // the newest bake (running or done)
    // 16.12.2026 (S162): a map for the game (Bake lights, Bake this room) still baking when the view moved on to its live light (a lamp
    // changed): it finishes and is written beside its lights when they are the saved ones - not shown
    std::unique_ptr<GameBake> gw_;
    void gb_retire(bool keep);                          // gb_ makes room for another bake: a map for the game into gw_ (keep), else cancelled
    // the bake b's map written beside its lights when they are the saved ones: its numbers m, its light E, T (the view's when it shows
    // it, else the bake's own)
    void lightmap_keep(Loaded& L, const GameBake& b, const RelightMap& m, const std::vector<uint16_t>& E, const std::vector<float>& T,
                       const std::vector<MTri>& VT);
    std::vector<std::unique_ptr<GameBake>> gb_old_;     // cancelled ones finishing (joined when done)
    // 26.12.2026 (S199, shade.h): the room's contact shadows, baked whenever its map for the game is asked (Save, Bake lights, Bake all
    // lights, a paste) of the same polygons - a thread of their own, half a second or so; beside the light map when done. They do not
    // depend on the lamps: of the polygons there already - nothing is baked
    struct ShadeBake {
        std::thread th;
        std::atomic<int> cancel{0}, done{0};
        const DiscFile* file = nullptr;
        RelightJob job;                                 // the room, its v12, meta, sn
        std::vector<LightMapPoly> ids;
        uint64_t geo = 0;
        Bytes out;
        ShadeInfo info;
        bool ok = false;
        double t0 = 0;
    };
    std::vector<std::unique_ptr<ShadeBake>> shades_;    // baking, or done and not written yet
    void shade_go(Loaded& L, const std::vector<MTri>& VT);   // the room shown: its shadows baked unless the file there is of these polygons
    void shade_tick();                                  // each frame: the ones that ended - written
    bool shade_busy(const DiscFile* f) const;
    uint64_t shade_want();                              // shade_geo of the view's polygons (once a mesh); 0 - it has no shadows: no file wanted
    uint64_t shade_there(const fs::path& p);            // shade_key of the file there (once a file)
    bool shade_ready(const DiscFile& f, const fs::path& mf);   // under lightmap_state: the file beside the map mf is of the room's polygons
    void shade_twin(const DiscFile& f, const fs::path& mf);    // RoomBake's copy, as lightmap_twin's
    fs::path lights_twin(const DiscFile& f, const fs::path& mf, const std::vector<RoomLight>& lights, const RoomLook& look, Bytes* b = nullptr);   // RoomBake's map of these very lights ("" - none)
    uint64_t shade_mesh_ = 0, shade_geo_ = 0, shade_have_ = 0;
    std::string shade_stamp_;
    std::set<uint64_t> shade_none_;                     // rooms whose bake gave nothing to write (their keys)
    // 21.12.2026 (S177, the game session for the player: ten rooms with his lights and no light map): a map for the game is not lost
    // when the view leaves it before its bake ends, and Save asks for the map of the lights it wrote
    std::vector<std::unique_ptr<GameBake>> gb_left_;    // maps for the game left behind: finishing, then written (lightmap_left_tick)
    std::set<const DiscFile*> lm_want_;                 // rooms whose lights Save wrote: their map asked when their Light sources page shows
    double gb_seen_t_ = -1;                             // when lights_game came to its maps last (the tick writes the newest bake while it does not)
    void gb_leave(std::unique_ptr<GameBake>& p);        // a bake making room: a map for the game into gb_left_, else cancelled
    void lightmap_ids(Loaded& L, const RelightJob& J, const std::vector<MTri>& VT, std::vector<LightMapPoly>& id);   // each polygon's record
    void lightmap_left(GameBake& b);                    // b's map from its own arrays and records, beside its room's saved lights
    void lightmap_left_tick();                          // each frame: the left maps that ended - written
    std::vector<MTri> view_tris_;                       // room_mesh's triangles (the view's list) and the view's set_mesh then
    unsigned view_gen_ = ~0u;
    unsigned gb_view_gen_ = ~0u;                        // the view's mesh lights_game last looked at
    // 21.12.2026 (S178, the player: "a separate option showing which polygons will not go into the bake, which objects are dynamic
    // and which are not, and a way to pick polygons and make them dynamic"): Show the bake on the Light sources page (the view's
    // outlines and the counts) and his dynamic polygons (RoomLook::dyn, lights.json "dynamic")
    uint64_t gb_dyn_sig_ = 0;                           // his dynamic polygons lights_game last marked the view's mesh by
    bool bake_show_ = false;                            // Show the bake: on
    int bake_cnt_[7] = {};                              // its counts (polygons): baked, yours, later, moving with this map, the sky (S190), moving, coming and going (S182), out
    void bake_out_flags(Loaded& L, const std::vector<MTri>& VT, std::vector<uint8_t>& why);   // each view triangle: why out of the bake
    std::map<int, uint32_t> late_body_groups(Loaded& L);   // (S181) the room's body no command of its first state creates (gi -> group)
    void bake_outlines(Loaded& L);                      // Show the bake: the view's outlines (its counts in bake_cnt_)
    void bake_row(Loaded& L);                           // the counts of Show the bake, the player's own polygons out of the bake
    void bake_poly_buttons(Loaded& L);                  // (S184) the picked polygons: Do not bake, Bake
    int lx_dyn_set(Loaded& L, bool on, int* not_room);  // the polygons picked in the view: dynamic (on) or baked again; how many changed
    uint64_t gb_mesh_ = 0;                              // what the room's triangles (S182: no enemies, no items' boxes), their marks, the video memory hash to
    uint64_t gb_list_ = 0;                              // (S182) the view's whole list: its polygons numbered again when it changes; as S181 took the mesh
    std::vector<int> gb_poly_;                          // relight_model of that mesh: each triangle's polygon, its RL_* flags
    std::vector<uint8_t> gb_flag_;
    std::vector<uint8_t> gb_live_;                      // (S194) by the polygon's number - 1: out of the bake but there (his Do not bake): a lamp may hang on it
    RelightJob gb_model_;                               // its polygons (the lights go in per bake)
    std::vector<uint32_t> gb_rec_;                      // (S195) their records of the room (0x100000 + the offset; 0 - none)
    struct LitOf { const DiscFile* f = nullptr; std::vector<RoomLight> lights; RoomLook look; };
    LitOf gb_of_;                                       // (S195) what the map in gb_light_ was baked of
    std::vector<GlowFixture> gb_fix_;                   // relight_fixtures of that mesh
    std::string gb_want_;                               // the bake the page wants now (its signature), since when
    std::array<std::string, 2> gb_want_was_;            // (S182) as S181 signed it
    const DiscFile* gb_want_f_ = nullptr;               // (S182) its room; whole - the view has all of it
    bool gb_want_whole_ = false;
    std::string gb_tint_key_, gb_tint_;                 // (S182) the room's tone file: looked at, its SHA-1
    double gb_want_t_ = 0;
    std::string gb_shown_;                              // what the view shows: the map's signature ("" - the painted light)
    std::string gb_mapsig_;                             // the map gb_light_ holds: its bake's signature, the mesh it is of
    uint64_t gb_mapmesh_ = 0;
    bool gb_mapquick_ = false;                          // (S162) it is the live light (not the map for the game)
    RelightMap gb_map_;                                 // its numbers (its arrays went into gb_light_)
    std::string gb_skysig_;                             // the moon and the fixtures the view has
    View3D::GameLight gb_light_;                        // what the view has
    std::vector<uint8_t> gb_emoff_;                     // (S137) each triangle of the view: the areas of its texture it does not glow with
    uint64_t gb_emsig_ = 0;                             // (S137) what they were made of
    // 17.12.2026 (S167): each polygon of the view's bake - its emissive areas (glow_class: 1 taken out, 2 one glows on it), what that
    // was made of, how many are taken out and the bake's signature of them ("" - none)
    std::vector<uint8_t> gb_nt_;
    uint64_t gb_ntsig_ = 0;
    int gb_ntn_ = 0;
    std::string gb_ntkey_;
    uint64_t gb_twomesh_ = 0;                           // (S201) the mesh gb_two_ is of: its two-sided surfaces' tones joined (relight_two_tone)
    bool gb_two_ = false;
    std::string gb_status_;                             // the line under Lit
    // 10.11.2026 (S37c, the player: "the rooms I fixed and baked - a mark of them", the lights too; the main session: "by this
    // key the studio can show which rooms the player has gone through"): what the player baked into RoomBake by the studio
    // (made_by "DinoCrisisME Studio") - the room (display), its lights, its collision; the game's auto-bake and auto-types are
    // not the player's. The tree's tags after a room's name, the Room map's plates (ui_yours.cpp). Check: --yours-probe
    struct YourBake {
        int kind[3] = {0, 0, 0};          // display, lights, collision: 0 none, 1 the player's, 2 the game's own, 3 another, 4 not readable
        std::string made[3];              // its "made"
        std::string where[3];             // 09.12.2026 (S116): its file - mods\<package>\bake\... or RoomBake\...
        bool any() const { return kind[0] == 1 || kind[1] == 1 || kind[2] == 1; }
    };
    struct YourFile { fs::file_time_type t{}; uintmax_t size = 0; int kind = 0; std::string made; };
    std::map<std::string, YourBake> yours_;             // "ST10D" -> what the player baked of it
    std::map<std::string, YourFile> yours_files_;       // a file's path -> as it was read (read again when its time or size change)
    std::string yours_dir_;                             // the RoomBake read
    double yours_t_ = -1;                               // when (ImGui time): read again a second later
    bool yours_dirty_ = false;                          // the studio wrote a bake: read again now
    int yours_n_[3] = {0, 0, 0};                        // rooms with the player's room, lights, collision
    int yours_rooms_ = 0;                               // rooms with any of them
    int yours_tags_drawn_ = 0;                          // the tree's rooms with a tag this frame (the probe)
    std::set<std::string> yours_map_drawn_;             // the Room map's rooms with a mark this frame (the probe)
    void yours_scan();                                  // RoomBake read again if a second passed or the studio wrote
    const YourBake* yours_of(const std::string& stem);  // "ST10D" (nullptr: nothing in RoomBake or the mod's bake)
    std::string yours_words(const std::string& stem);   // "baked lights collision yours" - what the tree's filter finds
    std::string yours_tip(const std::string& stem);     // the lines of a tooltip ("" - nothing of the player's)
    bool yours_tags(const std::string& stem);           // the tree's tags after the name (true: one clicked)
    std::string yours_probe_, yours_log_;               // --yours-probe <dir> (checks)
    int yours_probe_n_ = 0, yours_fail_ = 0;
    double yours_probe_t_ = 0;
    void yours_probe();
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.13): the Collision view edits the floors and the walls, the Footsteps view the zones of
    // the sound of steps (ui_coll.cpp): a click picks one, its body drags it, its corners and edges resize it (the knobs over a
    // floor's corners: their heights), the right button adds one there, Delete removes the picked one, the numbers in the panel
    void coll_load(Loaded& L);                          // RoomEdit::coll, steps: collision.json, footsteps.json, else the game's
    bool coll_save(Loaded& L, const fs::path& dir, bool steps);   // collision.json / footsteps.json (Save to mods)
    void coll_lines(Loaded& L, std::vector<float>& lines);   // the floors and walls (or the zones), the picked one white
    bool coll_viewport(const FileContent& c, bool hovered, float img_x, float img_y, float w, float h);   // true - took the mouse
    void coll_panel(Loaded& L);
    // 16.11.2026 (S72, the player on the audit's item 15: "probably remove it"): Bake collision is gone - its row of the panel,
    // its state and its probe (ui_coll.cpp says why)
    fs::path bake_over_;                                // a probe's RoomBake instead of the real one
    void coll_menu(Loaded& L);                          // the right button's items of the view: add a floor, a wall, a zone there
    bool coll_delete(Loaded& L);                        // the picked one goes (false: none picked, or refused - E.msg says why)
    std::string coll_del_why(Loaded& L);                // why the picked one cannot go ("" - it can)
    void coll_probes(Loaded& L);                        // --coll-probe
    // 12.11.2026 (S44, collroom.h): Walls from your room... - the walls of a room by its model in the mods folder against the
    // game's (new where it has a new thing, off where a thing is gone; the floors stay): the window shows what, Make makes it
    void croom_row(Loaded& L);                          // the button under Bake and its window
    fs::path croom_model(Loaded& L, bool now);          // the model of the room the game would take ("" - none; looked at once a second)
    bool croom_plan(Loaded& L);                         // cr_ by that model (false - cr_err_ says why)
    void croom_make(Loaded& L, bool adds);              // Make: the walls off, the new ones (adds) at the end of row 0
    std::vector<MTri> croom_tris(Loaded& L, const std::vector<MTri>* own);   // the room placed (own - the triangles of a model)
    void croom_probe();                                 // --collroom-probe
    CrPlan cr_;
    std::string cr_model_, cr_err_;
    int cr_have_ = 0, cr_parts_ = 0;                    // the parts of the room in the model; of the room
    bool cr_open_ = false, cr_press_ = false, cr_ask_ = false;   // the window is open; the probe presses Make; opens the window
    const DiscFile* cr_seen_f_ = nullptr;               // croom_model's last look: the room, when, what
    double cr_seen_t_ = -10;
    fs::path cr_seen_;
    std::string cr_probe_, cr_log_;                     // --collroom-probe <dir> (with --select <a room> --item coll, --mods <a temporary folder>)
    int cr_probe_step_ = 0, cr_probe_wait_ = 0, cr_probe_fail_ = 0;
    // 02.11.2026 (4.2 batch1 F10): Copy, Cut, Paste, Duplicate of a floor, a wall or a footstep zone as the enemies' (act C, U,
    // V, D; P - Paste at the point of the view's menu); what the Edit menu can do there; --coll-clip-probe (checks)
    void coll_clip(Loaded& L, char act);
    void coll_can(Loaded& L, EditCan& c);
    void coll_clip_feed();
    void coll_clip_probe(Loaded& L, float x0, float y0, float vw, float vh);
    std::string coll_paste_raw_;                        // the copy the pastes beside count from
    const DiscFile* coll_paste_f_ = nullptr;
    int coll_paste_n_ = 0;
    int coll_clip_probe_ = 0, coll_clip_at_ = 0;        // --coll-clip-probe: its step, the frame it began
    float coll_clip_xy_[2] = {0, 0};
    int coll_pick_[3] = {-1, -1, -1};                   // the picked record: 0 floor / 1 wall / 2 footstep zone, row, index
    const DiscFile* coll_pick_f_ = nullptr;             // the room the pick is of
    int coll_drag_ = 0;                                 // the drag: 1 body, 2 corner, 3 edge, 4 height knob (0: none)
    int coll_drag_n_ = 0;                               // its corner or edge (0..3)
    Bytes coll_drag_from_;                              // the record's bytes at the press (the drag goes from them)
    Bytes coll_drag_back_;                              // 02.11.2026 (S1.3): the bytes at the drag's start (F7 moves coll_drag_from_)
    Bytes coll_lines_key_;                              // what the view's lines were made of
    bool coll_probe_ = false;                           // --coll-probe (checks): a floor moved, resized, a corner raised...
    int steps_snd_probe_ = 0;                           // 02.11.2026 (4.2 rest, F15): --steps-sound-probe - each material's step sound (<shot>.steps_sound.txt)
    int steps_foot_ = 0;                                // the foot the Footsteps panel's play button plays next (0: sound B0 + 2m, 1: B1 + 2m)
    // 08.11.2026 (S22g, player: "tools to edit the collision, my added collision, in these rooms; or its automatic making and its
    // editing"; ui_camcoll.cpp): the camera collision of a room (camcoll.h) - the faces the camera behind Regina stops at. Read
    // from the work package's collision\ (its file there), else the game's: the pack of DinoCrisisME.exe beside the mods folder,
    // else exported_rooms\collision of the dev the RoomBake is of. Save writes collision\<the name the game reads> of the work
    // package (the same as the game's - the file goes). The view: its edges (a part the room's state leaves off - dim); a click
    // picks a piece (connected faces), Alt - one face, a double click - its part, Ctrl adds or takes away; the knobs move and
    // resize the picked; Delete, Ctrl+D; the right button - a box or a wall there; the panel: the file, the parts, the picked,
    // Make automatically
    void ccam_load(Loaded& L);
    bool ccam_save(Loaded& L);                          // collision\<name> of the work package (as the game's: the file goes)
    void ccam_remove(Loaded& L);                        // Revert: the work package's file goes
    void ccam_lines(Loaded& L, std::vector<float>& lines);   // the faces' edges for the view, the picked ones white
    bool ccam_viewport(const FileContent& c, bool hovered, float img_x, float img_y, float w, float h);   // true - took the mouse
    void ccam_panel(Loaded& L);
    void ccam_menu(Loaded& L);                          // the right button's items: a box, a wall there; the picked deleted
    void ccam_add_items(Loaded& L, const float at[3]);  // the Room tab's "+" and other pages' menus: Box, Wall (via room_add_)
    bool ccam_add(Loaded& L, int what, const float at[3]);   // 0 a box, 1 a wall facing the view at the point, picked
    void ccam_delete(Loaded& L);                        // the picked faces go
    void ccam_dup(Loaded& L);                           // copies of the picked beside them, picked
    void ccam_auto(Loaded& L, int from);                // Make automatically: 0 the floor collision's walls, 1 the room's upright faces, 2 its shapes
    bool ccam_shapes(Loaded& L, CamMesh& M, std::string& msg, int& cut);   // (S82) from the room's shapes into M (false: said why)
    void ccam_probes(Loaded& L);                        // --ccam-probe <dir> (checks)
    std::vector<int> ccam_mark_faces(Loaded& L, int part);   // a part's faces (the Room tab's rows)
    int ccam_hit(Loaded& L, float mx, float my, std::vector<int>* all = nullptr);   // the face under the view's point (-1 none)
    bool ccam_part_on(const Loaded& L, int part) const;      // the room's state shows the part (its groups; none - always)
    std::vector<int> ccam_pick_;                        // the picked faces (sorted)
    const DiscFile* ccam_pick_f_ = nullptr;             // the room they are of
    int ccam_mode_ = 0;                                 // a click picks: 0 a piece (connected faces), 1 a face, 2 a part
    int ccam_drag_ = 0;                                 // the drag: 1 the middle, 2 a side (ccam_drag_n_ 0..3), 3 the top (0: none)
    int ccam_drag_n_ = 0;
    CamMesh ccam_drag_from_, ccam_drag_back_;           // the mesh at the drag's start (Shift: from now on), at its press (Esc)
    bool ccam_drag_have_ = false;
    std::vector<int> ccam_drag_verts_;                  // the picked's vertices
    float ccam_drag_mn_[3] = {0, 0, 0}, ccam_drag_mx_[3] = {0, 0, 0};   // their box at the drag's start
    uint64_t ccam_lines_key_ = 0;                       // what the view's lines were made of
    std::string ccam_probe_;                            // --ccam-probe <dir>
    int ccam_probe_n_ = 0;
    std::string ccam_pack_key_;                         // the game's pack read (its exe, size, time) and its collision files
    std::map<std::string, std::string> ccam_pack_;
    std::string ccam_pack_err_;                         // why that exe gave no pack ("" - read)
    std::string ccam_dev_key_;                          // the dev's exported_rooms (calc_setup of the RoomBake), found once
    fs::path ccam_dev_;
    std::string ccam_probe_exe_;                        // --ccam-pack <exe> (checks): that game's pack read, only read
    // where the game's own camera collision is: the pack of the game beside the mods folder, else its exported_rooms on the disk,
    // else the dev's (RoomBake's); label - for the panel; manifest - the room library's manifest.txt (the rooms' numbers)
    struct CcBase { std::string label; std::string manifest; fs::path dir; const std::map<std::string, std::string>* pack = nullptr; };
    CcBase ccam_base();
    fs::path ccam_dev_lib_;                             // the dev's room library (its manifest.txt)
    // a room's file as the game looks for it: the names it tries, the mods' folders it reads (the strongest first: the packages
    // on, the last in the order first, then mods' own), the one the studio works in (-1: off, not read), the name the game takes
    struct CcFind {
        CcBase base;
        std::vector<std::string> names;
        bool in_lib = false;                            // the room library names the room (else the game reads nothing for it)
        std::vector<std::pair<fs::path, std::string>> layers;
        int work = -1;
        fs::path work_dir;
        int name_i = -1;                                // the first name any of them has (-1: none has one)
        std::string name;                               // that one (none: the last name)
    };
    void ccam_find(CcFind& f, const std::string& room);
    void ccam_feed();                                   // --ccam-probe: ImGui's mouse of its gestures (input_probe)
    void ccam_wall_boxes(Loaded& L, std::vector<std::array<float, 6>>& out);   // the floor collision's walls on: mn, mx (ui_coll.cpp)
    // 01.11.2026: the states of the room (RoomEdit::states) for its script as it is now - their number; the drop-down of the one
    // the view shows (the corner of a room view, rooms with more than one); --state N (checks): the view shows state N (1...)
    int states_fresh(Loaded& L);
    void state_corner(Loaded& L, float x, float y, float w);
    int state_req_ = 0;
    // 13.11.2026 (S50): the corner's bar - the state, the scene and its steps (Play), Dynamic; its width (0 - nothing to show)
    // 03.12.2026 (S99, Edit Mesh's split: the studio's view beside the camera's, down to 160 px, had the bar past its right edge,
    // its Show list over the panel): room - the width it has (its lists narrower first, then the next item on a row below);
    // bar_ - where state_bar_w put its items from its corner (the state list, Dynamic, Show, Fix; w 0: not on it) and its height,
    // state_corner draws them there. 14.12.2026 (S130): and Light (light_list) - on the bar of every room's view, before Fix
    float state_bar_w(Loaded& L, float room = 1e9f);
    struct StateBarAt { float x[5] = {}, y[5] = {}, w[5] = {}, h = 0; };   // the state list, Dynamic, Show, Light (S138: My light and the list), Fix
    StateBarAt bar_;
    // (S50, the player: "see, know and switch on and off all the dynamic geometry, what will move in the scene; edit only the
    // static, what never changes in the game") - off: the pieces the game changes are not drawn in the room views.
    // 16.11.2026 (S72, the player on the audit's item 18: "Dynamic in Display is to be on by default"): on at every start, as it was
    bool view_dyn_ = true;
    uint32_t disp_pick_req_ = 0;   // (S51) --disp-pick: the group Display picks whole once it has the room's groups
    int disp_pick_at_ = 0;         // 05.12.2026 (S104): the frame of a placed piece's Pick its polygons (Pieces)
    void piece_pick_polys(Loaded& L, const std::string& from);   // Edit Mesh with the polygons of its copy picked
    std::string piece_kind(Loaded& L, const json& p);   // static, camera (static too), moves, story, swap, gone, event, entry, item
    std::string piece_told(Loaded& L, const json& p);   // (S200) the same by the story file and the slot alone (piece_kind adds what the script moves)
    std::string group_dyn_word(Loaded& L, uint32_t gp);   // (S51) the word of a group the game changes, "" - static
    void pieces_view_off(Loaded& L, json& all);         // "off" on what the view leaves out: the state / the scene's step, Dynamic off
    std::set<uint32_t> groups_here(Loaded& L);          // (S52) the groups of the pieces the state / the scene's step has (not Dynamic)
    void pieces_every_entry(Loaded& L);                 // the player's new pieces out of the start's branches (RoomEdit::new_in_branch)
    static bool kind_dynamic(const std::string& k) { return !k.empty() && k != "static" && k != "camera"; }
    // 22.12.2026 (S182): a kind the game changes while Regina is in the room: moves, story, swap, gone, event (its light is not baked);
    // entry - which one stands there is decided before she comes in and stays (ST106's and ST406's own walls and floor): baked
    static bool kind_in_play(const std::string& k) { return kind_dynamic(k) && k != "entry" && k != "item"; }
    static std::string kind_words(const std::string& k);   // "moves: an animation plays on it" (ui_rooms.cpp)
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): flying in a room view - the right button held (fly_hold_) with W A S D, Q / E; a
    // flight in this hold (fly_used_) opens no menu when the button is let go. The view of the ME camera over Regina's
    // shoulder standing at a point (game mm, her feet) and facing th (radians, (sin, cos) on x, z); its field of view while
    // the view stays (view_regina_). view_heading - the way the view looks now, on the floor
    bool fly_hold_ = false, fly_used_ = false, view_regina_ = false;
    // 01.11.2026 (review UX3): what a hold of the right button does, decided once in it: 0 not yet, 1 pan (the mouse moved 4 px
    // first), 2 fly (W A S D, Q / E or the wheel first)
    int rmb_gesture_ = 0;
    float regina_at_[4] = {0, 0, 0, 0};                     // View as Regina: her feet x, y, z and the way she faces (her mark)
    // 01.11.2026 (review): the Q / E of a flight turn nothing in the editors until both are up (qe_block_); the wheel while the
    // button is held - the speed of flying (shown at the mouse for a second from fly_speed_t_); a turn by Q / E or the wheel
    // shows its angle at the mouse (turn_tip_ from turn_tip_t_)
    bool qe_block_ = false;
    float fly_speed_ = 1.0f;
    double fly_speed_t_ = -10, turn_tip_t_ = -10;
    std::string turn_tip_;
    void look_as_regina(float x, float y, float z, float th);
    float view_heading() const;
    void placement_refresh(Loaded& L, int what);     // marks in the view: 0 enemies, 1 items, 2 pieces (the picked one white)
    void placement_lines(Loaded& L, int what);       // 01.11.2026: the marks alone (the one under the mouse yellow), no mesh
    void pieces_panel(Loaded& L);                       // placed pieces of the room: list, place, turn, save
    // 06.11.2026 (ROOM_DISPLAY_PLAN.md R1-R4, R7; ui_rooms.cpp): Display - which pieces and polygons the room shows in
    // Original (the console's set of a shot) and Modern, the rules of the game turned on or off, the player's marks, the bake
    struct DispRoom {
        const DiscFile* f = nullptr;
        std::string st;                                  // "10D"
        std::vector<BakeGroup> groups;
        RoomExport ex;                                   // the game's export (ex.ok - read)
        fs::file_time_type ex_t{};
        std::string file_p;                              // 10.12.2026 (S118): room_bake_key of the bake read - another is read again
        bool file_mod = false;                           // (S118) a public studio: the package's edits of the room are over the base
        std::string file_base;                           // (S118) a public studio: the base read ("the game's", RoomBake\..., "" - none)
        json file;                                       // the bake as saved (null - none)
        bool places_due = false;                         // (S81) read: its names to be checked against the script built
        std::string err;
        std::map<uint32_t, std::string> kind, src, console;       // gp -> static, dynamic, version, item...; who draws it
        std::map<uint32_t, int> body;                    // 29.11.2026 (S91): disp_body_out of the last disp_refresh (the list tells it)
        // 29.11.2026 (S91): disp_body_out's names of the groups - the script's pieces and its item models (room_item_models reads
        // the whole script; a slider of Display redraws the main view each frame), made again only when the file, the script, the
        // pieces or the items change (body_f, body_script, body_pieces, body_items - of what they were made)
        json body_names, body_pieces, body_items;
        std::string body_script;
        const DiscFile* body_f = nullptr;
        bool body_made = false;
    };
    DispRoom disp_;
    // 13.11.2026 (S49, the player and the main session: "what is dynamic, what hides there and what does not"): what a room's
    // script does to its slots and groups (roombake.h RoomDyn), of its script and cameras as edited (script, cams, blk - what it
    // was made of; edited - the edited text read; note - why the disc's script was read instead); made again when they change.
    // Display (its Story line and column), the Pieces page and the Room tab's rows of placed pieces read it
    struct StoryNow {
        RoomDyn dyn;
        bool made = false, edited = false;
        std::string script, note;
        Bytes cams;
        const uint8_t* blk = nullptr;
        size_t blk_n = 0;
        // 13.11.2026 (S50): the game's kind of each group (the main session's RoomBake\story\STxxx.json, dc-room-story-1; of the
        // disc's script - the player's new pieces go by the studio's own reading); kind_file - the file read ("" - none)
        std::map<uint32_t, std::string> kind;
        std::string kind_file;
        // 13.11.2026 (S50): a piece of a camera group an event takes away or swaps (the story file's slot ops), by its CREATE
        // line: gone / swap / event; gp_ev - its group (the word) and the slots
        std::map<int64_t, std::string> at_kind;
        std::map<uint32_t, std::string> gp_ev;
        std::map<uint32_t, std::set<int>> gp_ev_slots;
        // 13.11.2026 (S53, the player in ST204: "the safe is only a texture of its door on the wall until the code - then the
        // cutscene puts the 3D door and safe in; why is it not marked dynamic?"): the slots an event shows (SHOW 3 k = 1 of an
        // event routine, the story file's slot ops); a piece there that no state of the room leaves shown is "event"
        std::set<int> ev_show_slots;
        // 26.12.2026 (S203): the pieces of the room's start that come and go with the story (roombake.h room_start_goes), slot -> groups
        std::map<int, std::set<uint32_t>> goes;
        bool goes_at(int slot, uint32_t gp) const {
            const auto it = goes.find(slot);
            return it != goes.end() && it->second.count(gp & 0x1FFFFFu) > 0;
        }
    };
    // (S53) the word "event" of a piece of the disc's script by ev_show_slots and the states as last walked (none - "")
    static std::string piece_ev_show(const Loaded& L, const StoryNow& s, const json& p);
    // (S53) with no step or state picked (RoomEdit::shown_any): a piece of the disc's script the game changes that no state of
    // the room leaves shown - only a scene's step shows it (ST204: the cutscene's 3D safe over the wall's texture of its door)
    bool only_in_scene(Loaded& L, const json& p);
    // 03.12.2026 (S102): the piece of slot k at the state st as the game's room model holds it - Page through's Always draws it
    // whatever hides it at the tick: a plain piece of the room standing in its slot (no stage routine moves it, it hangs on
    // nothing), its group not one the game changes (Mesh groups' Story: none, swap, gone, entry or flags), and the model has it,
    // as the run followed it tick by tick (room_vm.h VmSection::taken, ::built): taken from the table (the game showed it two
    // ticks in a row, or the room built anew found its slot shown by a camera's shot), or at the room's zero with its group in
    // the room build at the tick's flags. A run without the model (VmState::model false): held
    bool scr_holds(Loaded& L, const VmState& st, int k);
    bool scr_hall(Loaded& L, const VmState& st);   // 26.12.2026 (S202): the scene has put another hall in the room's place (rides.h ride_hall_taken)
    std::map<const DiscFile*, StoryNow> story_;
    const StoryNow& story_of(Loaded& L);
    static uint32_t story_tag_color(const std::string& lab);   // the Story column's colours; 0 - the list's own
    json disp_cat_;                                      // the rules catalog (RoomBake/rules_catalog.json)
    fs::file_time_type disp_cat_t_{};
    int disp_mode_ = 0;                                  // 0 Original, 1 Modern
    int disp_shot_ = -1;                                 // the camera record Original shows
    bool disp_as_baked_ = false;                         // (S103) the last view: Original's shot drawn as the game draws a baked room
    bool orig_baked_play() const;                        // (S103) a room camera in play under the bake: no console cut
    float game_near_mm(Loaded& L, int cam);              // (S103, the review) the near plane through camera cam: H/2 of its shot
    std::set<PolyKey> disp_sel_;                         // picked polygons
    std::set<PolyKey> disp_sel_was_;                     // (S185) before the last click: a double click with Ctrl adds its object to them
    uint32_t disp_gsel_ = 0;                             // the group picked in the list (0 - none)
    bool disp_only_ = false, disp_hl_ = true, disp_ghost_ = false;
    bool disp_dbl_ = false;                              // a double click: its release picks nothing
    const View3D* disp_dbl_view_ = nullptr;              // (S98) the view it was in: only its release ends it (two views on Edit Mesh)
    PolyKey disp_face_;                                  // the face of the last double click: its piece's Pull / Push goes along it
    std::set<uint32_t> disp_off_;                        // groups the view does not draw (the eye of the list)
    // 11.11.2026 (S38a, the player: "if I hide a whole group, the picked polygons stay visible... or take them out separately"):
    // picked polygons taken out of their groups (Take out, Marks of the room) - a piece of their own, the first rows of Mesh groups:
    // its own eye draws them, also with their groups hidden; the studio's view only (not baked), another room - none
    struct DispOut {
        std::string name;
        std::set<PolyKey> polys;
        bool on = true;
    };
    std::vector<DispOut> disp_out_;
    int disp_out_n_ = 0;                                 // the pieces taken out in this room so far (their names: Out 1, Out 2...)
    bool disp_eye_off(const PolyKey& k) const;          // the eye of the list: its piece's (taken out), else its group's
    void disp_take_out();                               // Take out: the picked - a piece of their own
    // 11.11.2026 (S38b, the player: "pick by polygons the whole object, a chair say, and delete it, or duplicate it, and move
    // it where I want"): the whole object of the seeds - their parts (polygons sharing a corner, of any group) and the parts
    // near those (boxes within 3 mm, polygons within 50 mm), none over 1.2 m (the floor, a wall, a desk), the whole within
    // 2.5 m; a part over 1.2 m picked - itself alone; of what the view draws (and the seeds). Alt+click, Object. parts: how many
    std::set<PolyKey> disp_object_of(const std::set<PolyKey>& seeds, int* parts = nullptr);
    std::set<PolyKey> disp_group_of(const PolyKey& k) const;   // (S185)
    void disp_delete(RoomEdit& E, json& M);             // (S38b) Del, Edit > Delete: the picked hidden (Hide - in the game too)
    // 11.11.2026 (S38d, the player: "...or duplicate it, and move it where I want, and how I want"): the picked polygons as a piece
    // of their own (script_edit.h PieceFrom) - beside them (Duplicate, Ctrl+D) or at their place, they hidden (Make piece: it turns),
    // picked on Pieces (jump false - not)
    bool disp_dup(Loaded& L, json& M, bool in_place, bool jump = true);
    int disp_dup_idx_ = -1;                             // the last one's entry (the probe)
    // 11.11.2026 (S38c, the player: "...and move it where I want, and how I want"): the arrows at the picked polygons' middle
    // in Display's view (manip_): a drag moves them all along the world - their Move marks, as the Move field (in the game too, by
    // the bake); the square along the floor, Shift - up / down; Esc or the right button in the drag - back. disp_viewport takes
    // the mouse (disp_mo_), disp_panel writes the marks (its M) the same frame
    ManipOut disp_mo_;
    int disp_mo_frame_ = -1;
    json disp_mo_m0_;                                    // the marks at the press
    bool disp_mo_on_ = false;
    bool disp_pivot(float* at);                          // the picked polygons' middle in the view (game mm, Y down); false: none
    void obj_feed();                                     // --obj-probe: ImGui's mouse of its drag (input_probe)
    char disp_find_[32] = {};
    int disp_value_ = 2;                                 // Pull / Push: the shift of the mark (as +-2 / +-8 of Z-fight F8)
    std::vector<int> disp_cutv_;                         // Original: what the cut in front of the camera leaves out
    std::string disp_key_, disp_okey_;                   // what the view and its outlines were made with
    std::vector<PolyKey> disp_keys_;                     // the polygon of each triangle the view draws (the pick's order)
    std::string disp_msg_;
    std::vector<MTri> disp_all_;                         // the room as composed (room_body_tris)
    std::vector<uint8_t> disp_all_dyn_;                  // (S50) 1 - of a piece the game changes (outlined violet)
    std::vector<PolyKey> disp_all_keys_;                 // their polygons (gp 0 - not of the room mesh)
    std::vector<int> disp_vis_, disp_hidden_;            // what the view draws (its order), what a mark or a rule hides
    // 06.11.2026 (player: "why does Two-sided not work, push pull do nothing... I must see my change"; "build one whole room of
    // the pieces"): the view's mesh - what it draws (disp_vis_'s order), then what it only finds (Show hidden: hidden and cut;
    // Other pieces: what the room's set does not draw, disp_unset_), Pull / Push and a twin that loses moved for real (the
    // corners themselves, as the bake moves them in the game), each one's back and ghost (View3D::TriFx); disp_keys_ - its polygons
    std::vector<MTri> disp_mesh_;
    std::vector<View3D::TriFx> disp_mesh_fx_;
    std::vector<MTri> disp_mesh_sm_;                     // 09.12.2026 (S113): disp_mesh_ as the views draw it - the bake's smoothed
                                                         // colours (smooth_fx; empty: none smoothed, disp_mesh_ itself)
    std::vector<uint8_t> disp_mesh_cat_;                 // each one's: 0 drawn, 1 hidden, 2 cut, 3 of Other pieces
    unsigned disp_view_gen_ = ~0u;                       // 14.12.2026 (S130): the view's mesh number disp_refresh set (lights_game)
    std::vector<int> disp_unset_;
    std::vector<int> disp_keep_out_;                     // (S102) out of the room's set, drawn by his Keep (the probe counts them apart)
    bool disp_other_ = false;
    // 07.11.2026 (player: "show all the pieces of the room at once; clicking a polygon that z-fights with another I pick both,
    // under the menu I choose the one drawn; show all again with a button, change my mind and draw the other one"): Show all -
    // every polygon of every piece drawn (what the room hides too, outlined as Show hidden / Other pieces); a click - the
    // polygon and the ones at its place (disp_twins_, it first); Marks' At this place - which one is drawn (disp_twin_choose)
    bool disp_show_all_ = false;
    // 16.11.2026 (S68, the audit's B11: eight switches of what Display shows; its panel's four ticks - one list over the view,
    // next to Dynamic): Highlight, Show all, Show hidden, Not in the set
    void disp_show_list(float w);
    std::vector<int> disp_mesh_src_;                     // each triangle of the view's mesh: its index in disp_all_
    std::vector<PolyKey> disp_twins_;                    // the clicked polygon and those at its place
    PolyKey disp_twin_hov_;                              // the row of At this place under the mouse (outlined)
    std::map<PolyKey, int> disp_res_;                    // why a polygon is not drawn (0 - drawn; ui_rooms.cpp R_*)
    std::map<PolyKey, std::string> disp_dec_of_;         // the rule that hides it
    std::set<PolyKey> disp_back_;                        // drawn, but moved behind a twin (twin_lose)
    std::map<PolyKey, PolyKey> disp_doubles_;                // 21.12.2026 (S180): the doubles Hide doubles takes out -> the one over each
    std::map<std::string, int> dbl_solid_;               // (S180) a polygon's texture and UV of a room -> doubles_solid (dbl_solid)
    int dbl_solid(Loaded& L, const std::vector<const MTri*>& t);
    int bake_doubles(Loaded& L, json& f, std::string* note = nullptr);   // (S180) the bake's marks of the doubles: the doubles out
    std::vector<PolyKey> disp_twins_at(int i);           // the polygon of disp_all_[i] and those at its place
    bool disp_twin_pair(const PolyKey& a, const PolyKey& b);   // a and b at one place
    void disp_twin_choose(RoomEdit& E, json& M, int row);       // row drawn there, the others hidden; -1 - their marks go
    void disp_twin_set(RoomEdit& E, json& M, const PolyKey& q, bool on);   // its box: drawn here (Keep) or not (Hide)
    void disp_side_one(RoomEdit& E, json& M, const PolyKey& q);            // its Two-sided on / off
    void disp_side_toggle(RoomEdit& E, json& M);                            // (S77) the picked: Two-sided, again One-sided, again Two-sided
    // 02.12.2026 (S96): In camera N of the Marks - the picked in the shot rec of Original (cam_no - the camera's number on the screen)
    // 06.12.2026 (S105): in all the records of its camera (recs - cam_recs), as the game applies their rules together
    void disp_cam_cut(RoomEdit& E, const std::vector<int>& recs, int cam_no, int how);   // 1 Hide here, 0 Draw here although cut, -1 as the room (their side here too)
    void disp_cam_hide(RoomEdit& E, const std::vector<int>& recs, int cam_no);           // Hide here; again, all of them hidden here - off
    void disp_cam_side(RoomEdit& E, const std::vector<int>& recs, int cam_no);           // Two-sided here, again One-sided here, again Two-sided
    void disp_cam_keep(RoomEdit& E, const std::vector<int>& recs, int cam_no);           // (S186) drawn here although cut; again, all of them - off
    // 22.12.2026 (S186, the audit: "one row of actions on the picked, one Hide with a place: everywhere, this camera, this shot"): Where the
    // row of the Marks (Hide, Keep, Two-sided, Clear marks; Del) holds - 0 everywhere, 1 the camera Original looks through, 2 the
    // cutscene's shot at the playhead (disp_where_tick_: from the tick on, not all of it); the cutscene - scr_scene_marks_
    int disp_where_ = 0;
    bool disp_where_tick_ = false;
    std::string disp_why_text(const PolyKey& k);         // drawn, or why not
    std::string tw_probe_, tw_log_;                      // --twin-probe <dir> (checks): Page through, Show all, a click, the choice
    int tw_probe_n_ = 0;
    json tw_doc0_;
    void twin_probe(Loaded& L);
    std::string cfill_probe_, cfill_log_;                // --cutfill-probe <dir> (checks, 03.12.2026, S102; <dir>\RoomBake - its own copy): Page
    int cfill_probe_n_ = 0;                              // through's Script's set in each cutscene - every static piece of the bake's Always drawn
    void cfill_probe(Loaded& L);
    std::string bview_probe_, bview_log_;                // --bakeview-probe <dir> (checks, 03.12.2026, S103; <dir>\RoomBake - its own copy):
    int bview_probe_n_ = 0;                              // Original through a room camera as the game draws a baked room, his Hide taken out,
    json bview_doc0_;                                    // With the bake off as before
    int bview_cam_ = 4;                                  // --bakeview-cam <n>: through the camera numbered n (4 by default)
    bool bview_reg_ok_ = false;                          // --bakeview-reg x,y,z: Regina there (a moving camera after her, as in
    float bview_reg_[3] = {0, 0, 0};                     // a save of the player's)
    void bview_probe(Loaded& L);
    std::string sm_probe_, sm_log_;                      // --smooth-probe <dir> (checks, 09.12.2026, S113; <dir>\RoomBake - its own copy): the
    int sm_probe_n_ = 0;                                 // bake's "smooth" in Display (Modern, Original), the Rooms view and Save
    void smooth_probe(Loaded& L);
    std::string cside_probe_, cside_log_;                // --cutside-probe <dir> (checks, 06.12.2026, S106; <dir>\RoomBake - its own copy): every
    int cside_probe_n_ = 0;                              // texture one-sided in Original and in a cutscene with the bars, the Studio's marks
    json cside_doc0_;                                    // keeping a back; Modern without the bars as before
    void cutside_probe(Loaded& L);
    std::string sfor_probe_, sfor_log_;                  // --sidesfor-probe <dir> (checks, 06.12.2026, S106, the review): the room's
    int sfor_probe_n_ = 0;                               // Textures with Sides for a cutscene - the view beside one-sided as the bars
    void sidesfor_probe(Loaded& L);
    std::string ppoly_probe_, ppoly_log_;                // --piecepolys-probe <dir> (checks, 05.12.2026, S104; <dir>\RoomBake - its own copy):
    int ppoly_probe_n_ = 0;                              // Pieces' Pick its polygons, Two-sided on them, Save to a check's copy - the marks on
    json ppoly_doc0_;                                    // the group the build puts the copy at, its sig, the doc read back the same
    void ppoly_probe(Loaded& L);
    // the room moved by the marks (disp_all_'s order; ui_rooms.cpp room_moves): each triangle's turn of its piece's place
    // (world = turn model), each polygon's front in its model and doubled area - Pull / Push / Move of the panel go by them
    std::vector<MTri> disp_allm_;
    std::vector<std::array<float, 9>> disp_turn_;
    std::map<PolyKey, std::array<float, 4>> disp_front_;
    // box select (player: "pick with a box, everything under it; with a key held or from an empty place"): it goes on (a drag
    // from an empty place or with Ctrl), its view's picture's top left and start, Box through - the hidden behind too
    unsigned disp_pick_gen_ = 0;                         // pick_gen_ after the display's own pick_fill: another one - the view and its clicks are someone else's
    int disp_box_ = 0;                                   // 1 - a press that may start one, 2 - drawn
    // 13.11.2026 (S53, the player: "all the polygons under the box... not only the ones facing me"): the box always picks every
    // polygon of the view under it, its back to the eye or behind others too (no checkbox); false - only what the picture shows
    // (the checks compare the two)
    bool disp_box_through_ = true;
    View3D* disp_box_view_ = nullptr;
    float disp_box0_[2] = {0, 0}, disp_box_img_[2] = {0, 0};
    int disp_box_n_ = 0;                                 // polygons the last box picked
    void disp_box_pick(View3D& V, float x0, float y0, float x1, float y1, bool add);
    void disp_nudge(RoomEdit& E, json& M, float step, const float* world, const char* what,
                    const std::set<PolyKey>* only = nullptr);   // Pull / Push / Move of the picked (only - of these)
    std::string fx_probe_, fx_log_;                      // --fx-probe <dir> (checks): Push, Pull, Two-sided, a box - shots and numbers
    int fx_probe_n_ = 0;
    PolyKey fx_p_;
    json fx_doc0_;                                       // the room's doc before it (it goes back after)
    void fx_probe(Loaded& L);
    std::string layer_probe_, layer_log_;                // --layer-probe <dir> (checks, S39): the pieces' layers - shots and numbers
    int layer_probe_n_ = 0;
    json layer_doc0_;                                    // the room's doc before it (it goes back after)
    void layer_probe(Loaded& L);
    std::string cb_probe_, cb_log_;                      // --calc-bake-probe <dir> (checks, 08.11.2026): the game's answer with the bake
    int cb_probe_n_ = 0;
    void calc_bake_probe(Loaded& L);
    std::map<PolyKey, int> disp_act_;                   // the act of each marked polygon in the view now (ui_rooms.cpp act_code)
    // 08.11.2026: a polygon moved now by the rules' decisions (S45: Pull / Push - a twin that loses is not moved) - mm along its
    // front, by whom
    struct DispMoveBy { float along = 0; std::set<std::string> by; };
    std::map<PolyKey, DispMoveBy> disp_move_by_;
    // 12.11.2026 (S45): a twin that loses, at its place - drawn behind by depth (the rules' twin_lose): by
    // whom; disp_zb_ - all of them now (View3D::TriFx::zback)
    std::map<PolyKey, std::set<std::string>> disp_zb_by_;
    std::set<PolyKey> disp_zb_;
    // 12.11.2026 (S39): a polygon under a higher layer's - the one over it (the largest overlap), the layers, hidden or behind;
    // the view's counts now, two layers or more among the drawn
    // (13.11.2026, S52: off - its hide of the layers is off now: no piece of a higher layer than its piece's is in the room at the
    // state and step of the view, as the game draws it; disp_lhide_off_ - how many)
    struct DispLayerBy { PolyKey over; int up = 0, low = 0; bool hidden = false, off = false; };
    std::map<PolyKey, DispLayerBy> disp_lby_;
    int disp_lhide_n_ = 0, disp_lback_n_ = 0, disp_lhide_off_ = 0;
    bool disp_layers_on_ = false;
    std::map<std::string, std::pair<int, std::string>> disp_rule_n_;   // rule -> its decisions in the room, their act
    double disp_t_ = -1;                                 // the files looked at last (ImGui time)
    std::string disp_probe_;                             // --disp-probe <json> (checks): Original, a mark, a cut, the bake written there
    int disp_probe_n_ = 0;
    std::string disp_view_key(Loaded& L);
    void disp_outlines();
    void disp_look(Loaded& L, int cam);                  // Original: through the camera record cam (4:3)
    // 02.12.2026 (S97): Original's cut in front of the camera as it is now - a moving one after Regina (walked, Play, Page
    // through's run at the tick; else the middle of its zones): cut_cam - its camera (-1 none), cam_now - its eye and target,
    // cut_live - each frame before the view's key (on the move 10 times a second, in Page through each tick)
    int disp_cut_cam(Loaded& L);
    bool disp_cam_now(Loaded& L, int cam, float e[3], float t[3]);
    void disp_cut_live(Loaded& L);
    bool disp_cut_ok_ = false;
    int disp_cut_of_ = -1;
    const DiscFile* disp_cut_f_ = nullptr;
    float disp_cut_e_[6] = {0, 0, 0, 0, 0, 0}, disp_cut_prev_[6] = {0, 0, 0, 0, 0, 0};
    double disp_cut_t_ = -1;
    bool scr_room_cam(Loaded& L, const VmState& st, float e[3], float t[3]);   // (S97) the run's room camera at st, a moving one after her
    int disp_rec_of(Loaded& L, int cam);                 // the export's number of that record (its off, else the same)
    std::vector<int> cam_recs(Loaded& L, int cam);       // (S105) the export's numbers of all the records of its camera (the bake's order)
    bool disp_save_room(Loaded& L, std::string& err, const fs::path& to = fs::path(), std::string* what = nullptr, json* again = nullptr);   // any room's display into RoomBake/display, a public studio's edits into the mod (S118; Save all too); to - the whole bake elsewhere (checks); again - a public studio's own bake of the base with no change (em_own)
    // 21.11.2026 (S81): the bake's cutscenes named by the script the build makes (roombake.h ScriptPlaces): the room's places (a
    // build of a copy of its edits; none in the work folder - the disc's script; while a build of the package runs - the last
    // ones known), its bake checked so (09.12.2026, S115: reading writes nothing; true - another build's names, msg says it), the
    // bakes of the rooms a build made renamed so
    bool bake_places_of(Loaded& L, ScriptPlaces& pl, std::string& err);
    bool bake_places_check(Loaded& L, std::string& msg);
    void bake_places_built(const std::map<std::string, ScriptPlaces>& built);
    std::map<std::string, ScriptPlaces> places_cache_;
    // 05.12.2026 (S104): the copies of placed pieces the build makes of a room's work folder (the package's build of its files as
    // they are, else a build of a copy of them); the bakes' marks of their polygons on the copies the package's build put
    bool piece_copies_of(Loaded& L, std::map<std::string, PieceCopyPut>& put, std::string& err);
    struct CopiesKnown { std::string key; std::map<std::string, PieceCopyPut> put; };
    std::map<std::string, CopiesKnown> copies_cache_;   // room ("ST103") -> its copies as the room the game reads has them (key: its folder's files and that DAT)
    void bake_copies_built(const std::map<std::string, std::map<std::string, PieceCopyPut>>& built);
    fs::path room_dat_won(const DiscFile& f) const;   // (S104, review) the room's DAT the game reads ("" - the disc's room)
    // 09.12.2026 (S113): the room's bake "smooth" (smooth.h) on a view's triangles - shown: tris with the smoothed colours, fx: the
    // corners' normals (View3D::TriFx::sn); use - the room mesh's (its pieces too; none - all); the number smoothed
    int smooth_fx(Loaded& L, const std::vector<MTri>& tris, const std::vector<uint8_t>* use, std::vector<MTri>& shown,
                  std::vector<View3D::TriFx>& fx);
    int smooth_n_ = 0;   // (S113) the triangles the last room_mesh or Display's mesh smoothed (the probe)
    void copies_as_game_reads(const DiscFile& f, const fs::path& won, std::map<std::string, PieceCopyPut>& put);
    std::map<std::string, std::string> disp_held_;   // room ("103") -> the marks of placed pieces' polygons held and why
    fs::path bake_dir();                                 // the RoomBake folder ("" - none chosen, none found)
    // 09.12.2026 (S116, the main session on D: "Save in Edit Mesh and Bake lights write into mods\<package>\bake\display\STxxx.json
    // and mods\<package>\bake\lights\STxxx.json of the package he works in ... A room in a package with no bake of its own opens
    // with RoomBake\display (the base "from the game"), not with another package's bake. RoomBake is not moved or changed"; the
    // player: "if I make a new mod, this new mod is made anew, from the game. And does not overwrite the old one"): the bakes of
    // the package the studio works in (mods itself when it works in none) - written there only; RoomBake's, the base, read when
    // the package has none of the room, never written. 10.12.2026 (the player: "Mine is like the mod's default code. It is not in
    // the mods folder ... the public version of the studio ... bakes the changes it puts into the mods folder"): that is a public
    // studio's way (no RoomBake folder); his studio (a RoomBake beside it or above it, or chosen) bakes into RoomBake, as before
    bool bakes_in_mod();                                 // true: a public studio (no RoomBake; --packbake-probe) - its edits into mods
    // 10.12.2026 (S118, the main session: "Two levels. The first is his mod, that is the original game: all the installer puts ...
    // The second - the players' mods over it"; "Save in Edit Mesh ... writes into the folder of this room in the package,
    // mods\<package>\rooms\STxxx\ ... the mod keeps only what the modder changed, and the game lays it over his room as it is now"):
    // a public studio opens a room as the game installed has it (the base: his bake packed into DinoCrisisME.exe beside the mods)
    // with the edits of the package it works in over it; its Save writes what differs from the base into rooms\STxxx\edit_mesh.json
    // (editmesh.h). His studio reads and writes RoomBake's bakes, as before
    fs::path mod_rooms_dir();                            // <the package>\rooms ("" - no mods folder); a check's own: beside its RoomBake
    fs::path room_edit_mesh(const std::string& st);      // <the package>\rooms\STxxx\edit_mesh.json ("" - no mods folder)
    fs::path room_bake_out(const std::string& st, const char* kind);   // Save's file: RoomBake's; a public studio's - edit_mesh.json ("display" only)
    fs::path room_bake_in(const std::string& st, const char* kind);    // RoomBake's file of the room ("" - no RoomBake)
    std::string room_base_key(const std::string& st, fs::path* exe = nullptr, fs::path* file = nullptr);   // "none", "exe:...", "file:..."
    bool room_base_doc(const std::string& st, json& doc, std::string* where = nullptr, std::string* err = nullptr);   // a public studio's base
    std::string room_bake_key(const std::string& st);    // the files the room's bake is made of now (another - read again)
    bool room_bake_doc(const std::string& st, json& doc, std::string* err = nullptr, bool* of_mod = nullptr, std::string* base_where = nullptr);
    bool room_edits_of(const std::string& st, json full, json& edits, json* base, std::string& err, const json* again = nullptr);   // a public studio: what differs from the base (again: only the maker's, em_own)
    bool room_bake_put(const std::string& st, json full, std::string& err, json* now = nullptr, std::string* what = nullptr, const json* again = nullptr);
    std::vector<std::string> room_mesh_mods(const std::string& st);   // the packages that are on with edits of the room the game lays over too
    fs::path base_exe_;                                  // --base-exe <exe> (checks, S118): a public studio's base from that exe (read only)
    std::string em_pak_key_, em_pak_err_;                // (S118) the bakes packed into the game's exe (a public studio's base)
    std::map<std::string, std::string> em_pak_;
    std::string bake_where(const fs::path& f);           // mods\<package>\rooms\..., RoomBake\... (as the player knows them)
    bool mods_named_ = false;                            // --mods given (checks): a check's package is in those mods
    std::string pb_probe_, pb_log_;                      // --packbake-probe <dir> (checks, S116; S118): Save into the package
    int pb_probe_n_ = 0, pb_fail_ = 0;
    bool pb_public_ = false;                             // (S116) --packbake-probe: the public studio's way with a RoomBake of its own, then his
    void packbake_probe(Loaded& L);
    std::string emn_probe_, emn_log_;                    // --emnoise-probe <dir> (checks, S118): every room saved - its edits against the base
    int emn_n_ = 0, emn_room_ = 0, emn_fail_ = 0;
    void emnoise_probe(Loaded& L);
    std::string dbl_bake_;                               // 21.12.2026 (S180): --doubles-bake <dir> - the doubles into every bake
    int dbl_bake_n_ = 0;
    bool dbl_dry_ = false;                               // --doubles-dry: none written
    void doubles_bake_all(Loaded& L);
    std::string lbody_list_;                             // 21.12.2026 (S181): --late-body-list <dir> - every room's body of a later state
    int lbody_n_ = 0;
    void late_body_list_all(Loaded& L);
    void disp_open(Loaded& L);
    void disp_panel(Loaded& L);
    bool disp_viewport(Loaded& L, bool hovered, float img_x, float img_y, View3D* view = nullptr);   // true - took the mouse; view: the scene's (R6)
    void disp_refresh(Loaded& L, bool keep_view);
    std::map<std::string, std::string> disp_game_rules();   // every rule's value in the game: the export's, else the catalog's
    // 06.11.2026 (plan room_display 4.6, DC_ROOM_CALC v1 of the main session; roomcalc.h; player: "these are the ones the
    // studio must show the fixes act on. In the studio"): what the game does to each polygon of the room - a copy of the dev
    // game without a screen draws it from a copy of a save of the room with the rules set here. "As the game draws" leaves out
    // of the view what the game does not draw (what its rules and its walk leave out; in Original, through the camera it was
    // asked with, what that camera cuts too), the section says why per polygon, "What each rule does here" flips the rules
    // one by one and puts its numbers on the rows of the rules
    RoomCalc calc_;
    fs::path calc_root_;                                 // the RoomBake folder it was set up from
    std::string calc_stamp_;                             // the copy of the game and its keys as set up
    double calc_t_ = -1;                                 // the copy and the saves looked at last (ImGui time)
    std::vector<CalcSave> calc_saves_;                   // the room's saves, newest first
    std::string calc_saves_st_;
    std::string calc_pick_;                              // the save chosen (UTF-8 path; "" - the newest)
    // 15.12.2026 (S140, the player: "remove these sections, nothing extra in the studio"): off - What the game does is not
    // on Edit Mesh (dev_panels: for the checks only; Rules of the game gone, S183); Save keeps the decisions the room's bake holds (S93)
    bool calc_on_ = false, calc_draw_ = false;           // ask the game; leave out what it does not draw
    bool dev_panels() const;
    // 08.11.2026: ask the game with the bake as Save would make it now (off: the rules only, as with no bake) - its folder
    // calc/bake/<FNV of the bake> (DC_ROOM_BAKE_DIR of the request), the doc it was made of, why there is none
    bool calc_bake_ = true;   // 08.11.2026 (S16, player: "With the bake by default - yes")
    fs::path calc_bake_dir_;
    std::string calc_bake_sig_, calc_bake_err_;
    double calc_bake_t_ = -1;
    void calc_bake_make(Loaded& L);
    CalcRequest calc_req_;                               // the view's request
    std::string calc_sig_;                               // what it was made of (the save, the mode, the rules)
    double calc_sig_t_ = -1;
    std::string calc_key_, calc_base_key_;               // its key; the key of the same with the game's own rules
    std::shared_ptr<const CalcAnswer> calc_ans_;         // the answer the view uses: its request's, else the last of the save and mode
    std::string calc_ans_key_;
    int calc_room_n_ = 0, calc_drawn_n_ = 0;             // the polygons of the room (the view's), of them the game draws
    std::vector<PolyKey> calc_walk_out_;                 // those the game's walk does not touch now
    // 13.11.2026 (S53, ST202: the desk of the base state hidden by a save after its fall): a piece the story changes
    // (group_dyn_word) that the save's walk has none of - the save is at another moment for it, the state or the step looked
    // at decides it (drawn, "As the game draws" too); not in calc_walk_out_
    std::vector<PolyKey> calc_moment_;
    std::set<uint32_t> calc_moment_gp_;
    std::string calc_mine_key_;                          // the rules set here against the game's: what they hide and show
    std::vector<PolyKey> calc_mine_hid_, calc_mine_shown_;
    struct CalcAct { std::string key; bool flip_on = false, done = false, failed = false; std::vector<PolyKey> hid, shown; };
    std::map<std::string, CalcAct> calc_act_;            // rule -> what turning it on does here (the sweep, against calc_sweep_base_)
    std::string calc_sweep_base_;                        // the view's key the sweep compares with
    int calc_sweep_seen_ = -1;                           // calc_.done_n() it was looked at with
    int calc_probe_ = 0, calc_probe_step_ = 0;           // --disp-probe: 1 waits for the game, 2 written
    double calc_probe_t_ = 0;
    std::string calc_probe_log_;
    void calc_tick(Loaded& L);
    const CalcAnswer* calc_fit(Loaded& L, std::string* why = nullptr);   // the answer when it fits the view (mode, camera), else why not
    void calc_sweep(const std::map<std::string, std::string>& game);    // flip every rule of the room once (the view's request)
    void calc_probe(Loaded& L);
    // 09.11.2026 (S28, the player's (a) "the calculation on saves"): a room whose export has no decisions of the rules the
    // calculation decides for (roomcalc.h calc_decisions: DC_ZF_CONSOLE, DC_ROOM_DUP_ORDER, the rules of versions and twins)
    // gets them from the game's answers on its newest 10 saves, each in Original and Modern with the rules set here: the view
    // and Save use them as the export's (the bake's "calc_decisions" keeps their FNV); nothing of the game's is written
    struct CalcDecAsk { std::string key, label, path; bool modern = false; };
    std::vector<CalcDecAsk> calc_dec_ask_;               // the requests for them now: each save in Original, then Modern
    std::string calc_dec_sig_, calc_dec_st_;             // what was asked (the copy, the saves, the rules); the room they are of
    double calc_dec_t_ = -1;                             // asked last (ImGui time)
    int calc_dec_seen_ = -1;                             // calc_.done_n() the answers were looked at with
    bool calc_dec_ready_ = false;                        // every answer of calc_dec_ask_ came and calc_dec_ is theirs
    int calc_dec_got_ = 0, calc_dec_none_ = 0, calc_dec_saves_ = 0;   // answers come, of them with no room drawn; saves drawn
    std::vector<ExpDecision> calc_dec_;                  // the decisions (of the asks before while new ones are made)
    std::string calc_dec_fnv_;                           // their FNV ("" - none made yet)
    std::vector<std::string> calc_dec_took_;             // a line a save: its shots in Original and Modern
    std::vector<ExpDecision> disp_dec_;                  // what the view and Save use: the export's and the calculation's
    bool disp_ex_dec_ = false;                           // the export has decisions of these rules (then no calculation)
    // 30.11.2026 (S93, the player's ST503: "I fixed it all, I pushed all these notes out so they would not clip, not z-fight. And
    // now I open it, and they z-fight again"): the decisions of these rules the room's bake holds (its marks "from" one of them and
    // the ones its "calc_decisions" holds back, "held"). While the calculation has none of its own here (no save of the room, none
    // of its saves drew it, Ask the game off, no copy of the game, its answers not all come yet), the view and Save use these: a
    // Save keeps them all
    std::vector<ExpDecision> disp_kept_dec_;             // of disp_.file (ui_rooms.cpp bake_kept_dec)
    json disp_kept_cd_;                                  // its "calc_decisions" (null - none)
    std::string disp_kept_fnv_;                          // calc_dec_fnv of disp_kept_dec_ ("" - none)
    std::string dec_probe_, dec_log_;                    // --dec-probe <dir> (checks, S28): the rules' decisions of the room's saves
    int dec_probe_step_ = 0, dec_probe_n_ = 0;
    void calc_dec_tick(Loaded& L);
    bool calc_dec_used() const;                          // calc_dec_ is of the view's room and the export has none of these
    void disp_dec_sync();                                // disp_dec_ and the rules' counts again
    void disp_kept_sync();                               // (S93) disp_kept_* of disp_.file again, then disp_dec_sync
    bool calc_dec_live() const;                          // (S93) calc_dec_used() and made on a save that drew the room
    bool calc_dec_kept() const;                          // (S93) the view and Save use disp_kept_dec_
    std::string calc_dec_key() const;                    // (S93) of the decisions used: the view's key, the bake for the calculation
    void dec_probe(Loaded& L);
    // 06.11.2026 (R5/R6, plan room_display 5, STUDIO_NOTES_1106 8, ui_script_vm.cpp; player: "the studio must be able to do
    // this"): the room's script run tick by tick (room_vm.h) in Display - the view shows the room at a tick (which pieces are
    // shown, where they stand, what the last change took away), the events, the tasks; the game's camera at the tick (a scene's)
    // left of the free view, the player's marks and pieces of a scene going to the bake's scenes[] {id, from, to, pieces, marks}
    struct ScrRun {
        const DiscFile* f = nullptr;                    // the room it was run for
        std::string sig;                                // what it was run with (the script, the start, the flags, the waits)
        std::shared_ptr<const RoomTimeline> tl;
        std::vector<ScriptAtom> atoms;                  // the script text's commands it ran
        std::string err;
        std::string story;                              // 11.11.2026 (S38f): the flags set more for its actors (room_sub_flags)
        double ms = 0;                                  // how long the run took
        std::vector<int> scene_subs;
        std::map<int, std::string> titles;              // sub -> its name (sub_titles)
        // the changes worth stepping to: a piece shown, hidden, made over another, moved now and then, a cut of the camera -
        // not what the script does to one thing over and over, more than 12 times (a fan turning, a light blinking, the
        // camera shaking: busy, "k12 moves", "camera shake"); major - per event, whether it is one of them
        std::vector<int> big;
        std::set<std::string> busy;
        std::vector<char> major;
        int tick = -1;                                  // the state below is of this tick
        VmState st;
        int hall_tick = -1;                             // 26.12.2026 (S202): another hall stands in the room's place at this tick (scr_hall)
        bool hall = false;
        // 07.11.2026 (player: "in every cutscene there are shots and flights of the camera - split it into them; which camera,
        // which shot"): the shots of the run - a new one where the script cuts its camera, gives it back, takes it or jumps it,
        // or the room's camera changes; both ends in; the script's camera or the room's (rec - its record); at - the command
        // that cut to it (its old place in the script, -1 none); tick_guess - it begins after a wait the studio let go,
        // path_guess - its camera's path is the studio's guess; fly - where its camera moves (ticks from - to)
        struct Shot {
            int from = 0, to = 0;
            bool scripted = false;
            int rec = -1;
            int64_t at = -1;
            int nid = -1;                               // 21.11.2026 (S81): its command a new one - its number
            bool tick_guess = false, path_guess = false;
            std::vector<std::pair<int, int>> fly;
        };
        std::vector<Shot> shots;
        int n_scripted = 0;                             // shots of the script's camera
        std::vector<char> cams;                         // 25.12.2026 (S195): the slots a camera's own routine orders (ride_cam_sorts)
        std::map<int, RidePainted> paint;               // what is painted over at a tick (scr_painted); of the marks' hides paint_h
        size_t paint_h = 0;
    };
    ScrRun scr_;
    static void scr_shots_of(const RoomTimeline& tl, std::vector<ScrRun::Shot>& out, int& n_scripted);   // the shots of a run
    // 07.11.2026 (player: "half of them are the same thing... show the real number of scenes, routines and shots of the camera,
    // the game's; now it is a heap of repeats and a lot of extra items in the list"): every start of the script run once (the
    // room start, then each routine after it; in a thread of its own) - each cutscene once: the room start's, then a routine's
    // own (its task begins it after the routine started; by the first routine that has it); the routines that start
    // 09.11.2026 (S31, player: "most of them are one cutscene, the same... no repeats"): each item of the list shows what no other
    // shows (RoomTimeline::looks tick by tick); a routine that shows the same as one listed - under it, a camera's own - left out
    struct ScrCensus {
        std::string sig, err;
        struct Scene {
            std::string id, why;
            int sub = 0, from = 0, to = 0, shots = 0, scripted = 0;
            uint64_t look = 0;                          // (S31) its looks from its first tick to its last, hashed
            std::vector<std::pair<std::string, int>> twins;   // (S31) the cutscenes that look as it (a copy in the script), their starts
            std::vector<int> by;                        // (S31) the routines that run it too
            std::vector<int> parts;                     // (S188) its pieces: routines that go on or start in the middle of it
            std::vector<std::pair<std::string, int>> takes;   // (S188) the ids of its commands that take it, their ticks from its first
            std::string story;                          // 03.12.2026 (S101): the story flags its run sets (room_sub_moment), "" none
            bool other = false;                         // (S101) another run of a cutscene listed before it (the same id, not as
                                                        // long): the game keeps one entry of the bake for both
            std::string door;                           // 10.12.2026 (S122): a dinosaur's door scene (its FOLLOWER line's run) - its
                                                        // words in the list ("Dinosaur comes in: actor 4, camera shot 4"); "" none
        };
        std::vector<Scene> scenes;
        std::vector<int> runs;                          // the routines (1..) that start
        std::set<int> own;                              // of them - with a cutscene of their own the list has not had
        std::set<int> same;                             // of them - whose own cutscenes are all of another start (the room start's)
        int never = 0;                                  // routines of the script that never start (in a story moment neither, S114)
        int shots = 0, scripted = 0;                    // the cutscenes' shots (each cutscene once), of them of the script's camera
        double ms = 0;
        std::vector<int> rest;                          // (S31) the routines with no cutscene of their own the list keeps
        std::map<int, int> first, what;                 // (S31) of them: the first tick the view is not the room start's; what
                                                        // differs there (1 the camera, 2 the pieces, 4 the bars)
        std::map<int, std::vector<int>> alike;          // (S31) 0 the room start, else a routine kept -> the routines that show the same
        int dup = 0, cam = 0;                           // (S31) left out: repeats; the cameras' own routines (task 9 runs them with
                                                        // their camera)
        // 03.12.2026 (S101, the player in ST10D: "several cutscenes are missing"): routine -> the story flags set for its own
        // cutscene (room_sub_moment; Page through runs it with them too) and their text; the runs the search took (all routines
        // together; at most kMomentRuns for those that start, as many again for those that never start in the plain run - S114);
        // cap - the search stopped there, a routine after it not tried
        std::map<int, std::pair<std::vector<int>, std::string>> moment;
        int moment_runs = 0;
        bool moment_cap = false;
        // 09.12.2026 (S115, the main session from the player: "put a scene's pieces under the scene itself? ...if it does not spoil
        // what I did with the geometry and only hides or removes what is not needed, then yes"): a routine only a CALL runs (op 0F;
        // not the room start, no camera, run zone, FORK or RESTART starts it) -> the routines that CALL it; per item of scenes - the
        // item it is a piece of (up the calls to a routine that is no such piece: its first item), -1 none. Only the list shows it
        // there: its cutscene, its edits and a click on it are as before
        std::map<int, std::vector<int>> callers;
        std::vector<int> under;
        // 10.12.2026 (S122): a door scene behind story flags (ST10A sub 16: 9/7 and 0/34) - its id -> the flags its run set (the
        // ones the plain run tested, one, then two at once) and their text; Page through runs it with them
        std::map<std::string, std::pair<std::vector<int>, std::string>> door_flags;
        // 23.12.2026 (S188, the player in ST404: "there is one main cutscene there... and all of it is split into several separate
        // pieces. It all plays wrongly"): a routine that others go on as (RESTART) or start (FORK) in the middle of a cutscene - its
        // run is theirs, as the game plays it: the routine that run starts with (by; VmOptions::by), the flags it sets over the
        // state's, the button presses (mash; false - none: the other end of the scene), at - the start whose door Regina comes in by;
        // item - the item it is a piece of (it has none of its own; -1 - it has, or the list needs none), story - the flags' words
        struct Part {
            int by = -1, at = -1, item = -1;
            std::map<int, bool> flags;
            bool mash = true;
            std::string story;
        };
        std::map<int, Part> part;
        int pieces = 0;                                 // (S188) the routines that are pieces of an item: named in its tip
        const Part* part_of(int s) const {
            const auto it = part.find(s);
            return it == part.end() ? nullptr : &it->second;
        }
    };
    std::shared_ptr<const ScrCensus> scr_cen_;
    // 23.12.2026 (S188): the figures of the room the runs pose their actors by, as the game does (room_vm.h vm_figs): made once a room
    std::shared_ptr<const VmFigs> scr_figs(Loaded& L);
    std::shared_ptr<const VmFigs> scr_figs_;
    std::string scr_figs_k_;
    // (S188) the census's sig without the script (Page through takes a routine's run from the census just before an edit too)
    const ScrCensus::Part* scr_part(Loaded& L, int sub);   // the piece `sub` is in the census of the room as it is; none - by itself
    // (S188) a run that counts button presses (0x47; she hangs over an edge, a raptor holds her): the end picked - 1 pressed in time,
    // 0 not pressed, -1 the studio's (in time; a piece only the other end has - not); of that room and start only
    int scr_mash_ = -1;
    const DiscFile* scr_mash_f_ = nullptr;
    int scr_mash_sub_ = -1;
    void scr_mash_ui(Loaded& L);                             // the row Ending
    // (S188) an edit kept under the id of a piece (made when the piece was an item by itself): to its cutscene, as the game plays it
    void scr_edits_home(Loaded& L);
    std::future<std::shared_ptr<const ScrCensus>> scr_cen_job_;
    bool scr_census(Loaded& L);                         // true - scr_cen_ is of the script as it is now (else counting, or none)
    std::string scr_want_scene_;                        // the cutscene the list picked: its index found in the next run
    void scr_pick(int sub, const std::string& scene_id);   // what runs (0 - the room start), its cutscene by its id ("" - its own)
    float scr_list_r_[4] = {0, 0, 0, 0};                // the list of what runs on the screen, closed (--shot-probe clicks it)
    bool scr_on_ = false;                               // Page through: the view shows the room at the tick
    bool scn_paged_ = false;                            // 13.12.2026 (S125): scr_on_ is the Script page's (its Timeline on)
    bool scr_open_once_ = false;                        // 13.12.2026 (S125b): Edit Mesh's Script section opens once (from the Script page)
    int scr_start_ = 0;                                 // 0 - the room start, else the sub (after the room start)
    // 10.12.2026 (S122): the door scene the list picked (a FOLLOWER line's id, ScrCensus::Scene::door) - the run of its routine
    // plays it; of that room and routine only (another start - none). scr_door_cam: the view through its camera (the line's eye
    // and target), or the view's eye and target into the line (one step of the history)
    std::string scr_door_;
    const DiscFile* scr_door_f_ = nullptr;
    int scr_door_sub_ = -1;
    bool scr_door_cam(Loaded& L, bool from_view);
    // 15.12.2026 (S143, the player: "in the cutscenes the characters stand not where they should, the cameras behave not as in the
    // game"; "apply these fixes to all the rooms, globally"): the door Regina comes in through in the runs (Page through, the list
    // of cutscenes), picked in Comes in from - "" the studio's (vm_entry_pick: the room the run compares "came from" with, else the
    // first open door), "-" none (the room's zero, as before S143), else the door's key; of that room only
    std::string scr_from_;
    const DiscFile* scr_from_f_ = nullptr;
    std::vector<VmDoorIn> scr_doors(Loaded& L);              // the doors into the room (door_ins_; none while they are read)
    int scr_from_pick(Loaded& L, const std::vector<VmDoorIn>& doors);   // -2 the studio's, -1 none, else the door picked
    int scr_entry(Loaded& L, const std::vector<VmDoorIn>& doors, int sub, const std::string& door);   // a run's door (-1 none)
    std::string scr_auto_k_;                                 // vm_entry_pick of the script as it is (read again on a change)
    int scr_auto_ = -1;
    std::map<int, std::shared_ptr<const Bytes>> scr_roster_;   // a stage -> its roster as the game reads it (null: none)
    std::shared_ptr<const Bytes> scr_roster(int stage);
    void scr_entry_ui(Loaded& L);                            // the row Comes in from
    int scr_tick_ = 0;
    int scr_ext_ = 30;                                  // ticks a wait the game's code releases stands
    // 13.11.2026 (S54, Go on): the flags the player let the game's code set where the run stood waiting on the game (bank * 1000
    // + bit -> the tick), the run goes on from there; of the room, start and state they were set for (scr_fresh drops them)
    std::map<int, int> scr_raise_;
    const DiscFile* scr_raise_f_ = nullptr;
    int scr_raise_sub_ = -1, scr_raise_state_ = -2;
    bool scr_play_ = false;
    double scr_play_t_ = 0;
    int scr_play_to_ = -1;                              // Play stops here: the Script page's Timeline - its event's end; -1 - Display's
                                                        // (the end of the cutscene it plays in, else of the run)
    void scr_advance(float dt);                         // 08.11.2026 (S22b2): Play of both - in frame(), on any page
    // 08.11.2026 (S22b2, D8): what runs is one choice - Display's list (scr_start_) and the Script page's event (E.scn_ev): the
    // event picked anew runs its subroutine, a start picked anew picks its event; another room - from its start (in scr_fresh)
    const DiscFile* run_f_ = nullptr;                   // the room run_sync saw last
    int run_ev_ = -2, run_sub_ = 0;                     // the event and the start it saw last
    void run_sync(Loaded& L);
    int scr_scene_ = -1;                                // the scene picked (scr_.tl->scenes)
    bool scr_scene_marks_ = false;                      // Marks and Pieces edit the picked scene's entry
    // 07.11.2026 (player: "the room vanishes in Page through in a scene that should show the whole room, though I set it to show"):
    // off - the whole room at the tick (what the script hides there drawn too, where it stands); on - only what it shows
    bool scr_set_only_ = true;                          // (S54) Page through draws what the game draws at the tick (probes: false - the whole room)
    int scr_hid_n_ = 0;                                 // triangles the script hides at the tick (the view's)
    // 08.11.2026 (plan 4.8, item 26: Force - drawn where the script's gate hides it too): the script's section slot of each
    // triangle of disp_all_ in Page through (-1: the room body; empty out of Page through) and the copy clicked last there
    std::vector<int> scr_src_;
    int disp_copy_ = -1;
    bool scr_all_ev_ = false;                           // the event list: every event (else what changes the picture)
    int scr_ev_seen_ = -1;                              // the tick the event list was scrolled to
    std::vector<MTri> scr_gone_;                        // what the last change (30 ticks at most before) took away or moved
    std::vector<int> scr_gone_k_;                       // (S102) the slot of each of them
    std::set<int> scr_gone_hid_;                        // (S102) of those slots, the ones it only hid: they stand as before at the tick
    View3D v3d_scene_;
    bool v3d_scene_ok_ = false;
    bool scene_free_ = false;   // 07.11.2026: the scene's view turned by the mouse - the game's camera not followed until O / Game camera
    std::string scr_mesh_key_;                          // what the scene view's mesh was made with (disp_key_)
    std::string scr_pages_of_;                          // 12.11.2026 (S48): whose video memory the scene view's pages are of (the disc,
                                                        // the room, the kinds of other rooms put into it): another - they go
    bool scr_pages_keep_ = false;                       // (S48, --scnpages-probe) the old way: its pages kept from room to room
    std::string scr_probe_;                             // --scr-probe <txt> (checks), --scr-sub N
    int scr_probe_n_ = 0, scr_probe_sub_ = 0;
    bool scr_probe_still_ = false;                      // (S54) --scr-still: the view not turned for the shot (the game's camera)
    int scr_probe_tick_ = -1, scr_probe_go_ = -1;       // (S54) --scr-tick N: the look at that tick; --scr-go K: Go on with the K-th flag
    // 07.11.2026 (player: "this interface is awful, not intuitive... for each camera a shape of a box or a cylinder that hides
    // the polygons at a distance in front of the camera and within a width around it, turned on and off, handled while the
    // scene plays"; "pick polygons, they become a group - one row of the timeline - when you set a Hide / Show key on it; or a
    // key over a whole shot"; "the thousands of events must not be shown"): Page through is a timeline of the shots and
    // flights of the camera with the scene's groups as rows (ui_script_vm.cpp scr_timeline); a shot's cut shape - a room
    // camera's D["shot_cut"][rec]["shape"], a scene shot's D["scenes"][id]["shots"][{"cut"}] {kind box | cylinder, depth,
    // width, height, on} - cuts in the view (ui_rooms.cpp ShapeTest), outlined orange; a group D["scenes"][id]["groups"]
    // [{name, polys, keys: [{tick (of the scene), cut + after (of its shot), hide}]}] hides its polygons from a Hide key to
    // the next Show key while the scene runs. 19.11.2026 (S76): a key's "one_sided": true - only their front drawn from it
    // (none - as the room has it); each key holds both states, set on their own (ui_script_vm.cpp KeyCh)
    struct ShapeRef {
        int kind = 0;                                   // 0 none, 1 a room camera's, 2 a shot of a scene
        int rec = -1;                                   // 1: the export's number of the camera record
        std::vector<int> recs;                          // 1: (S105) the export's numbers of all the records of its camera
        std::string scene, cut;                         // 2: the scene's id, the shot's key ("0FE4" - its cut command, "#3" - its number)
        std::string label;                              // "Shot 3 of 6", "Camera 2"
        float eye[3] = {0, 0, 0}, tgt[3] = {0, 0, 0};   // the camera now (world mm, Y down)
        bool cam_ok = false;
    };
    ShapeRef shape_ref(Loaded& L);                      // the shape the view applies now
    const json* shape_get(const json& D, const ShapeRef& r);
    json& shape_make(json& D, const ShapeRef& r);
    void shape_spread(json& D, const ShapeRef& r);      // (S105) a room camera's: its own record's shape to all the records of the camera
    std::vector<const json*> shapes_of(const json& D, const ShapeRef& r);   // (S105) the shapes acting now (a camera's: of all its records)
    void shape_ui(RoomEdit& E, json& D, const ShapeRef& r);   // on / off, box / cylinder, its sizes
    int scr_shot_of(int tick) const;                    // the shot of a tick (scr_.shots), -1 none
    const VmScene* scr_tl_scene() const;                // the timeline's scene: the picked one, else the one at the tick, else the first
    std::string scr_shot_key(const VmScene& sc, int shot) const;   // its key in the scene's shots[] ("0FE4", "N3", "#3")
    std::string scr_shot_label(Loaded& L, int shot);               // "Shot 3 of 6", "Camera 2" (the room's)
    int scr_key_tick(const VmScene& sc, const json& key) const;    // a group's key: its tick of the run
    json scr_key_at(const VmScene& sc, int tick, bool hide) const; // a key at a tick of the run (by its shot when it has a cut)
    void scr_hidden_now(const json& D, std::set<PolyKey>& out, int ch = 0) const;   // what the groups' keys hide (ch 1: make one-sided) at the tick
    std::string scr_scene_id_now() const;               // (S79) the cutscene that runs at the tick (Page through), "" - none
    json* scr_groups(json& D, bool make);               // the timeline's scene's groups[]
    bool scr_group_state(const VmScene& sc, const json& g, int tick, int ch = 0) const;   // hidden (ch 1: one-sided) at the tick
    void scr_group_set(RoomEdit& E, json& D, int g, int from, int to, bool on, int ch = 0);   // its state from - to (to -1: on); ch 1 - one-sided
    int scr_group_for_sel(json& D, bool make);          // the group of the picked polygons (the same set), else a new one; -1 none
    // (S186) the picked in the cutscene's shot at the playhead: scr_shot_now - the shot (-1: the playhead is in no cutscene), scr_shot_has - what
    // their group has at the tick (hidden, one-sided; others - how many of them another group hides there), scr_shot_act - what 0 Hide,
    // 1 One-sided (on: 1, 0, -1 the other of what it is), 2 both off; tick - from the playhead to its next change, else all the shot
    int scr_shot_now(const VmScene** sc = nullptr) const;
    void scr_shot_has(json& D, bool& hid, bool& one, int& others);
    void scr_shot_act(RoomEdit& E, int what, int on, bool tick);
    void tl_transport(const char* id, int t0, int t1, int run_end, const std::vector<int>& stops, int to, bool shots);   // (S69) the one transport of the two timelines
    void scr_timeline(Loaded& L, json& D);              // (S37v) at the bottom as the Script's Timeline: the transport, Shots, the lanes, the groups
    void scr_overlay(Loaded& L, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1);   // (S37v) Display's view: the actors at the tick
    int scr_grp_ = -1;                                  // the group picked (of the timeline's scene)
    int scr_drag_g_ = -1, scr_drag_k_ = -1;             // a key dragged: its group and index
    json scr_drag_keys0_;                               // (S76) its group's keys when it was taken
    int scr_drag_t0_ = -1, scr_drag_t_ = -1;            //   its tick then and now
    bool scr_scrub_ = false;                            // the playhead dragged
    int scr_wdrag_ = -1, scr_wdrag_v_ = 0, scr_wdrag_v0_ = 0;   // (S54) a Wait's end dragged: its command, its frames now and before
    double scr_wdrag_x0_ = 0;                                    //   the tick under the mouse when it was taken
    int scr_wset_[2] = {-1, 0};                                  //   let go: the command and its frames, into the script next frame
    int scr_menu_g_ = -1, scr_menu_t_ = 0, scr_menu_shot_ = -1;   // a row's menu: its group, the tick and shot it was opened at
    char scr_rename_[64] = {};
    // 11.11.2026 (S37v) the timeline at the bottom as the Script page's: the part of the cutscene shown (scr_vb_ ticks from its start,
    // scr_vn_ its span, 0 - all of it), the bar under its rows dragged (0 the part, 1 / 2 its ends), a right or middle drag along (a
    // right click with no drag - the row's menu on its release: its row and x), the actors' kinds of its lanes (once a run and cutscene)
    double scr_vb_ = 0, scr_vn_ = 0, scr_bar_v0_[2] = {};
    std::string scr_v_sig_, scr_lane_sig_;
    int scr_v_tick_ = -1, scr_bar_ = -1, scr_pan_ = -1, scr_rc_row_ = -1;
    float scr_bar_x0_ = 0, scr_pan_d_ = 0, scr_rc_x_ = 0;
    std::map<int, int> scr_lane_kind_;
    // 11.11.2026 (S38g, the player: "split an object's action - its move, its transform, and the motions it plays ... a click on the
    // arrow or on the actor's name in the timeline opens it into three"): an actor's row of both timelines opens (tl_open_: its
    // slots) into Transform (places, turns, moves; bars - the script moves it to a point), Motion (the 0x24 motions; bars - what it
    // plays, named as the script's lines name it) and Other; the stretches of a run (room_spans) and their words, kept for the last
    // two runs drawn
    struct TlSpans {
        std::weak_ptr<const RoomTimeline> run;
        int used = -1;
        bool lib = false;                  // the words were made with the catalog in
        VmSpans s;
        std::vector<std::string> word[kVmActors], tip[kVmActors];   // a Motion bar's word and its tooltip (of s.play)
    };
    TlSpans tl_spans_[2];
    std::set<int> tl_open_;
    float tl_dbg_[2][3] = {};                          // --stl-probe / --shot-probe (0 the Script page, 1 Display): a name's x, the rows' top, a row's height
    std::vector<std::array<int, 4>> tl_dbg_rows_[2];   // and the rows: lane, slot, part (-1 the actor's own row), the keys drawn on it
    const TlSpans& tl_spans(Loaded& L, const std::shared_ptr<const RoomTimeline>& tl);
    std::string tl_motion_word(Loaded& L, const FileContent* core, const VmSpan& s, std::string* tip);
    bool scr_details_ = false;                          // Script details open (the events, the tasks, the pieces)
    bool scr_jump_ = false;                             // what runs picked anew: to the first tick of its scene
    std::vector<float> disp_lines_, disp_scene_lines_;  // the free view's and the scene view's lines (the shape, the camera's path)
    std::string shot_probe_, shot_log_;                 // --shot-probe <dir> (checks): the shots, a shape, a group's keys, the bake
    int shot_probe_n_ = 0;
    json shot_doc0_;
    void shot_probe(Loaded& L);
    std::string incam_probe_, incam_log_;               // --incam-probe <dir> (checks, S96; <dir>\RoomBake - its own copy): In camera N of
    int incam_probe_n_ = 0;                             // the Marks - Hide, Two-sided, One-sided, As the room in one shot of Original,
    json incam_doc0_;                                   // the other camera and Modern as they were, the bake's "orig_cut" and back
    void incam_probe(Loaded& L);
    int incam_cam_ = -1;                                // (S105) --incam-cam <n>: the probe's camera by its number on the screen
    std::string mcam_probe_, mcam_log_;                 // --movecam-probe <dir> (checks, S97; <dir>/RoomBake - its own copy): Original of
    int mcam_probe_n_ = 0;                              // Edit Mesh through a moving camera - the view and the cut after Regina, Play,
    json mcam_doc0_;                                    // a cut shape and Hide here with it, W taking her over, Page through, the bake
    void mcam_probe(Loaded& L);
    std::string csplit_probe_, csplit_log_;             // --camsplit-probe <dir> (checks, S98; <dir>/RoomBake - its own copy): Original of
    int csplit_probe_n_ = 0;                            // Edit Mesh - the camera on the left, the studio's own view on the right: moved,
    json csplit_doc0_;                                  // fitted, picking there, In camera N of the camera picked, Page through, Modern
    void csplit_probe(Loaded& L);
    std::string cmerge_probe_, cmerge_log_;             // --cammerge-probe <dir> (checks, S99; <dir>/RoomBake - its own copy): Edit Mesh's
    int cmerge_probe_n_ = 0;                            // Cameras in Modern, a row clicked, its eye dragged in the studio's view, Undo,
    json cmerge_doc0_;                                  // From view, the Room tab's row and Cameras from another page, Modern again
    Bytes cmerge_cams0_;
    void cmerge_probe(Loaded& L);
    std::string out_probe_, out_log_;                   // --out-probe <dir> (checks, S38a): Take out, the group's eye, the piece's, Put back
    int out_probe_n_ = 0;
    void out_probe(Loaded& L);
    std::string obj_probe_, obj_log_;                   // --obj-probe <dir> (checks, S38b): the chairs of ST109 whole, Delete, Ctrl+Z
    int obj_probe_n_ = 0;
    void obj_probe(Loaded& L);
    std::string scene_probe_, scene_log_;               // --scene-probe <dir> (checks, 07.11.2026): the scene view at each shot of the
    int scene_probe_n_ = 0;                             // cutscene - the whole room, the script's set, the set with other shots' versions
    json scene_doc0_;
    void scene_probe(Loaded& L);
    std::string play_probe_, play_log_;                 // --play-probe <dir> (checks, 13.11.2026, S57): each cutscene of the list
    std::string bad_ok_;                                // (S57) the probe's note on the pieces when all is well
    int play_probe_n_ = 0;                              // played as a click plays it; at each tick each group's copies and boxes
    void play_probe(Loaded& L);
    std::string lift_probe_, lift_log_;                 // --lift-probe <dir> (checks, 14.11.2026, S60; <dir>\RoomBake - its own copy): the
    int lift_probe_n_ = 0;                              // layers' hides in Modern's free view, in force or off, by the show of the pieces above
    void lift_probe(Loaded& L);
    std::string sp_probe_, sp_room_;                    // --scnpages-probe <dir> --scnpages-room B (checks, 12.11.2026, S48): the scene
    int sp_probe_n_ = 0;                                // view in room A (--select), then in B; its picture against pages decoded anew
    void sp_probe(Loaded& L);
    bool scr_fresh(Loaded& L);                          // run again when the script, the start or the flags changed; false - none
    const VmState* scr_state(int tick);                 // the state at a tick (the last one asked is kept)
    const RidePainted* scr_painted(Loaded& L, int tick, const std::vector<uint64_t>& gone);   // (S195) what another version of its place is painted over there
    // Page through on: the room at the tick and scr_gone_; false - off. 07.11.2026: hid - what the script hides at the tick, where it stands
    bool scr_view(Loaded& L, std::vector<MTri>& tris, std::vector<MTri>* hid = nullptr, std::vector<uint8_t>* dyn = nullptr);
    // 13.11.2026 (S57): the pieces of picked polygons and of other rooms - their CREATE as VmSection::at has it (a new command
    // #N: -1 - N) -> their triangles (fp_tris; none: nothing, never the group the CREATE names); dyn - each one's "the game
    // changes it" (outlined, as Display has it)
    std::map<int64_t, const std::vector<MTri>*> scr_own(Loaded& L, std::map<int64_t, uint8_t>* dyn = nullptr);
    std::vector<const json*> scr_scene_now(const json& D);   // the bake's scene entries in force at the tick
    void scr_panel(Loaded& L);                          // the Script section of Display
    void scr_body(Loaded& L);                           // its body: in the panel or in a window of its own (07.11.2026)
    void scr_shot_ui(Loaded& L, bool page);             // 13.12.2026 (S125): the shot at the playhead - its cut shape, its polygons
    bool scn_page_run(Loaded& L);                       // 13.12.2026 (S125): the Script page's Timeline on - the run pages through
    void scn_marks_probe(Loaded& L);                    // 13.12.2026 (S125): --scn-probe-marks (checks)
    bool scr_scene_view(Loaded& L, float w, float h);   // R6: the game's camera at the tick; false - nothing drawn
    json* scr_scene_entry(json& D, bool make);          // the bake's scenes[] entry of the picked scene
    void scr_probe(Loaded& L);
    // 09.11.2026 (S31): --list-probe <dir> (with --shot, --select STxxx --item display): the list of what runs - its items, none
    // showing the same as another; each routine kept picked - the tick its view first differs; the list opened; list_probe.txt
    std::string list_probe_, list_log_;
    int list_probe_n_ = 0;
    bool list_open_ = false;                            // the probe: "Other routines" open in the list
    int scr_list_rows_ = 3;                             // 30.11.2026 (S92): the rows the list drew last frame (its height)
    void list_probe(Loaded& L);
    // 06.11.2026 (player: "the viewport windows can be pulled out: one put on one screen, another maximized on another"): Pop
    // out - the free view (any 3D page) and the game's camera of Display's Script each in an OS window of its own, on any
    // screen; Back or closing that window brings the view into the studio (ui_view.cpp). place - pos and size given to the
    // window next frame; had - a place to come back to; maxed, mon - it was maximized, on that screen; max_wait - frames until
    // a window put on a free screen is maximized there; win - its SDL window
    // 07.11.2026 (player: "let me scale, expand this whole menu and any category of it; I cannot pick and page in a tiny
    // box"): Display's whole panel (kPopPanel) and each of its sections (kPopCat + kCat*) in a window of its own too - kept over
    // the studio (win_own); not on the page - hidden until it is. title - its window's name; begun - its window begun (cat_end
    // ends it); owned - the OS window made the studio's own
    enum { kPopFree = 0, kPopScene = 1, kPopPanel = 2, kPopCat = 3 };
    enum { kCatScript = 0, kCatCalc, kCatCut, kCatMarks, kCatPieces, kCatCams, kCatPoly, kCatEmis, kCatN };   // (S99) kCatCams: Edit Mesh's
                                                                                                                         // Cameras; (S140) kCatPoly, kCatEmis:
                                                                                                                         // Polygon texture, Emissive
    static constexpr int kPopTl = kPopCat + kCatN;      // 08.11.2026 (S22f): the Script's Timeline (a panel's kind)
    static constexpr int kPopN = kPopTl + 1;
    struct PopWin {
        bool on = false, place = false, drawn = false, had = false, maxed = false, begun = false;
        int max_wait = 0, mon = -1;
        Uint32 win = 0;
        void* owned = nullptr;
        float pos[2] = {0, 0}, size[2] = {0, 0};
        std::string title;
    };
    PopWin pop_[kPopN];
    int pop_req_ = 0;                                   // --pop free|scene|both (checks): out from the start
    std::string pop_probe_, pop_log_;                   // --pop-probe <dir> (with --shot): the windows' pictures and pop.txt
    void pop_toggle(int k, bool on);
    bool pop_begin(int k);                              // the view's own window begun, with the view's ids; pop_end after
    void pop_end();
    float pop_btn_w(int k) const;
    void pop_button(int k, float x, float y);           // Pop out / Back at x, y of the screen
    void pop_corner(int k);                             // the button at the top right of a window with nothing of the view
    void pop_note(float w, float h, bool scene);        // the studio's view area while the view is out
    void pop_frame_end();                               // a window out whose view this page does not draw
    void pop_top(int k);                                // 07.11.2026: a panel's window - its name and Back along its top
    // a section of Display: its header with Pop out at its right, or (out) a line with Show and Back there and its own window
    // begun; true - draw its body now, cat_end after it
    bool cat_begin(int c, const std::string& label, int flags);
    void cat_end(int c);
    // 15.12.2026 (S140): a texture editor's section (Polygon texture, Emissive) at the top of a room page's panel - cat_begin with Close
    // left of its Pop out, its body in a box of a list's height (its bottom edge drags; in its own window the rest of it). true - draw
    // the body (tool_end after it); front - just opened (open, the panel at its top); closed - Close clicked
    struct ToolBox { float x = 0, y = 0, w = 0, h = 0; };
    bool tool_begin(int c, const char* label, const char* key, bool front, bool& closed, ToolBox& box);
    void tool_end(int c, const char* key, const ToolBox& box);
    void panel_pop_button();                            // Pop out / Back of Display's whole panel (its first row)
    // where a list is drawn (list_h): 0 the studio's panel, 1 the panel in a window of its own, 2 a section in a window of its own
    int list_ctx_ = 0, list_ctx_was_ = 0;
    float list_h(const char* key, float want, float cap, float reserve = 0);   // the player's height (list_grip), else its rows to
    void list_grip(const char* key, float x, float y, float w, float h);       // cap - in a section's window the rest of it (S92:
                                                                               // there no edge of its own, its window's edge)
    void panel_grip(const char* key, float x, float y, float h, float pw, float lo, float hi);   // the panel's left edge
    // 30.11.2026 (S94, the player: "windows with lists must stretch... as I like"): the size the player dragged a window to kept in
    // settings.json ("ui" "win_w", "win_h"), given back each time it opens (win_keep before its Begin, win_kept after it); the tree's
    // width the same way ("panel_w" "tree"); drag_done - true once, as the mouse lets go of a drag that changed a or b; keep_on_screen
    // (in a form ImGui fits to what it holds, before its End) - a list in it dragged taller: the form up and left, still on the screen
    void win_keep(const char* key, ImVec2 def);
    void win_kept(const char* key);
    bool drag_done(const std::string& key, float a, float b);
    std::map<std::string, std::array<float, 3>> drag_seen_;   // the last a, b and 1 while the mouse drags it
    float tree_w();
    void tree_drawn();
    float tree_w_now_ = 0;
    void keep_on_screen();
    float grip_v0_ = 0, grip_m0_ = 0;                   // a grip's drag: the size and the mouse at its start
    float panel_w_now_ = 0;
    std::map<std::string, float> list_last_;            // --panel-probe: the heights the lists were drawn with
    // 30.11.2026 (S92, the player: "windows with lists must stretch... so the whole list shows"): a list in a section's window takes
    // the rest of it over what is under it - list_grip keeps the list's bottom edge, cat_end what is under it (next frame's list_h)
    std::map<std::string, float> list_y1_, list_below_;
    std::vector<std::string> list_win_;                 // the lists drawn in the section's window this frame
    std::map<std::string, std::array<float, 2>> grip_at_;   // --panel-probe: the middles of the grips last drawn
    std::string panel_probe_, panel_log_;               // --panel-probe <dir> (with --shot): wider, taller, out and back; shots
    int panel_probe_n_ = 0;
    void panel_probe();
    // 30.11.2026 (S94): --grow-probe <dir> (with --shot, --select STxx --item script): the Script page's events and lines taller and
    // back, a Music block's form (its room music list), the Cheats window's size kept, the tree wider and back, the All texts table
    // lower and back; grow_probe.txt and shots in <dir>
    std::string grow_probe_, grow_log_;
    int grow_probe_n_ = 0;
    void grow_probe();
    // 09.11.2026 (S29, player: "why can't I move the divider between the two views"): the gap between the game camera's view and
    // the free view - drag: the camera's view wider or narrower (its share of both, set_.ui "split" "scene"), double click: half
    void split_grip(float x, float y, float gap, float h, float w, float full, float lo);
    float split_w_now_ = -1, split_free_now_ = -1;      // the widths of the camera's view beside the free view, of it, last drawn
    std::string split_probe_, split_log_;               // --split-probe <dir> (with --shot, --select STxxx --item display): the gap
    int split_probe_n_ = 0;                             // dragged, the least width, a double click; shots and split_probe.txt
    void split_probe();
    // 09.11.2026 (S30, player: "I need to set this view not 4:3 but 16:9, 32:9 and so on"): the shape of the game camera's view
    // (ui_script_vm.cpp: the game's Screen shapes; Auto - the view's own, not narrower than 4:3), kept in the studio's settings
    int scene_shape() const;
    void scene_shape_put(int k);
    const char* scene_shape_name(int k) const;
    float scene_shape_aspect(int k, float w, float h) const;
    float scene_pic_[4] = {0, 0, 0, 0};                 // the camera's view last drawn: its picture's width and height, its box's
    // 06.11.2026: the room's own triangles, pieces at their places (no boxes, no enemies); (S38d) foreign - and the pieces of other
    // rooms and of picked polygons (Display draws them, no polygons of this room's mesh: group 0xFFFF)
    // (S52) whole: every piece of the script at each of its places - not the view's state, scene step or Dynamic (the bake and
    // the layers: the same whatever the view shows)
    std::vector<MTri> room_body_tris(Loaded& L, bool foreign = false, std::vector<uint8_t>* dyn = nullptr, bool whole = false);   // (S50) dyn: each triangle's piece kind_dynamic
    std::vector<MTri> room_view_tris(Loaded& L);        // the room as the game shows it (pieces at their places)
    // 10.11.2026 (S37h, player: "...in the other modes the room shows as I changed it in Display"): the room part of
    // room_view_tris as Display's Modern draws it (ui_rooms.cpp): what it leaves out goes (src in step), its moves for real, two -
    // each triangle's Two-sided of the marks (pick_fill takes it, room_mesh draws its back); view_bake_ off (--no-view-bake) - the
    // whole room as before
    // (S52: mv - each triangle's move in it, game mm: the game's depth step, View3D::TriFx::mv)
    void disp_view_compose(Loaded& L, std::vector<MTri>& out, std::vector<int>& src, std::vector<uint8_t>& two,
                           std::vector<std::array<float, 3>>* mv = nullptr);
    // 29.11.2026 (S91, ST504): the groups of the room's body (no piece of the script names them) the game does not draw at the
    // room's zero, as its md_body_put: gp -> why (ui_rooms.cpp R_BODY, R_BODY_GAME); a Never group is not in it (its own why).
    // The doc D, the groups of disp_open
    std::map<uint32_t, int> disp_body_out(Loaded& L, const json& D);
    bool view_bake_ = true;
    std::string bv_probe_, bv_log_;                     // --bake-view-probe <dir> (checks, S37h): another page's room against
    int bv_probe_n_ = 0;                                // Display's Modern of the same doc; bake_view_probe.txt and the view's shots
    void bv_probe();
    // 09.11.2026 (S36, the player: "some of the textures are two-sided in the game, the studio does not show it"): the room view
    // of room_view_tris with the backs the game's own view draws by the texture (twosided.h), a click finding them too
    void room_mesh(Loaded& L, bool keep_view);
    std::vector<View3D::TriFx> view_fx_;                // (S36) room_mesh's marks of the view's triangles
    std::vector<uint8_t> view_ts_;                      // (S36) their TS_* (twosided.h), for the panel and the checks
    TsCache ts_cache_;                                  // (S36) the windows read (room_mesh, the Display page)
    bool ts_probe_off_ = false;                         // (S36) the lights probe: the view as under a camera of the game
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.10): a click on what the room view draws. room_view_tris keeps its triangles ready for
    // a ray (pick_tris_: corner, two edges, picture, whose); mesh_pick - the nearest one the view shows under a pixel (faces the
    // view culls and transparent texels let the ray through, see-through ones only when nothing solid is behind)
    // (02.11.2026, 4.2 rest F12: part - as MTri's: 0 a triangle, 1 and 2 the halves of a quad)
    // (06.11.2026: two - its back drawn too, as the view draws it: View3D::TriFx; S36: 1 - always, 2 - by the game's texture
    // rule, not under a camera of the game)
    // (12.11.2026, S45: zb - View3D::TriFx::zback: behind by depth - at the same distance the other one is met first)
    // (S47: opq - Opaque, MTri::opq: its texels 0000 black - a click stops on them)
    // (S52: mv - View3D::TriFx::mv, the game's depth step of its move: room_mesh draws it so)
    struct PickTri { float a[3], e1[3], e2[3]; uint16_t tpage, clut, group; uint8_t uv[6], semi, kind, part; int owner; uint32_t rec; uint8_t two, zb, opq, one, late, shmv, comes; float mv[3]; };   // (S174) late: its piece is a later version of the room (pick_fill); (S176) shmv: its group moves in a room the game draws with this room's map; (S182) comes: the game moves it, shows it or takes it away while Regina is in the room (kind_in_play)
    struct MeshHit {
        bool ok = false;
        const DiscFile* f = nullptr;
        int tri = -1, kind = 0, owner = -1;   // kind: 0 the room, 1 a piece (owner: its lead), 2 an item's model, 3 an item's box
                                              // (owner: the item), 4 an enemy
        int mesh = -1, crop = -1;             // the room mesh and the texture of it there (part_crops of 10000 + mesh), -1 - none
        uint16_t tpage = 0, clut = 0, group = 0;
        uint32_t rec = 0;
        int u = 0, v = 0, front = 0, back = 0, semi_before = 0;   // the texel; hits on the ray drawn / culled; see-through nearer
        int clear = 0;                                            // nearer hits on a transparent texel (the ray went through)
        float dist = 0, p[3] = {0, 0, 0}, ms = 0;
        int fn = 0;                                               // 02.11.2026 (4.2 rest, F12): the face's corners on its page:
        uint8_t fuv[8] = {};                                      // 3 (a triangle) or 4 (a quad, around), u v each
        int fntri = 0;                                            // 02.11.2026 (b2b fixes): its triangles in the view (1 or 2),
        float ftri[18] = {};                                      // 3 corners x y z each
    };
    std::vector<PickTri> pick_tris_;
    unsigned pick_gen_ = 0;                                     // 02.11.2026 (4.2 rest, F11): pick_fill made them again
    const DiscFile* pick_f_ = nullptr;
    int pick_mesh_ = -1;
    std::string pick_shmv_;   // 21.12.2026 (S176): the rooms drawn with this room's map that some of its pieces move in (pick_fill)
    void pick_fill(Loaded& L, const std::vector<MTri>& tris, const std::vector<int>& src, size_t n_room, size_t n_box, const json& all,
                   const std::vector<View3D::TriFx>* fx = nullptr,     // fx: as set_mesh drew them (Display)
                   const std::vector<int>* enemy_of = nullptr);        // 08.11.2026: the enemy of each triangle after the boxes
    bool mesh_pick(Loaded& L, float sx, float sy, MeshHit& h, bool tex = true, const View3D* view = nullptr);   // view: v3d_ when none
    int geo_piece(Loaded& L, float sx, float sy);       // the piece (its lead in the list) the view shows there, -1 - none
    MeshHit tex_hit_;                                   // under the right click (here_menu: Texture here)
    void tex_here_open();                               // the room's texture grid, that texture marked and scrolled to
    // 01.11.2026 (batch1, review: Texture here was one way): the room editor it came from (its line in Script), for Back
    struct TexBack { Sel to; int part = -1, line = 0; };
    TexBack tex_back_;
    const DiscFile* tex_mark_f_ = nullptr;              // the grid's cell marked (Texture here): file, part, texture
    int tex_mark_part_ = -1, tex_mark_ = -1;
    bool tex_mark_scroll_ = false;
    // 02.11.2026 (4.2 rest, F12): the clicked face's area on that texture (its page's UV, 3 or 4 corners) outlined on the
    // texture page until the next jump or Back
    struct TexFace { const DiscFile* f = nullptr; int part = -1, crop = -1, n = 0; uint8_t uv[8] = {}; int ntri = 0; float tri[18] = {}; };
    TexFace tex_face_;
    // 02.11.2026 (4.2 rest, b2b fixes): that face's triangles outlined in the 3D view beside its page, yellow as there
    void tex_face_outline();
    // 02.11.2026 (4.2 rest, F11): the outlines of the hovered and picked pieces in the 3D view (made again when this changes:
    // hovered, picked, the group, pick_gen_, the view's gen); the view not in Pieces this frame - they go
    std::vector<int> outline_key_;
    bool outline_seen_ = false;
    void piece_outlines(Loaded& L, int hov);
    // checks: --outline-probe N - N pieces of the view picked (a group from 2), the mouse over another one's face (<shot>.outline.txt)
    int outline_probe_ = -1, outline_probe_step_ = 0, outline_probe_at_ = 0;
    float outline_probe_xy_[2] = {-1, -1};            // the mouse (screen) while hovering
    std::string outline_probe_log_;
    void outline_probe_view(Loaded& L, float img_x, float img_y, float w, float h);
    void outline_probe_feed();
    bool geo_press_ = false;                            // the left press in the Pieces view took nothing: a click picks by geometry
    bool pick_probe_ = false, pick_menu_ = false;       // --pick-at x,y[,zoom] / --pick-menu x,y (checks): the pick at a view pixel
    bool pick_alone_ = false;   // 02.11.2026 (4.2 rest, F12): --pick-alone x,y - then the texture marked alone (its cell clicked)
    float pick_probe_xy_[3] = {0, 0, 0};                // (zoom: wheel steps of the view after the pick - the camera kept?)
    bool pick_probe_run(Loaded& L, float w, float h);   // true - the right button's menu to open there (--pick-menu)
    // 06.10.2026 (player: "what I add is not seen in the view"): enemies (rest pose) and the common item box in the room view
    const Vram& room_vram(Loaded& L);                   // the room's video memory + CORE's (the game has both)
    const FileContent* side_content(const std::string& name);   // CORE.DAT / a room of a kind from elsewhere (not the LRU cache)
    std::string view_fk_sig_;                           // 06.10.2026: kinds of other rooms whose pictures the view holds now
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.14): kinds of other rooms in the view as the build gives them (FkDraw, Loaded::fk_draw)
    void fk_prepare(Loaded& L);                                    // made again when the room or its kinds change
    const FkDraw* fk_of(Loaded& L, const json& e);                 // an enemy's kind of another room (nullptr: none)
    std::string foreign_probe_;                                    // --foreign-probe ROOM[:actor],... (checks)
    void foreign_probe(Loaded& L);
    // 08.11.2026 (STUDIO_REVIEW_1101 item 25): a piece of another room (the library's still pieces) put here from the Pieces
    // view's right button menu, its picture on hover; one put here - deleted from the same menu
    void piece_other_menu(Loaded& L);
    bool piece_other_add(Loaded& L, const LibPiece& p, const float at[3]);   // a CREATE and "from" into sub 00; false - E.msg says why
    // 11.11.2026 (S38d): a piece of polygons of this room (by: group -> 't' / 'q' indices) where their middle stands (mv: their own
    // move), beside them along X unless in_place (dx: how far); its entry, -1 - why
    int piece_polys_add(Loaded& L, const std::map<uint32_t, std::vector<std::pair<char, int>>>& by, const float mv[3], bool in_place, int* dx,
                        std::string& why);
    bool piece_other_delete(Loaded& L, int i);                               // one put here (#N): its lines out of the script
    void piece_tip(const LibPiece& p);                                       // the hover's picture and words
    // 10.11.2026 (S36, player: "duplicate, replace and delete pieces of the scene"): g - the picked pieces (leads); act 'D'
    // Duplicate, 'R' Replace with, 'X' Delete: why not ("" - it can)
    std::string piece_why(Loaded& L, const std::vector<int>& g, char act);
    std::set<int> piece_slots_taken(Loaded& L, bool now = false);    // the build's model slots and the deleted pieces' (Restore)
    bool piece_dup(Loaded& L, const std::vector<int>& g);            // a copy of each 600 mm beside it (#N, a free slot), picked
    bool piece_replace(Loaded& L, const std::vector<int>& g, int src);   // their CREATEs take src's mesh (place, turn, slot stay)
    void piece_replace_menu(Loaded& L, const std::vector<int>& g);   // the room's other placed meshes, each one's picture on hover
    void piece_menu_items(Loaded& L, const std::vector<int>& g);     // Duplicate, Replace with, Delete of a menu
    void piece_actions_row(Loaded& L, const std::vector<int>& g);    // the same as buttons of the panel
    bool piece_del(Loaded& L, const std::vector<int>& g);            // the game's: a NOP, its bytes in the comment; a new one: out
    bool piece_restore(Loaded& L, int i);                            // a deleted one back
    bool pieces_revert_all(Loaded& L);                               // the game's pieces as in the game: place, turn, mesh, deleted
    View3D v3d_piece_;
    bool v3d_piece_ok_ = false, pv_close_ = false;      // pv_close_: --piece-probe closes the menu it opened
    std::string pv_id_;                                 // "ROOM GROUP" v3d_piece_ shows
    std::unique_ptr<FileContent> pv_c_;                 // its room (one at a time, not side_c_: the menu may go through every room)
    const DiscFile* pv_f_ = nullptr;
    std::string piece_probe_, piece_log_;               // --piece-probe <dir> (checks) with --select ST --item pieces
    int piece_probe_n_ = 0;
    void piece_probe();
    // 10.11.2026 (S37): Polygon texture (ui_polyuv.cpp; the player: "a polygon, when clicked, shows where it is and its UV unwrap,
    // so that I pick the texture I need and drag the unwrapped polygon over it... or just assign the texture picked") - the right
    // button's Polygon texture... on a polygon of the room mesh: it outlined in the view, the room's textures, its unwrap over one
    struct PolyWin {
        bool open = false, front = false;
        const DiscFile* f = nullptr;
        uint32_t rec = 0;                  // its record in the room block
        int n = 3, mesh = -1, kind = 0, owner = -1;   // corners; the room mesh; MeshHit's kind and owner
        uint16_t group = 0;
        std::string who;                   // "the room", the piece's or the item's title
        int drag = -1;                     // -1 none, -2 all of it, else a corner: in the row of their corners (S37k: the first
                                           // one's, then the next one's)
        float grab[2] = {0, 0};            // where the drag began (screen)
        std::vector<uint8_t> uv0;          // their corners then (the row)
        // 10.11.2026 (S37c, the player: "Fit, but no scale - the wheel, evenly"): the wheel scales the unwrap from where the
        // wheeling began (its corners then, the scale since), so a turn back brings the very corners back
        bool wheel_on = false;
        std::vector<uint8_t> wheel_uv0, wheel_last;
        // 12.11.2026 (S46, the player: "scale along one axis, X or Y - make it narrower"): the scale since then across (kx) and down
        // (ky); wheel_axis - what the wheel scales by itself (Scale's Wheel): 0 both ways, 1 across (X), 2 down (Y); X or Y held - that one
        float wheel_kx = 1, wheel_ky = 1;
        int wheel_axis = 0;
        float probe_sx = 0;                // (the --poly-probe) Scale's box X typed: this %
        // 12.11.2026 (S46, the player: "Ctrl and the wheel... the texture itself larger, still larger in this texture window"): the
        // zoom over all of it seen (Ctrl+wheel at the mouse; 1 - all of it), the texel at the view's middle (from the crop's corner),
        // the middle button's pan; the crop it is for (another texture - all of it again)
        float zoom = 1, at[2] = {0, 0};
        bool zoom_at = false, pan = false;  // zoom_at: a Ctrl+wheel - the texel zt under the screen point zm again, the next frame
        float zt[2] = {0, 0}, zm[2] = {0, 0};
        int zoom_crop[4] = {-1, -1, -1, -1};   // u0, v0, page, palette
        bool whole_now = false;            // Whole (and the --poly-probe as it)
        float view[3] = {0, 0, 1};         // the texture's corner on the screen, a texel's size (px), the last frame (the probe)
        float fit[2] = {0, 0};             // the room the layout gives the texture (px), the last frame (the probe's Maximize)
        // 11.11.2026 (S37t, the player: "some UV unwraps need turning... a way to turn them by any angle"): Angle (and Shift+wheel)
        // turns the unwrap from where the turning began (its corners then, the angle since), so 0 brings the very corners back
        bool turn_on = false;
        std::vector<uint8_t> turn_uv0, turn_last;
        float turn_deg = 0;
        float canvas[4] = {0, 0, 0, 0};    // the texture on the screen (x, y, w, h), the last frame (--poly-probe's wheel)
        float opq_rect[4] = {0, 0, 0, 0};  // (S47) Opaque's box on the screen (x0, y0, x1, y1), the last frame; 0 - not seen (the probe)
        // (S140) S37k's Maximize and the double click on its title: its section's Pop out now (a window of its own, tool_begin)
        float strip = 0.24f;               // the strip of textures: its share of the window's height (the splitter under it)
        // 10.11.2026 (S37k, the player: "I picked several polygons - let them all come into Polygon texture as one UV, a piece as
        // I picked it... move, scale and Fit them all at once as one polygon, so that they do not fall apart"): the polygons taken
        // with it (the right button's Add to Polygon texture, + Around) - one piece, laid out unfolded over their shared edges
        struct More {
            uint32_t rec = 0;
            int n = 3;
            uint16_t group = 0;
        };
        std::vector<More> more;
        std::string note;                  // + Around's result
        bool flip = false;                 // (the --poly-probe) its section's Pop out / Back (S140; was Maximize / Restore)
        // 11.11.2026 (S37m, the player: "I can pick polygons and it shows in this open editor... the polygons I picked join
        // together and are cut out"): on the Display page its piece is the view's pick (poly_pick_sync) - one pick for both
        bool none = false;                 // nothing picked: the window waits for a pick
        bool sync_on = false;              // the piece taken from the view's pick
        bool own = false;                  // (S185) opened on what the pick cannot have (an item's model): it stays till the pick changes
        std::set<PolyKey> sync_sel;        // the pick it was taken from
    };
    PolyWin poly_;
    std::vector<PolyUV> poly_shown_;            // the edits the room view was made with (poly_tick makes it again)
    const DiscFile* poly_shown_f_ = nullptr;
    double poly_view_t_ = 0;
    void poly_open();                           // from tex_hit_ (here_menu)
    void win_poly();
    void poly_tick();
    void poly_outline(float x0, float y0, float w, float h);   // view_3d: the polygon outlined over the image
    // 14.12.2026 (S129, the player: "pick a texture, draw on it a rectangle, or one with smoothed corners up to an oval, a 2D capsule;
    // all inside the shape lights the texture, as an emissive - the texture itself"): Emissive (ui_lights.cpp win_emis) - the room's
    // textures in a strip, the picked one large: a drag draws an area, its handles size it, a drag inside moves it; the room look's
    // TexGlow list (lights.json "emissive"), its Undo steps and Save as the look's numbers
    struct EmisWin {
        bool open = false, front = false;
        const DiscFile* f = nullptr;
        int part = -1, crop = -1;          // the texture: part_crops(part) and its place there
        int pick = -1;                     // the area picked: its place among the room's (look.glow)
        int drag = 0;                      // 0 none, 1 drawing a new one, 2 moving the picked one, 3..10 one of its handles
        float grab[2] = {0, 0};            // where the drag began (the page's texels)
        float rect0[4] = {0, 0, 0, 0};     // the picked one's box then
        bool added = false;                // the drag's new area is in the list
        float zoom = 1, at[2] = {0, 0};    // as Polygon texture's: the wheel zooms at the mouse, the middle button pans
        bool zoom_at = false, pan = false;
        float zt[2] = {0, 0}, zm[2] = {0, 0};
        int zoom_crop[4] = {-1, -1, -1, -1};
        float strip = 0.24f;               // the strip of textures: its share of the window's height
        float canvas[4] = {0, 0, 0, 0};    // the texture on the screen (x, y, w, h), the last frame (the probe)
        float view[3] = {0, 0, 1};         // the texture's corner on the screen, a texel's size (px), the last frame
        std::string note;                  // why nothing was added (the limits)
        bool autopick = false;             // (S137) opened, another texture clicked: its first area picked (its numbers at hand)
    };
    EmisWin emis_;
    std::vector<std::pair<int, int>> emis_crops(Loaded& L);             // the room's textures (part, crop), each once
    void emis_open(const DiscFile* f, int part, int crop);              // the window on that texture (-1: the first of the room's)
    void win_emis();
    bool emis_top_ = false;   // 22.12.2026 (S183): Emissive was opened after Polygon texture - it stands above it
    bool emis_set(Loaded& L, const std::vector<TexGlow>& g, const char* step);   // the room look's areas; false: nothing changed
    // 14.12.2026 (S137, the player: "pick right in the room the lamps that glow, the others not"); 22.12.2026 (S187): the polygons of
    // the room with their textures (all), those of them picked (the one pick, any page's); emis_picked - the picked ones, looked at anew
    // when the pick changes and once a second
    void emis_polys(Loaded& L, std::vector<GlowPolyTex>* all, std::vector<GlowPolyTex>* picked);
    const std::vector<GlowPolyTex>& emis_picked(Loaded& L);
    std::vector<GlowPolyTex> emis_pk_;
    const DiscFile* emis_pk_f_ = nullptr;
    unsigned emis_pk_gen_ = 0;
    double emis_pk_t_ = -10.0;
    bool poly_game(Loaded& L, uint32_t rec, int n, PolyUV& p);   // the record as the room's file has it
    PolyUV poly_now(Loaded& L, uint32_t rec, int n);              // with the edit, else the game's
    bool poly_set(Loaded& L, const PolyUV& p, const char* step);  // false: nothing changed
    bool poly_assign(Loaded& L, int crop);                        // that texture of the room on it, spread over it
    std::vector<PolyUV> poly_all(Loaded& L, bool game);           // (S37k) its piece: it, then the ones taken (game: the disc's)
    bool poly_set_all(Loaded& L, const std::vector<PolyUV>& g, const char* step);   // each of them; false: nothing changed
    int poly_grow(Loaded& L);                                      // + Around: the ones around like it taken in; how many
    int poly_member(const MeshHit& h) const;                       // 0 its first one, 1 taken, -1 not in it, -2 not of its model
    void poly_take();                                              // the right button's Add to / Remove from Polygon texture
    bool poly_focus();                                             // Show of a piece: the view to all of it; false: none drawn
    bool view_focus_polys();                                       // (S37z) F: the view close to the picked polygons; false: none
    bool poly_disp(const DiscFile* f) const;   // (S37m) the Display page's own view of f and its pick: the window's piece is that pick
    bool poly_room(const DiscFile* f) const;   // (S185) the same of Light sources and Camera collision
    void poly_pick_sync(Loaded& L);            // (S37m) the window's piece from the view's pick, once the pick changed
    void poly_pick_put();                      // (S37m) the window's piece into the view's pick (+ Around, Only the first)
    void polys_load(Loaded& L);
    bool polys_save(Loaded& L, const fs::path& dir);
    std::string poly_probe_, poly_log_;         // --poly-probe <dir> (checks)
    int poly_probe_n_ = 0;
    void poly_probe();
    std::map<std::string, std::unique_ptr<FileContent>> side_c_;
    int edit_sel_ = -1, edit_drag_ = -1;               // выбранная / перетаскиваемая запись (индекс в массиве правки)
    int edit_hov_ = -1;                                // 01.11.2026: the mark under the mouse as the lines show it (yellow)
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): more than one picked - every index of the group, edit_sel_ among them (the active
    // one: Arrange aligns to it); empty - edit_sel_ alone. A pick of one made anywhere (edit_sel_ set alone) ends the group
    // (group_check). Ctrl+click adds or takes one, Shift+drag in the view a box (box_*), Shift+click in the list a range,
    // Ctrl+A every shown one, Esc none
    std::vector<int> edit_group_;
    bool box_on_ = false, box_add_ = false;            // the box being drawn (S19: Ctrl+drag; Shift as it is let go: added)
    float box_from_[2] = {0, 0};                       // its corner at the press (view px)
    int group_press_ = -1;                             // a press on a picked mark of the group: let go unmoved - it alone picked
    int shift_press_ = -1, shift_prev_sel_ = -1;       // (08.11.2026, S19) a Shift press on a mark: let go unmoved - it in or out of
    std::vector<int> shift_prev_;                      // the picks as they were before that press (Display's Shift+click)
    char arrange_req_ = 0;                             // the panel's Arrange (done by the view): 'x', 'z', 'h' align, 'f' face, 's' spread
    void group_check(int n);                           // the group of a list of n records as it stays valid (else one or none)
    std::vector<int> picks(int n);                     // the picked indices of that list: the group, else edit_sel_ (none: empty)
    bool picked(int i) const;                          // i is picked (alone or in the group)
    void pick_set(std::vector<int> g, int active);     // the picks: two or more - a group (active among them), one - alone, none
    void group_panel(Loaded& L, int what, const std::vector<int>& g);   // the panel with 2+ picked: the fields all share, Arrange
    // the items of Arrange (menu: inside a menu already; else its button); active: the title of the one picked last (b2 fixes)
    void arrange_items(int what, bool menu, const std::string& active = std::string());
    std::string group_word(int what, int n);           // "3 enemies", "2 items", "4 pieces"
    // 02.11.2026 (b2 fixes, finding 18): the word of Delete for these picks, one for the Edit menu and the right-click menu -
    // "Remove" when all of them are the game's (they stay, Restore brings them back), else "Delete"
    const char* del_word(const json& arr, const std::vector<int>& g) const;
    // 01.11.2026 (review): the list's row under the mouse (its mark yellow in the view); the pick whose record the list keeps
    // open (open_pick_ in open_list_: another pick opens its own, closes the rest); the panel under the mouse (the keys of the
    // view work there too); the mark the menu was opened on (its actions first: act_req_ - 'F', 'E' End, 'D' Ctrl+D, 'X'
    // Delete); Ctrl+D's copy following the mouse until a click puts it (copy_follow_, made from copy_src_)
    int list_hov_ = -1, open_pick_ = -2, add_on_ = -1, copy_follow_ = -1, copy_src_ = -1;
    const void* open_list_ = nullptr;
    bool panel_hov_ = false;
    char act_req_ = 0;
    int edit_items_ = 0;                               // what the pick is among: 0 enemies, 1 items, 2 pieces
    const DiscFile* edit_file_ = nullptr;
    float add_at_[3] = {0, 0, 0};
    bool add_floor_ = false;                           // 01.11.2026: add_at_ is on the game's floor (copies take its height)
    // 01.11.2026: the menu Add here - its search, the recent picks (0 enemies "e:kind:key:look", 1 items "i:id"); add_why - why
    // the room takes no more of what (0 enemies, 1 items; "" - it does), the limits of the room (room_limits)
    char add_find_[64] = {};
    bool add_menu_req_ = false;                        // --add-menu, --add-find (checks, --shot): the menu open, its search typed
    bool add_menu_mark_ = false;                       // --add-menu-mark: as a right click on the picked mark
    std::string add_find_req_;
    std::vector<std::string> add_recent_[2];
    // 14.12.2026 (S133): queue - the one added is a dinosaur the creature queue takes (placement.h enemy_rec_queueable): over the
    // room's 10 actor slots it waits in the queue
    std::string add_why(Loaded& L, int what, bool now = false, std::string* brief = nullptr, bool queue = false);
    // 02.11.2026 (4.2.15): how many of n new records of what (0 enemies, 1 items) the room takes now; brief - the limit that
    // stops the rest (ui_limits.cpp). 14.12.2026 (S133): nq of the n are dinosaurs the creature queue takes
    int add_fit(Loaded& L, int what, int n, std::string* brief = nullptr, int nq = 0);
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): the room's limits as the build counts them with the edits (ui_limits.cpp) - the strip
    // along the bottom of a room editor's view, add_why
    struct RoomLimits {
        int actors = 0, tasks = 0, zones = 0, models = 0;   // of 10, 8, 28, 32
        int mem = 0;                                        // the room block as the build makes it, bytes (of 0x5D000)
        int free45 = -1, free7 = -1;                        // free death / taken flags in the game (-1: still being collected)
        std::string err, mem_err;                           // the build would stop with this
        int mem_base = 0, script_len = 0, script_cap = 0;   // the block before the script past its place; the script now, its place
        // 01.11.2026 (review UX7): who holds each actor slot 0..9 - a record of the enemies' panel (en: its index) and / or a line
        // of the scenario (key; a new enemy has none until saved), titled as the editors name it
        struct Holder { int slot = -1, en = -1; std::string key, title; };
        std::vector<Holder> holders;
        std::set<int> model_slots;                          // 08.11.2026 (item 25): the model slots taken (a new piece takes a free one)
        // 14.12.2026 (S133): the creature queue over the 10 slots (placement.h kQueueMax) - its records (queue) and their holders
        // in the order they come in; the new records without a slot of their own: the free slots 0..9 they find, the dinosaurs
        // the queue takes and the rest (PlacementCtx::q_*); qfixed - the queue's records that are not such new dinosaurs
        int queue = 0, qfree = 0, qdino = 0, qppl = 0, qfixed = 0;
        std::vector<Holder> qholders;
        int fit(int n, int nq, bool* queue_lim = nullptr) const;   // how many of n new enemies (nq dinosaurs of them) the room takes
    };
    void slot_pick(Loaded& L, const RoomLimits::Holder& h);   // the holder picked: in this editor when it shows it, else in its own
    bool scn_show_line(Loaded& L, const std::string& key);    // the Script view: the line of a key picked in its event (false: none)
    RoomLimits room_limits(Loaded& L, bool now = false);   // counted again once the room's edits changed (now: without waiting)
    int lim_gen_ = 0, lim_gen_seen_ = -1;                   // saves, builds, packages, folder: what flags_used reads from disk
    size_t lim_cheap_ = 0;                                  // the records' counts when last counted (the throttle lets a change through)
    double lim_t_ = -100;
    std::set<int> fu_disk_[2];                              // flags_used: the disk's (items, enemies) as of fu_gen_
    int fu_gen_[2] = {-1, -1};
    double fu_t_[2] = {-100, -100};
    RoomLimits lim_;
    const DiscFile* lim_f_ = nullptr;
    std::string lim_script_;
    json lim_en_, lim_it_;
    std::vector<std::string> lim_tx_;
    bool lim_fr_ = false;
    int lim_frame_ = -1000;
    void limits_strip(Loaded& L, int k, float x, float y, bool draw, float& x1, float& y1);   // k: the open list (K_ENEMIES...)
    bool edit_scroll_ = false;                         // панель: раскрыть и показать выбранную
    // 02.11.2026 (item 23, S1.1): the picked one's move / turn tool of the Enemies, Items and Pieces views (manip.h; until S1.1
    // gizmo_ and gz_*); manip_starts_ the group at a drag's start; manip_back_* the list (pieces: the script too) at a drag's
    // start, put back by Esc or a right press (F5; null: none). The steps of the corner of the view, for the room editors and
    // the scenario: snap_move_ mm, snap_turn_ of 4096 (0 - free)
    // 02.11.2026 (S1.2): the Script sheet's tool too (scenario_viewport)
    struct AppManip : Manip {
        std::shared_ptr<ManipProbe> probe;                          // --manip-probe running (below)
        explicit operator bool() const { return probe != nullptr; }   // ui_edit.cpp's and ui_probe_manip.cpp's `if (manip_)`
    };
    AppManip manip_;
    struct GizmoAlias {   // `!gizmo_` / `gizmo_ = 0` (ui_limits.cpp until s2_shell): the tool pressed / the press ended
        Manip* m;
        bool hold;        // scn_gz_: also a press the tool cancelled, until let go (its Esc picks nothing in the panel)
        explicit operator bool() const { return hold ? m->holds() : m->busy(); }
        GizmoAlias& operator=(int) { m->reset(); return *this; }
    } gizmo_{&manip_, false}, scn_gz_{&manip_, true};   // scn_gz_: scenario_panel's and ui_limits.cpp's `!scn_gz_` (no state since S1.2)
    std::vector<ManipMember> manip_starts_;
    json manip_back_;
    std::string manip_back_script_, manip_back_src_;
    const DiscFile* pieces_due_ = nullptr;   // (s1_fix, E4) the room whose script text waits for its piece drag to be let go
    ManipEnv manip_env(bool hovered, float img_x, float img_y);   // ui_view.cpp: the view, the floor, the steps, the keys' gate (F1)
    int snap_move_ = 10, snap_turn_ = 0;
    void snap_corner(float x, float y, float w);      // the drop-down at x, y (screen), w wide
    // 02.11.2026 (4.2.22): one position field for the whole studio (ui_pos.cpp) - metres, up positive; v the stored numbers (the
    // game's mm, Y down: converted at the field only, typed back - the same integers). axes: a letter a value - 'x', 'z', 'y' (a
    // height, shown up positive), 's' (a size); lo, hi - the stored range; tip - the first line of its tooltip. A drag goes by the
    // view's step (snap_move_) every 4 px, on its grid; a double click or Ctrl+click types. True - a value changed
    bool pos_field(const char* label, int* v, const char* axes, int lo = -32768, int hi = 32767, const char* tip = nullptr);
    unsigned pos_drag_id_ = 0;                         // the value being dragged (its ImGui id) and its stored number at the press
    int pos_drag_from_ = 0;
    // --units-probe (checks): the position field of the --item editor typed into by ImGui's own input, saved, compared with the
    // same integers set straight; every stored position through the field's text and back (<shot>.units.txt)
    int units_probe_ = 0, units_probe_at_ = 0;         // 1.. running, 100 done
    std::string units_probe_label_, units_probe_log_;  // the field it types into (as shown)
    int units_probe_n_ = 0, units_probe_k_ = 0, units_probe_rect_frame_ = -1;
    float units_probe_rect_[4][4] = {};                // where its values were drawn (the screen)
    std::vector<std::string> units_probe_type_;        // the texts typed, value by value
    void units_probe_tick();
    void units_probe_feed();                           // ImGui's input of it (input_probe)
    // 02.11.2026 (4.2 rest, b2b_wording, finding 13): a drag of a place field of the group panel (group_panel) - its ImGui id, the
    // records' stored mm at the press (record, mm), whether they shared the value (then on the grid; else each moved by the same
    // offset, grp_drag_off_ mm as shown, up positive)
    unsigned grp_drag_id_ = 0;
    std::vector<std::pair<int, int>> grp_drag_from_;
    bool grp_drag_same_ = false;
    int grp_drag_off_ = 0;
    // --group-drag-probe (checks): 3 enemies of the --select room picked, the view's step 100 mm; X of the group panel dragged by
    // ImGui's own mouse (their X differ: each by the same offset), then the height (shared: on the grid); each drag one step of
    // the history; undone twice, redone twice (<shot>.grpdrag.txt)
    int grp_probe_ = 0, grp_probe_at_ = 0, grp_probe_rect_frame_ = -1;   // 1.. running, 100 done
    float grp_probe_rect_[2][4] = {};                  // where X and the height of the group panel were drawn (the screen)
    int grp_probe_axis_ = 0;                           // the field dragged now (0 X, 1 the height) and how far (px)
    float grp_probe_dx_ = 0;
    std::string grp_probe_log_;
    void grp_probe_tick();
    void grp_probe_feed();                             // ImGui's mouse of it (input_probe)
    // 02.11.2026 (item 23, S1.0): --manip-probe <kind> (checks, ui_probe_manip.cpp) - every handle of the view's manipulator of the
    // first enemy, item, piece, group (two enemies), actor, lamp, zone or zone corner of the --select room hovered and dragged by
    // ImGui's own mouse; Q / E, Ctrl + wheel, Esc and a right press in a drag; after each gesture its mm, turn, unsaved, the
    // history's size and newest step, undone before the next one (<shot>.manip.txt). The views hand over what they show (read only)
    std::string manip_arg_;
    int manip_step_ = 0;                               // 1 running, 98 the mouse away, 100 done
    void manip_probe_tick();
    void manip_probe_feed();                           // ImGui's mouse and keys of it (input_probe)
    void manip_seen_edit(bool hovered, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1, int hot, bool gz_ok, const float so[2],
                         const float tip[3][2], const std::vector<ImVec2>& ring, float len_mm, bool can_turn, int turn);
    void manip_seen_scn(bool hovered, float img_x, float img_y, const ImVec2& r0, const ImVec2& r1, int hot, bool gz_ok, const float so[2],
                        const float tip[3][2], const std::vector<ImVec2>& ring, float len_mm, bool can_turn, bool q_ok, const float qs[4][2],
                        const float qc[2], const std::vector<std::array<float, 2>>& psc);
    // 02.11.2026 (S1.3): the views of their own handles (cameras, collision, a door's arrival): each handle as {id, x, y} (image
    // px), what is hot and held as the probe numbers them, the ring (image px) and its middle (so: nullptr - none)
    void manip_seen_own(bool hovered, float img_x, float img_y, float vw, float vh, int hot, int mode, const std::vector<std::array<float, 3>>& pts,
                        const std::vector<ImVec2>& ring, const float* so);
    // 01.11.2026: marks of the enemies by role (0 enemy, 1 person, 2 scene), as the last placement_refresh found them
    std::vector<int> edit_roles_;
    bool edit_roles_lib_ = false;                      // found with the catalog (without it: by the record alone)
    int enemy_role(Loaded& L, const json& e);
    void view_file(const FileContent& c);
    void view_table(const FileContent& c);
    json table_;   // таблица для K_EXE_* и K_ROSTER
    void win_errors();
    // 10.10.2026: mod packages (ui_packs.cpp) - on, off, order, the one the studio works in, a new one
    PackSet packs_;
    bool show_packs_ = false;
    std::string packs_msg_;
    std::string packs_sig_;                     // (S187e) the mods as packs_rescan read them (mods_sig), looked at again once a second
    Uint32 packs_look_ = 0;
    void win_mods();                            // 22.12.2026 (S187): Mods - was the Mod menu, Mod packages and My mod
    void packs_rescan();
    void packs_order_changed();
    // 08.11.2026 (review item 24, pack_merge.h): rooms that two or more packages change, merged by records into mods\_merged -
    // what goes together (packs_rescan), the job that builds it (the button; after Convert all and a change of the packages
    // while the merged package is there and on); merge_pending_: asked while another job ran
    MergePlan merge_plan_;
    bool job_is_merge_ = false, merge_pending_ = false;
    std::vector<fs::path> convert_pending_;    // 22.12.2026 (S182): folders whose build was asked while another job ran: once that job ends (the first Save of a new mod with Merged rooms on was never built)
    void start_merge();
    std::string packs_probe_, packs_log_;   // --packs-probe <dir> (with --mods): the window, Merge rooms, the window again
    int packs_probe_n_ = 0;
    void packs_probe();
    fs::path work_root() const;            // where Convert all and the room editors write: mods or the package (S124: or the mode)
    fs::path work_pack() const;            // (S182) the same with no game mode: the package, else mods
    std::string work_label() const;        // "mods" / "mods: <package>" / "mode: <title>"
    // 13.12.2026 (S124, game modes - WORKS\WORK_2026-12-13_MODES\MODES_SPEC.md; the player: "so that through the studio I could
    // use all of the studio's functions to make a new mode"): the mode the studio works in is its work folder (work_root) - every
    // editor writes into it, its bakes go into it (bakes_in_mod), the views show the game as it is in the mode (packs.cpp
    // mods_layers). A file of a room the mode has not got is read from the layers under it (room_file), and that is the room "as
    // in the game" for its editors (room_under_file): the mode keeps only what it changes. ui_modes.cpp
    fs::path modes_root();                 // his studio: DevMod\modes beside his mods; a public one: mods (a mode is a package there)
    bool mode_on() const { return !mode_dir_.empty(); }
    fs::path mode_dir_;                    // the mode worked in (set_.mode whose mod.json has the block); "" - the game
    ModeInfo mode_;                        // its block
    std::vector<fs::path> mode_under_rooms_;   // the rooms folders of the layers under it, the top one first
    void mode_apply();                     // set_.mode -> mode_dir_, mode_, the layers' view, the build's layers under the mode
    void mode_set(const fs::path& dir);    // work in this mode ("" - the game): the rooms read again, the mode's rooms built
    fs::path room_file(const DiscFile& f, const char* name) const;        // the room's file the game reads: the work folder's; in a mode the first under it
    fs::path room_under_file(const DiscFile& f, const char* name) const;  // in a mode: the room's file in the layers under it ("" none)
    std::vector<fs::path> room_dirs(const DiscFile& f) const;             // the room's folders: the work folder's, in a mode the ones under it after
    void room_patch_copy(const DiscFile& f, const fs::path& to) const;    // the room's .json and .txt as the game has them into to (a copy's build)
    std::string room_patch_key(const DiscFile& f) const;                  // what of the room's files such a build reads
    bool show_modes_ = false;              // the Game modes window
    int modes_sel_ = -1;
    std::vector<std::pair<fs::path, ModeInfo>> modes_list_;
    ModeInfo modes_edit_;
    std::string modes_msg_, modes_new_title_;
    int modes_new_base_ = 1;               // New mode's base: 1 Normal, 0 Easy
    bool modes_new_open_ = false;
    // 14.12.2026 (S131, the player: "can a game mode be deleted? such a function is needed"): Game modes' Delete... - asked first
    // (modes_del_dir_ the mode; _ask_ opens the question at the window's level, _open_ while it is open); modes_delete - the mode's
    // folder into the Recycle Bin, whole (his: modes\<id>; a public studio's: its package in mods), the studio working in it back to
    // the game first; a folder that is not a mode of the list, or a job running - nothing deleted. false: why in msg
    fs::path modes_del_dir_;
    bool modes_del_ask_ = false, modes_del_open_ = false;
    bool modes_delete(const fs::path& dir, std::string& msg);
    void modes_scan();
    void modes_window();
    void mode_new_place(const std::string& title, std::string& id, fs::path& dir);   // a new mode's free id and folder
    bool mode_make(const std::string& title, bool normal, std::string& msg);         // New mode: made, then worked in
    // 13.12.2026 (S128, MODES_SPEC 0.6 and 2; the game's answer to S124: "a mode with rooms or texts writes disc (usa11 now), else
    // the game shows it on any version of the disc, and a DAT of USA v1.1 lies on another disc"): a mode with a built file of the
    // disc (a room's DAT, the program's texts other\SLUS_009.22...) gets the version of the studio's disc in its "disc" - USA v1.1:
    // usa11 (the one the studio can name); another disc: not written, said in note. After a build in the mode and Game modes' Save
    std::string mode_disc_file(const fs::path& dir);                              // its first file of the disc ("rooms\ST10D.DAT"), "" none
    bool mode_disc_set(const fs::path& dir, ModeInfo& m, std::string& note);      // true: usa11 added to m.disc
    std::string mode_disc_after_build();                                          // the mode worked in after its build: its block, what was done
    bool modes_save(fs::path dir, ModeInfo& e, std::string& msg);                 // Game modes' Save of the block picked (dir a copy: mode_dir_ changes)
    int modes_probe_n_ = 0;
    // (S124, MODES_SPEC 3, 9; S2, S4) the mode's start - start.json: the room, where in it, the bag, the weapons and the flags of
    // Test in game state that are set - and its NEW GAME in the test's game (DC_TEST_MODE alone). 13.12.2026 (S126, MODES_SPEC 3:
    // the game goes into the room only with "at"): the place and the door's scene always written (scene 0: a place clicked);
    // mode_start_from_state - Test in game state's Write into the mode's start: a start with its place keeps it, one without (none
    // yet: the room open; an old file) enters its room through a door that leads into it; no door - false, why in msg (write
    // false: msg - what a click would do)
    bool mode_start_write(const std::string& room, const int* at, int scene, std::string& msg);
    bool mode_start_get(std::string& room, int* at, bool& has_at, int* scene = nullptr);   // what the start has now (false: none)
    bool mode_start_from_state(const DiscFile* open, std::string& msg, bool write);
    void mode_start_clear();
    std::string mode_start_note();         // "ST106 at (1200, 0, -300), bag 3, weapons 2, flags 1" / "" none
    void mode_new_game();
    std::string modes_probe_;              // --modes-probe <log> (with --shot): the game modes' check (ui_modes.cpp)
    void modes_probe();
    // 07.12.2026 (S108): the folders of mods the textures and the 3D view take pictures from, the first that has one wins - the
    // package worked in, then the game's layers turned over: the other packages that are on (Texture Packs among them), then the
    // own files of mods (ui_packs.cpp). Looked at again only when something changed: tl_at_ = 0 (Mod packages, an HD import, the
    // window taken again - had_focus_) or another mods, base or work folder (tl_key_)
    std::vector<fs::path> tex_layers();
    std::vector<fs::path> tex_layers_;
    int tl_at_ = 0;
    std::string tl_key_;
    bool had_focus_ = false;   // the studio's window had the keyboard in the frame before (frame())
    // 01.11.2026 (item 21): the Cheats window (ui_cheats.cpp) - the player's cheats in the game's dc_cheats.cfg (cheats.h);
    // player settings, not a mod: not in the undo history
    CheatsFile cheats_;
    bool show_cheats_ = false, cheats_init_ = false, cheats_pend_ = false;   // pend: a change not written yet
    bool cheats_focus_ = false;                // its window has the focus: Ctrl+Z there is no room's (not in the history)
    // 01.11.2026 (item 21 review): the editors' keys (Ctrl+Z / Y / C / X / V / D) - not while the Cheats window has the focus
    bool editor_keys() const { return !(show_cheats_ && cheats_focus_); }
    struct CheatStep { std::vector<std::pair<int, float>> was; double t = 0; };   // ... its own Ctrl+Z: the values before a change
    std::vector<CheatStep> cheats_undo_;
    bool cheats_batch_ = false, cheats_undoing_ = false;   // batch: Reset all is one step
    double cheats_poll_at_ = -1, cheats_write_at_ = -100;
    bool cheats_mode_ = false;                 // 13.12.2026 (S124): the window writes the game mode's mode.cfg (worked in one), not the game's file
    int cheats_writes_ = 0;                    // files written (checks)
    std::string cheats_err_;                   // the last write that failed: why
    std::string cheats_game_arg_;              // --cheats-game <folder> (checks): taken for the game's folder; never the player's game
    int cheats_open_mask_ = -1;                // --cheats-groups <bits> (checks): the groups open (bit 5: More)
    int cheats_probe_ = 0;                     // --cheats-probe: 1 running, 2 done (report <shot>.cheats.txt)
    int cheats_drawn_[CHEAT_COUNT] = {};       // checks: the rows drawn this frame - bits: 1 drawn, 2 "not yet" (caps), 4 overridden
    fs::path cheats_candidate() const;         // the folder Test in game takes for the game's (mods_root().parent_path())
    void cheats_sync(bool now);                // the game, its file and caps found again; read again when their date changed
    void cheats_set(int i, float v, bool snap);   // what a control does: the value into its range, written by the tick
    void cheats_row_set(int i, float v, bool snap);   // 14.12.2026 (S131): a row's control, as the game's row - its end's key with it
    void cheats_write_tick(double now, bool held);   // a change written at once; a slider held: at most 4 times a second
    void cheats_flush();                       // a change not written yet: now
    void cheats_reset_all();
    void cheats_undo();                        // 01.11.2026 (item 21 review): Ctrl+Z in the window - the last change back
    void cheats_button(bool same_line = true); // the top bar's Cheats, next to Edit (and the start screen's)
    void win_cheats();
    void cheats_probe_tick();
    // 12.11.2026 (S41, the player: "a preset of settings, cheats - for the game"): the Preset row of the Cheats window - the
    // cheats, the game's settings (dc_user.cfg) and its controls saved under a name, loaded back in one step (cheats.h CheatPreset)
    // (13.12.2026, S126: in Cheats' This mode a preset's cheats and settings go into the mode's mode.cfg - never the controls nor
    // the settings all modes share; Save there takes the mode's)
    fs::path presets_dir() const;              // %APPDATA%\DinoCrisisME_Studio\presets; --presets-probe: its own
    fs::path presets_at_;                      // (S126) --modes-probe: its presets' folder (his %APPDATA% never written)
    std::vector<std::string> presets_;         // the names in the folder (read when the list opens, after a change)
    bool presets_read_ = false;
    std::string preset_sel_;                   // the one picked in the list
    char preset_name_[61] = {};                // Save...: the name typed
    bool preset_save_parts_[3] = {true, true, false};   // Save...: Cheats, Settings, Controls
    bool preset_load_parts_[3] = {true, true, true};    // Load...: of what the preset holds
    CheatPreset preset_peek_;                  // Load...: the preset as read when its window opened
    bool preset_peek_ok_ = false;
    std::string preset_peek_err_;
    double preset_run_at_ = -1;                // Load...: the game looked for twice a second
    bool preset_running_ = false;
    std::string preset_msg_;                   // what the last Save / Load / Delete did, or why not
    bool preset_msg_bad_ = false;
    int preset_popup_ = 0;                     // checks: 1 Save..., 2 Load..., 3 Delete... opened, 9 closed
    void presets_refresh();
    bool preset_save(const std::string& name, int parts, std::string& msg);
    bool preset_load(const std::string& name, int parts, std::string& msg);   // what it replaces: the preset kPresetBefore
    bool preset_delete(const std::string& name, std::string& msg);            // its file to the Recycle Bin
    void presets_row();                        // under the top row: the list, Load..., Save..., Delete..., Folder
    std::string pr_probe_, pr_log_;            // --presets-probe <dir> (checks; with --cheats-game <a test game folder>)
    int pr_probe_step_ = 0, pr_probe_wait_ = 0, pr_probe_fail_ = 0;
    void presets_probe();
    // 10.10.2026: Test in game (ui_test.cpp) - the game from the newest quicksave, through a door into the picked room
    std::map<std::string, DoorIn> door_in_;   // room stem -> a door that leads into it (all rooms, built in a thread)
    std::map<std::string, std::vector<DoorIn>> door_ins_;   // (S143) room stem -> every door that leads into it (once each, the disc's order)
    std::mutex door_in_mu_;
    std::atomic<bool> door_in_ready_{false};
    std::unique_ptr<std::thread> door_in_job_;
    void door_in_start();
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): the doors as the game reads the rooms (a built room of mods over the disc's);
    // door_in_stale - the game's rooms changed (a build, the packages, the mods folder): the map is made again, a scan running
    // then is thrown away (door_in_gen_, under door_in_mu_)
    void door_in_stale();
    int door_in_gen_ = 0;
    std::atomic<bool> door_in_busy_{false};
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.11): doors (ui_doors.cpp). The door line of the Script view - where it leads by the
    // room's name, the arrival picked by a click in that room: door_pick_ shows that room until the click (or Esc), then the
    // door's room and line again (map: the room map). door_set - the line `key` of room f leads to `to` (0xSRR), at x, y, z
    // and facing of 4096 (nullptr - kept); one step of the history (false: why)
    bool door_inspector(Loaded& L, ScriptAtom& a);   // true - changed (the panel commits)
    // 08.11.2026 (S21, audit D8): the Doors and Zones panel (ui_doors.cpp) - a room's doors or zones in a list as the Script view
    // says them, the picked one's inspector under it. dz_key_ - its line's key (scn_key) in room dz_room_; dz_hov_ - the one under
    // the mouse (the list or the view); dz_drawn_ - what the view's lines show (a hash); dz_scroll_ - the list to the picked one
    std::string dz_key_, dz_room_, dz_hov_;
    uint64_t dz_drawn_ = 0;
    bool dz_scroll_ = false, dz_press_ = false;
    bool dz_rows(Loaded& L, bool doors, std::vector<int>& out);       // the lines' atoms (false: the script is not read)
    void dz_panel(Loaded& L);
    void dz_refresh(Loaded& L, bool doors, bool force);                // the view's lines (force: drawn again)
    bool dz_viewport(Loaded& L, bool hov, float x0, float y0, float vw, float vh);   // a click on a zone picks it; (S37c) the picked
                                                                                       // one's area over the view, its corners and middle dragged
    // 10.11.2026 (S37c): the picked zone's tool - its line's bytes at a drag's start (atom dz_back_at_), the line the tool is on (another:
    // the press ends); dz_look_ - F or the panel's Look at it: the view onto the zone. --zone-probe <dir>: the area drawn, a corner and the
    // middle dragged, a drag beside it turns the view, Undo (zone_probe.txt and frames)
    Bytes dz_back_;
    int dz_back_at_ = -1;
    std::string dz_tool_key_, zone_probe_, zone_log_;
    bool dz_look_ = false, dz_area_drawn_ = false;
    int zone_probe_n_ = 0;
    void zone_probe(Loaded& L, float x0, float y0, float vw, float vh);
    std::vector<std::string> dz_under(Loaded& L, bool doors, float sx, float sy,   // the lines whose zone is at the view's point
                                      std::vector<int>* at = nullptr);              // (at: their atoms, S22a)
    std::string dz_probe_, dz_log_;   // --dz-probe <dir> (checks, S21)
    int dz_probe_n_ = 0;
    void dz_probe();
    bool door_set(const DiscFile* f, const std::string& key, int to, const int* at, std::string& why);
    const DiscFile* room_file(int code) const;       // the disc's room of 0xSRR (nullptr - none)
    std::string room_label(int code) const;          // a room by its code: "ST102" (b2b fixes: no name read yet)
    // 02.11.2026 (4.2 rest, F16): the same name of a room for every list and label (the map, Test in game, Add here, the doors)
    std::string room_label(const DiscFile& f) const;          // a room file: "ST102" (another file: its name)
    std::string room_label(const std::string& stem) const;    // by the file's name ("ST10A"); not a room of the disc - as it is
    // --names-probe (checks): what this part names - rooms (the map's boxes, Test in game, Add here from another room), the pieces'
    // line (the first piece picked as by a click), the flags of bank 11, the item zones' models, the Russian Script view's labels
    // and subroutines: <shot>.names.txt. --hover-test: ImGui's mouse over Test in game for the shot (its tooltip shown)
    int names_probe_ = 0;
    bool hover_test_ = false;
    float test_btn_[4] = {0, 0, 0, 0};          // Test in game's rect, this frame
    std::string test_tip_, piece_line_, piece_tip_;   // as drawn (the probe reads them)
    void names_probe_tick();
    void names_hover_feed();
    struct DoorPick {
        bool on = false, placed = false, held = false, map = false, old_on = false;
        const DiscFile* from = nullptr, * to = nullptr;
        std::string key, why;
        float at[3] = {0, 0, 0}, old[4] = {0, 0, 0, 0};
        int turn = 0;   // of 4096
        int zone = -1;  // 01.11.2026 (batch1): the door's zone number (its name in the pick's bar)
        bool bar_press = false;   // the press was on the pick's bar (OK, Cancel)
        // (s1_fix, ux4) the point as the floor press found it (Esc or a right press in the aim's drag: back); spent - that
        // press's left button, until let go
        float back_at[3] = {0, 0, 0};
        int back_turn = 0;
        bool back_placed = false, spent = false;
        bool doors = false;   // 08.11.2026 (S21): picked from a room's Doors list - back to it
    };
    DoorPick door_pick_;
    char door_find_[64] = {};
    // 01.11.2026 (batch1, review: a door led elsewhere kept the arrival of the old room): door_arrival_guess - the arrival of a door
    // led to `to` (0xSRR) from a door that arrives there already, into b (the 48 bytes); the room that door is in ("" - none known).
    // door_unpicked_: "<room> <key>" -> the line's bytes after that and the room the arrival came from - said (the panel, the map)
    // while the line still has those bytes (a pick, a typed arrival or Undo end it)
    struct DoorUnpicked { std::vector<uint8_t> b; std::string from; };
    std::map<std::string, DoorUnpicked> door_unpicked_;
    std::string door_arrival_guess(Loaded& L, const std::string& key, int to, uint8_t* b);
    void door_pick_begin(const DiscFile* from, const std::string& key, const DiscFile* to, bool map);
    bool door_pick_place(const FileContent& c, float sx, float sy);   // the arrival at a pixel of the view (false: not the floor)
    // (02.11.2026, 4.2 rest F13: top - the top row's free middle, x from and to (screen): the bar goes there when it fits)
    bool door_pick_view(const FileContent& c, bool hov, float x0, float y0, float w, float h, const float* top = nullptr);   // true - the mouse is the pick's
    void door_pick_end(bool apply);
    // the room map (a page of the tree): the doors of every room - read in a thread (the work folder's script.txt, else the
    // disc's room), the rooms in memory as they are now (map_live_: the script text they were read from)
    static constexpr const char* kPageMap = "page:map";
    std::map<std::string, std::vector<MapDoor>> map_doors_, map_job_doors_;
    std::map<std::string, std::pair<std::string, std::vector<MapDoor>>> map_live_;
    std::mutex map_mu_;
    std::unique_ptr<std::thread> map_job_;
    std::atomic<bool> map_busy_{false}, map_ready_{false};   // map_ready_: a scan's result waits to be taken
    bool map_want_ = false, map_have_ = false;
    int map_gen_ = 0;
    float map_zoom_ = 0, map_off_[2] = {0, 0};               // zoom 0 - fit the page (09.11.2026, S27: pixels a mm of the map)
    std::string map_drag_room_, map_drag_key_, map_press_, map_msg_;
    bool map_msg_bad_ = false;
    bool map_msg_drop_ = false;   // (S95) a click came: the message goes as the mouse lets go (the map under it does not move up a line)
    int map_drag_to_ = -1;
    const DiscFile* map_ask_from_ = nullptr, * map_ask_to_ = nullptr;   // the door just led elsewhere: its arrival next?
    std::string map_ask_key_;
    void map_scan_start();
    const std::vector<MapDoor>& map_room_doors(const DiscFile& f);
    void view_room_map();
    // 09.11.2026 (S27, player: "not a table with arrows - a map of the game: the rooms' pictures by their coordinates, one room's
    // exit on the next one's entrance"; ui_map.cpp): the floor plans of the scan, the rooms put by their doors (a stage a block),
    // the keypads on it (09.11.2026, S33: no pictures from above - the plates as the game draws them; the 3D levels instead)
    std::map<std::string, MapGeo> map_geo_, map_job_geo_;
    std::vector<MapRoom> map_rooms_;
    // 09.11.2026 (S27b): the game's map as the scan read it (none: the disc's SLUS_009.22 is not USA v1.1's - map_game_why_),
    // what each room is put on its plate by; the page's blocks - the floors of the game's map, the stages 7 to 9, the rooms not
    // on it (x0, y0, x1, y1 map units; tip: what is in it)
    std::vector<GamePlate> map_plates_, map_job_plates_;
    std::map<std::string, MapCalRoom> map_cal_, map_job_cal_;
    std::string map_game_why_, map_job_game_why_;
    struct MapBlock { std::string name, tip; float box[4] = {0, 0, 0, 0}, sx = 0, sy = 0; std::vector<int> plates; };   // sx, sy: as MapRoom's
    std::vector<MapBlock> map_blocks_;
    int map_layout_gen_ = -1, map_aside_ = 0;
    bool map_kp_want_ = false;                                // the map is drawn: its keypads want the index of the game
    void map_layout();
    int map_room_at(float mx, float my, std::vector<int>* all = nullptr) const;   // the room under a point of the map (-1 none); all:
                                                                                  // (S95) every room whose place holds the point
    void map_fit(float x0, float y0, float x1, float y1, float w, float h);
    // 30.11.2026 (S95, the player: "I can't open ST510" - its plate and ST50B's are the same, a click on it took ST50B): the rooms'
    // names as the last frame drew them on the 2D map (the room, its rectangle on the screen, drawn as it fits; the frame, the
    // layout and the view - the canvas, zoom and place - they were drawn in): a click on a name opens its room, a door's head let
    // go on it leads there. The names the mouse brought up (the rooms under it whose names do not fit) stay while the mouse is on a
    // name (no name moves under it) or in their box (the names and the point they came up at): the way from a small plate to its
    // names. Second review: the mouse 0.3 s on no name over a plate whose room is not among them - they go (map_names_other_t_:
    // since when); the names that fit are put first (a name brought up never moves them), on one of them the rooms under the
    // mouse come up too (a small room under a big one's name)
    struct MapName { int room = -1; float r[4] = {0, 0, 0, 0}; bool fit = false; };
    std::vector<MapName> map_names_;
    std::vector<int> map_names_up_;
    float map_names_box_[4] = {0, 0, -1, -1}, map_names_view_[5] = {0, 0, 0, 0, 0};
    int map_names_frame_ = -1, map_names_gen_ = -1;
    double map_names_other_t_ = -1;
    int map_hov_ = -1, map_hov_frame_ = -1;                   // the room under the mouse the last map frame found (--map-drop)
    int map_name_at(float x, float y, bool* fit = nullptr) const;   // the room of a name drawn at a point of the screen (-1 none)
    int map_probe_t0_ = -1;
    // 09.11.2026 (S33, the player: "two maps - 2D as the game shows it, without the pictures, and 3D full: the levels, the rooms
    // joined", ui_level.cpp): the page in 3D - the block asked (built in a thread, one at a time), the level shown, its view,
    // what is under the mouse, flying in it (as in the room view); Ceilings: what is high over a room's floors shown too
    bool map_3d_ = false, map_lv_ceil_ = false;
    int map_lv_want_ = -1, map_lv_building_ = -1;           // the block asked, the block the thread builds
    unsigned long long map_lv_building_sig_ = 0;
    View3D map_v3d_;
    std::unique_ptr<std::thread> map_lv_job_;
    std::atomic<bool> map_lv_busy_{false}, map_lv_cancel_{false};
    std::atomic<int> map_lv_n_{0}, map_lv_total_{0};
    std::mutex map_lv_mu_;
    std::unique_ptr<LevelOut> map_lv_done_;
    LevelOut map_lv_;
    std::vector<int> map_lv_shown_;                           // the view's triangles: their places in map_lv_.tris
    int map_lv_hov_ = -1, map_lv_hov_frame_ = -1, map_lv_rmb_ = 0;
    float map_lv_hov_xy_[2] = {-1, -1}, map_lv_fly_speed_ = 1;
    bool map_lv_fly_ = false, map_lv_fly_used_ = false;
    int map_lv_press_ = -2;                                   // the room a press began on (-1 none, -2 no press)
    // 09.11.2026 (S35, the player: "let me move these rooms, put them together into one map: only the move, a turn by 90 too,
    // the step in units - 1, 2, 4, 8, 16"): the rooms picked, the handle held (0 X, 1 up, 2 Z, 3 the floor's square) or under
    // the mouse, the handles on the screen (the middle, the ends of X, up, Z: the probe's too), the step (game units), the places
    // as the view's triangles have them, undo and redo, the hold's start (the mouse, the arrow on the screen, mm a pixel, the
    // floor's point)
    struct LevelPlaces {
        std::vector<int> q;
        std::vector<std::array<float, 3>> t;
    };
    std::vector<int> map_lv_sel_, map_lv_grp_;
    int map_lv_grab_ = -1, map_lv_hot_ = -1, map_lv_step_ = 100;
    bool map_lv_gz_on_ = false;
    float map_lv_gz_[4][2] = {}, map_lv_gz_c_[3] = {}, map_lv_gz_len_ = 0;
    LevelPlaces map_lv_applied_, map_lv_grab0_;
    std::vector<LevelPlaces> map_lv_undo_, map_lv_redo_;
    float map_lv_grab_m_[2] = {}, map_lv_grab_dir_[2] = {}, map_lv_grab_mpp_ = 0, map_lv_grab_g_[3] = {}, map_lv_grab_d_[3] = {};
    void map_level_tick();                                    // a build started, its result taken
    void map_level_reset();                                   // the thread stopped, the level gone (another image, exit)
    void map_level_set(bool keep_view);                       // the view's triangles (Ceilings on or off)
    void map_level_lines();                                   // the doors' joins, the room under the mouse
    void map_level_fit(int how);                              // 0 as it looks, 1 from above, 2 from aside
    unsigned long long map_level_sig(int block);              // what a block's level is built from now
    void view_room_map_3d(float x0, float y0, float w, float h);
    void map_level_place(int r);                              // (S35) a room's name and floors where it is now
    void map_level_show();                                    // the view where the rooms are now (a turn: map_level_set)
    LevelPlaces map_level_places() const;
    void map_level_put(const LevelPlaces& p);
    void map_level_commit(const LevelPlaces& before);         // a change done: a step of undo, the places kept
    bool map_level_pivot(float c[3]) const;                   // the middle of the rooms picked (their floors), the floors' height
    void map_level_turn(int dir);                             // +1 a quarter left (from above), -1 right, about their middle
    void map_level_nudge(float dx, float dy, float dz);
    void map_level_undo(bool redo);
    bool map_level_keys() const;                              // the level shown has Ctrl+Z (edit_history leaves it)
    fs::path map_layout_file() const;                         // where the places are kept (none: a check run with no probe)
    void map_layout_save(bool places = true);                // false: the step only
    void map_layout_load();                                   // the places kept for this block, onto the level just built
    void map_level_back();                                    // the rooms picked back where the build put them
    void map_level_bar(float bar_x1);                         // the page's row in 3D: the step, the turns, back
    // the probe's mouse and keys, one a frame (kind 0 the mouse there, 1 the left button, 2 a key, 3 a frame of nothing)
    struct MapProbeEv { int kind = 3; float x = 0, y = 0; int key = 0; bool down = false; };
    std::vector<MapProbeEv> map_probe_ev_;
    float map_probe_f_[8] = {};
    std::vector<int> map_probe_hid_;                          // (S95) the rooms no click on their plate opens
    // (S95, second review) the rooms whose place a click finds only under names that fit (a block fitted): the block, the room, a
    // point of its place on the screen; the sub-steps of steps 97 and 98; a wait by the clock (the probe's frames are not 60 a second)
    struct MapProbeCov { int block = -1, room = -1; float x = 0, y = 0; };
    std::vector<MapProbeCov> map_probe_cov_;
    int map_probe_sub_ = 0;
    double map_probe_until_ = 0;
    float map_canvas_[4] = {0, 0, 0, 0};                      // the map's canvas on the screen (x, y, w, h) of the last frame
    // --map-probe <dir> (checks): the map read and drawn, its pictures, the doors where they join, the keypads; shots and map_probe.txt
    std::string map_probe_, map_probe_log_;
    int map_probe_step_ = 0, map_probe_wait_ = 0, map_probe_fail_ = 0, map_kp_drawn_ = 0;
    void map_probe();
    // checks: --door-probe <room> (the first door of the --select room leads there, its arrival picked at a pixel of that room's
    // floor, undo / redo, saved; <shot>.door.txt), --door-pick-hold <room> (the pick left open for the shot), --room-map
    std::string door_probe_to_;
    bool door_probe_hold_ = false, room_map_req_ = false;
    int door_probe_step_ = 0, door_probe_at_ = 0;
    std::vector<std::string> door_probe_log_;
    Bytes door_probe_b_[3];
    std::string door_probe_key_;
    const DiscFile* door_probe_src_ = nullptr;
    // --map-drop FROM,TO (checks): the head of FROM's first door dragged onto TO by the mouse of ImGui (input_probe), the popup
    // that follows left open for the shot; <shot>.map.txt. 30.11.2026 (S95): the first door that does not lead to TO already;
    // second review: held over TO till the room under the mouse is TO 0.4 s running (TO's name drawn and the mouse not on TO: on to
    // that name), as a modder reads the tooltip before letting go
    std::string map_drop_req_, map_drop_key_;
    int map_drop_t0_ = -1;
    int map_drop_name_ = -1;   // (S95) TO
    int map_drop_up_ = -1, map_drop_ok_ = 0, map_drop_moves_ = 0, map_drop_mv_f_ = -1;   // the let go's frame; frames TO under the
                                                                                       // mouse; moves on to its name; a move's start
    double map_drop_hold_t_ = -1, map_drop_ok_t_ = 0;   // the hold's start; since when TO is under the mouse
    float map_drop_pts_[4] = {0, 0, 0, 0};
    void map_drop_probe();
    void door_probe_tick();
    // 02.11.2026 (4.2 batch1 F14): the key items the other doors lock with, how many doors each (the room map's scan, the rooms in
    // memory as they are now); map_take - a scan's result, once it is there. --door-lock (checks): the first door line of the
    // --select room shown, its Lock list opened by a click of ImGui's input, its rows in order: <shot>.doorlock.txt
    std::map<int, int> door_keys_used(const DiscFile* f, const std::string& key);
    void map_take();
    int door_lock_probe_ = 0, door_lock_at_ = 0, door_lock_rect_frame_ = -1;
    float door_lock_rect_[4] = {};
    std::vector<std::string> door_lock_rows_;           // the Lock list's rows as drawn (the probe's frame)
    void door_lock_tick();
    void door_lock_feed();
    const DiscFile* test_room() const;     // the picked room (nullptr - not a room)
    bool do_test_ = false;                 // --test-in-game (checks)
    // 01.11.2026: a test asked - its room taken then (the pick may change while it is built); here: Regina at the point (her
    // feet, game mm) facing at[3] (4096), no door. It waits for its build (test_after_build_), through a door for the map too
    struct TestReq { const DiscFile* f = nullptr; bool here = false; int at[4] = {0, 0, 0, 0}; bool newgame = false; };   // (S124) newgame: the game mode's NEW GAME
    TestReq test_req_;
    void test_ask(const TestReq& r);       // the changes saved (and built), then the game
    void test_run(const TestReq& r);       // the game now
    void test_launch(const DiscFile* f, const DoorIn& at, const std::string& said);
    // 08.11.2026 (S20, audit D1: "Create New Mod - make your own mod apart, name it, and everything goes there; the first save
    // with no mod - show that the mod needs a name"): Create New Mod (S66: in the Mod menu; it was a button of the top bar while the studio wrote into mods itself), and
    // the first line of the mods menu; a save then (Save, Ctrl+S, Rebuild mod, Test in game, Save and quit) asks the name first
    // (ui_packs.cpp)
    enum ModAfter { MOD_NONE, MOD_SAVE, MOD_REBUILD, MOD_TEST, MOD_QUIT, MOD_IMAGE, MOD_REPLACE };   // what waits for the box
    bool mod_open_ = false;                // the box opens this frame
    bool mod_skip_ = false;                // Save without a mod pressed: not asked again until the studio is closed
    int mod_after_ = MOD_NONE;
    int mod_later_ = MOD_NONE;                                  // (S182) Test and Replace after a new mod was named: once the running job ends
    TestReq mod_test_;                     // MOD_TEST: the test asked
    std::string mod_image_, mod_msg_;      // MOD_IMAGE: the image to open once saved; what the box says (an error)
    char mod_name_[128] = {0};
    bool mod_changes();                    // a change a save writes into the mod (a room's display goes to RoomBake: not one)
    bool mod_ask(int after, const TestReq& tr = TestReq());   // true: the box asks the name, the save waits for it
    void mod_new();                        // Create New Mod: the box, nothing waiting
    void mod_popup();
    void mod_run(int after);               // what waited, once the box is answered
    std::string mod_probe_, mod_log_;      // --mod-probe <dir> (checks; with --all-texts and --mods <an empty folder>)
    int mod_probe_n_ = 0, mod_probe_press_ = 0;
    void mod_probe();
    void test_here(const DiscFile* f, const float* p);   // Test in game from here, facing the way the view looks
    void here_menu(const DiscFile* f, const float* p, bool on_floor);   // the end of a room view's right button menu: the game, the ME camera
    std::string test_qs_note(const DiscFile* f);   // 08.11.2026 (audit): the quicksave Test in game starts from, or why none (its tooltip)
    // 11.11.2026 (S37n, the player: "the player sets which game to start, where the source folder is, where the mods folder is -
    // more obvious, more logical than now"; "make a quicksave, and from it into any room"): Game and folders (ui_test.cpp) - the
    // disc image, the game Test in game starts (DinoCrisisME.exe or the dev's .bat), its quicksave, the mods folder, the source
    // folder, a row each; the test starts from any quicksave of that game (the picked one, else the newest), into any room
    fs::path test_game() const;            // the chosen game, else DinoCrisisME.exe next to the mods folder (empty - neither)
    std::string test_game_why();           // why the test cannot start it, or no mods folder for it to read ("" - it can)
    // 15.11.2026 (S67, the audit's B10: Display, Bake lights and Bake collision write into RoomBake, which only the dev game
    // reads, and the studio said nothing of it): does the game of Game and folders read the studio's RoomBake folder - 0 yes,
    // 1 no game chosen, 2 the studio has no RoomBake folder, 3 the game reads another folder (or none); tip - why, in words.
    // And the line of a page: 0 Display, 1 Light sources (the new light of Test in game too), 2 Collision
    int game_bake_state(std::string* tip = nullptr);
    void game_reads_line(int page);
    // 13.12.2026 (S127, GitHub issue 39: Rebuild mod "put no textures into textures\" - the studio's mods folder was
    // <game>\mods\HD, the game reads packages only right in <game>\mods): does the game of Game and folders read the studio's
    // mods folder (ui_test.cpp). st: 0 it does; 1 packages it does not read - deeper than its mods folder (Move puts them right
    // into it); 2 it reads another folder; 3 no game beside the folder. Looked at again every 5 s. game_mods_dir: the folder the
    // game reads (DC_MODS_DIR of the studio or of its .bat - named - else mods beside it); game_reads_dir: does it read that folder
    // of the mod (itself, or a package right in it); mods_pick: the folder Choose... takes for the one picked; mods_set: the studio
    // on another mods folder; mods_read_move: Move (or Work in it) of Game and folders
    struct ModsRead {
        int st = 0;
        bool reads = true;               // the game reads what the studio saves into (the mods folder, or the package worked in)
        bool inside = false;             // the studio's mods folder lies inside the game's
        bool self = false;               // st 1: the studio's mods folder is a package itself, deeper than the game's mods folder
        bool fix = false;                // Move (st 1), or Work in it (st 2, inside): one click in Game and folders
        fs::path game_mods;              // the folder the game reads (empty: no game known)
        std::vector<fs::path> deep;      // st 1: the packages it does not read, to go right into game_mods
        std::string line, tip, say;      // a short line (menus, status), why and what to do (tooltips), the report's line
    };
    const ModsRead& mods_read();
    fs::path game_mods_dir(bool* named = nullptr) const;
    bool game_reads_dir(const fs::path& w);
    std::string mods_pick(const std::string& picked, std::string& work);
    void mods_set(const std::string& dir, const std::string& work);
    void mods_read_move();
    ModsRead mods_read_;
    std::string mods_read_key_;
    double mods_read_at_ = -10;
    std::string mr_probe_;               // --mods-read-probe <log> (checks, with --shot)
    int mr_probe_n_ = 0;
    void mods_read_probe();
    std::string test_no_qs();              // no quicksave of the game yet: what to do
    bool choose_game();
    void folders_open();                   // the window, in front
    void win_folders();
    bool show_folders_ = false, folders_front_ = false;
    std::string test_dry_;                 // --test-dry <file> (checks): what would start the game written there, nothing started
    bool game_arg_ = false;                // --game given (the probe wants a game of its own)
    bool test_here_on_ = false;            // --test-here x,y,z,rot (checks)
    float test_here_arg_[4] = {0, 0, 0, 0};
    // 09.11.2026 (S26, D9: "the state for Test in game - the stage, the bag, the flags: do it"): the arrow by Test in game opens
    // the window of the state the test starts with (ui_tstate.cpp) - the quicksave of the room's stage, the bag, the weapons,
    // flags set or cleared; all of it only in the copy the game starts from (data\studio_test.dcss). Kept in settings.json (ui.test)
    struct TsSave { fs::path path; std::string rel; int room = -1, stage = -1; fs::file_time_type t{}; };   // rel: from the game's folder
    struct TestState {
        std::string save;                              // 11.11.2026 (S37n): the picked quicksave (rel); "" - the newest, of any stage
        bool bag_on = false, weap_on = false;
        std::vector<std::pair<int, int>> bag;          // the cells: item, count
        int weap = 0;                                  // the weapons' bits 1..10
        std::map<int, int> flags;                      // bank * 1000 + bit -> 0 / 1
        bool light = false;                            // 12.11.2026 (S40): New light - DC_LIGHTS_JSON=1, DC_ROOM_RELIGHT=1 to the game
    };
    TestState ts_;
    bool ts_loaded_ = false, show_tstate_ = false;
    std::vector<TsSave> ts_saves_;                     // the game's quicksaves (data\quicksaves, data, its folder), the newest first
    fs::path ts_saves_of_;
    double ts_saves_at_ = -10;
    Bytes ts_ram_;                                     // the file of the quicksave shown, up to the end of its RAM
    fs::path ts_ram_of_;
    fs::file_time_type ts_ram_t_{};
    char ts_flag_q_[64] = {0};
    int ts_skipped_ = 0;                               // flags of the state the last copy had no bank for
    void ts_load();                                    // ts_ from set_.ui["test"] (once)
    void ts_store();                                   // into it, and settings.json
    void ts_scan(bool now = false);                    // ts_saves_ (read again at most once a second)
    const TsSave* test_save(bool* chosen = nullptr);   // the one the test starts from: the picked one, else the newest (nullptr - none)
    std::string ts_save_label(const TsSave& s);        // "quicksave3.dcss (ST10D, 11.11 10:22)"
    const uint8_t* ts_ram(const fs::path& p);          // the RAM of that quicksave (nullptr - not read)
    std::string ts_apply(Bytes& b, int* skipped = nullptr);   // the state into a quicksave's bytes: "" - done, else why not
    std::string ts_summary();                          // what the state changes ("" - nothing: the quicksave as it is)
    void ts_clear_qs();                                // (S40) As in the quicksave: all - the bag, the weapons, the flags; the pick, New light stay
    std::string test_from_note(const DiscFile* f);     // the quicksave and the state, or why none (the tooltips)
    bool test_prepare(const DiscFile* f, fs::path& copy, std::string& err);   // the copy the game starts from, with the state
    std::vector<int> ts_flag_hits(const std::string& q, size_t most);
    void win_tstate();
    std::string ts_probe_, ts_log_;                    // --tstate-probe <dir> (checks)
    int ts_probe_step_ = 0, ts_probe_wait_ = 0, ts_probe_fail_ = 0, ts_probe_hand_ = 0, ts_probe_keys_[2] = {-1, -1};
    fs::path ts_probe_src_;
    std::string ts_probe_game_;                        // (S37n) its --game, put back after the steps without one
    void ts_probe();
    // 21.11.2026: the section Interface (ui_iface.cpp, iface_map.h), stage 1 - the inventory's map screen: its key in sel_folder_
    // (an element - "page:ui:map/<id>"), the tree's root, the page, its title
    static constexpr const char* kPageIfaceMap = "page:ui:map";
    static constexpr const char* kPageIfaceIcons = "page:ui:icons";   // 16.12.2026 (S150): the items' icons (an icon - ".../<id>")
    std::shared_ptr<struct IfaceView> iface_;
    void tree_iface();
    void view_iface_map();
    void view_iface_icons();                // (S150) the items' icons
    void iface_flush();                       // 22.12.2026 (S187): the map's pictures painted in a colour, into the mod once the mouse is up
    void iface_unpaint(const std::string& set);   // the game's pictures of the set again ("" - of every set painted)
    std::string iface_page_of(const std::string& id) const;   // (S150) the page of a picture: page:ui:icons/<id> or page:ui:map/<id>
    bool iface_is_icon(const std::string& id) const;           // (S150) an item icon (its files: textures\ui\icons)
    std::string iface_title();
    // 15.12.2026 (S140, the audit 15.12 O4): its map pictures in the header's Replace... and Revert (ui_replace.cpp kind 9); their
    // Export PNG into source\textures\ui\map, as every Export of the studio
    std::string iface_pic_picked() const;   // the map picture or (S150) the icon picked ("" - none)
    fs::path iface_pic_file(const fs::path& root, const std::string& id, int* w = nullptr, int* h = nullptr) const;
    bool iface_game_pixels(const std::string& id, int& w, int& h, std::vector<uint32_t>& px);
    void iface_reread();                    // the work folder's pictures read again (a Replace or a Revert wrote them)
    fs::path iface_export_dir() const;      // source\textures\ui\map
    // 25.12.2026 (S192, the player: "a separate section in the studio, our editor of the faces there"): the section Faces (ui_faces.cpp) -
    // the faces the mod moves, each with its picture and the contours over it. Its keys in sel_folder_: the page of them all, a face -
    // "page:faces/<id>:<costume>"
    static constexpr const char* kPageFaces = "page:faces";
    std::shared_ptr<struct FacesView> faces_;
    ExportReq faces_req_;                    // the face's texture (Export selected)
    void faces_start();                      // the faces of this disc: read on a thread the first time the section is opened
    void faces_stop();                       // another image, the end
    bool faces_reading() const;
    bool faces_page() const;                 // the section's page is shown
    int faces_cur() const;                   // the face shown, -1 - none
    Sel faces_sel() const;                   // its texture as the grid picks one: Replace..., a PNG dropped on the window
    void faces_show(const std::string& id, int costume);
    std::string faces_title();
    const ExportReq* faces_req();
    void faces_poll(bool now);               // the face files of mods read again when they changed
    void faces_taken(const std::string& id); // a face file dropped on the window went into the mod
    void faces_mark();                       // a change of contours begins ... faces_done: it is a step of the one history
    void faces_done(const std::string& what, const std::string& merge = std::string());
    uint64_t faces_top(bool redo, std::string* what = nullptr) const;   // the number of the step Undo / Redo would take (0 - none)
    void faces_step(bool undo);
    void faces_drop_redo();
    void faces_rows(std::vector<HistRow>& out) const;
    bool faces_can(EditCan& c) const;
    int faces_unsaved(std::string* names = nullptr) const;
    int faces_save(std::string& bad);        // into characters\<model>\face_<id>.json of the work folder: how many
    void faces_bake();                       // (S196) the button Bake: the same, and the face alive at once
    const TexPic* faces_mod_pic(int i, int* budget, std::string* path);
    void tree_faces();
    void view_faces();
    void view_faces_all();
    void view_face(int i);
    // 31.10.2026: All texts (ui_texts.cpp) - every text of the game on one page (rooms, the program), the editor of the picked
    // one, Export CSV / Import CSV, Save to mods (texts.json of the rooms and of the program, then Convert all)
    static constexpr const char* kPageTexts = "page:texts";   // its key in sel_folder_ (the tree node)
    static constexpr const char* kPageTexLib = "page:textures";   // (S142) All textures
    std::vector<TextRow> tx_rows_;             // rooms by name, then the program
    std::vector<std::string> tx_saved_;        // the text of each row as the work folder holds it
    // 16.11.2026 (S71, the audit's B14: a room's texts had two editors - its own sheet and All texts with the room's filter, and
    // the Room tab opened now one, now the other): All texts is the one editor. A room in memory with texts changed and not
    // saved (a message's form of its Script) owns them: its rows here show and change the room's own texts (texts_live_sync)
    std::vector<char> tx_live_on_;             // the row is its room's now
    std::vector<std::string> tx_live_last_;    // its text when both sides were looked at last
    int tx_live_n_ = 0;                        // such rows
    std::vector<const DiscFile*> tx_live_flush_;   // the rooms whose texts this page changed: a step of their history once settled
    void texts_live_sync();
    void texts_live_probe();                   // (checks) DCME_PROBE_TEXTS_LIVE in a --shot run
    std::vector<TextRow> tx_job_rows_;         // the rooms, read in the thread
    std::mutex tx_mu_;
    std::unique_ptr<std::thread> tx_job_;
    std::atomic<bool> tx_ready_{false};
    std::atomic<int> tx_done_{0}, tx_total_{0};
    bool tx_loaded_ = false, tx_changed_only_ = false, tx_codes_ = false;
    std::vector<uint8_t> tx_kind_;             // (S148) each row's kind (ui_texts.cpp TXK_*): from its game's text and its place
    int tx_kind_sel_ = -1;                     // (S148) the kind the page shows (-1: all)
    fs::path tx_work_;                         // the folder the texts were read from
    int tx_pick_ = -1;                         // the picked row
    bool tx_scroll_ = false;                   // show the picked row in the table
    std::string tx_msg_;
    char tx_flt_[128] = {0};
    TextsImport tx_import_;                    // the last Import CSV (rows not taken)
    std::string tx_import_req_;                // --texts-import <csv> (checks): read once the texts are there
    std::string tx_pick_req_;                  // --texts-pick <id> (checks)
    bool start_texts_ = false;                 // --all-texts: the page open
    // 01.11.2026: All texts' steps of the one history (ui_history.cpp): the rows changed, their texts before and after
    struct TextStep { std::vector<int> rows; std::vector<std::string> before, after; std::string what; uint64_t serial = 0; };
    std::vector<TextStep> tx_undo_, tx_redo_;
    std::vector<std::string> tx_hist_now_;     // the texts as last recorded (empty: not read yet)
    std::string tx_hist_next_;                 // the name of the next step (Import CSV)
    double tx_hist_t_ = -1;
    bool tx_hist_page_ = false;                // the page was shown the frame before
    void texts_history(bool force);            // the page's settled change - a step (force: settled or not)
    void texts_step(bool undo);                // Undo / Redo of the page's newest / oldest undone step
    void texts_start();
    void texts_reset();                        // another image: read again
    bool texts_ready();                        // the rows are there (false - still reading)
    void texts_reload();                       // the texts.json of the work folder again
    // 22.12.2026 (S182): the folder worked in read again under the rows changed here and not saved (they stay; every other row is
    // the folder's), and texts_fresh - whichever of the two it takes
    void texts_rebase();
    void texts_fresh();
    void texts_broken_line(const std::vector<std::string>& broken);
    const std::vector<fs::path>* texts_under() const;   // a game mode: the rooms folders of the layers under it (none: nullptr)
    bool texts_dirty() const;
    void view_all_texts();
    bool texts_save(bool build = true);        // 01.11.2026: false - not saved; build - then Convert all
    void texts_import(const std::string& path);
    void reload_room_texts(Loaded& L);         // a room editor's texts: the game's, then its texts.json (ui_edit.cpp)
    // 02.11.2026 (4.2 rest, b2b_wording, finding 24): All texts with the row of id ("ST300/25") picked and in sight (ui_texts.cpp);
    // the Script view's button for it - text ti of the room (texts.json numbering), off while the room's texts are not saved
    // (All texts shows the saved ones) (ui_scenario.cpp)
    void texts_jump(const std::string& id);
    void texts_find(const std::string& s);     // 08.11.2026 (audit): All texts with this filter (Codes: the note that tells a code)
    void texts_room(const DiscFile* f);        // 08.11.2026 (S22e, D8): All texts with this room's texts only (the Room tab's Texts)
    int texts_with(const std::string& s);      // the texts that hold s (-1: still read)
    bool texts_jump_button(Loaded& L, int ti);   // true: clicked (the page changes)
    // 02.11.2026 (4.2 rest, b2b fixes): where Edit in All texts came from - the script view, its event and line - for the page's
    // "< Back to" (Alt+Left; dropped when the page is left); the row it went to stays in view under any filter until a filter changes
    struct TxBack { Sel to; int ev = -1; std::string line; };
    TxBack tx_back_;
    int tx_focus_ = -1;
    std::string tx_room_;                      // 08.11.2026 (S22e): the room All texts shows alone (empty: every text)
    int tx_vis_n_ = 0;                         // the rows it showed last (checks)
    // checks: --text-line N - the --select room's Script view with the first line that shows room text N picked (its form
    // open); --text-jump-probe - its Edit in All texts clicked by ImGui's own mouse, the row picked there (<shot>.textjump.txt)
    int txj_text_ = -1, txj_probe_ = 0, txj_at_ = 0, txj_rect_frame_ = -1;   // txj_probe_: 1.. running, 100 done
    bool txj_click_ = false;
    // 02.11.2026 (4.2 rest, b2b fixes): --text-jump-back - the same with a filter that hides the row set first, then All texts'
    // Alt+Left (ImGui's own keys): the Script view, its event and line as they were
    bool txj_back_ = false;
    int txj_ev_ = -1;
    std::string txj_line_;
    float txj_rect_[4] = {};                   // where the button was drawn (the screen)
    std::string txj_log_;
    void txj_tick();
    void txj_feed();                           // ImGui's mouse of it (input_probe)
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.18): the program's tables edited (ui_tables.cpp) - Items and Door scenes of SLUS_009.22,
    // Dinosaurs of the stage of STn.BIN. Rows in the build's keys (placement.cpp apply_exe, apply_roster): the game's, as the work
    // folder's json makes them (saved), now, and as last recorded (hist); each settled change is a step of the one history
    struct TabState {
        Kind k = K_NONE;
        std::string file;                      // "SLUS_009.22", "ST1.BIN"
        int stage = 0;                         // the roster's stage (1..9)
        json game, saved, now, hist;           // arrays of rows (objects)
        std::vector<uint32_t> voff;            // the roster's variants: their offsets in the overlay
        std::vector<char> empty;               // the roster: the game's record is empty (shown with More columns)
        fs::path work;                         // the folder `saved` was read from
        std::string err, msg;                  // err: its json does not read (Save puts the file aside as .bak)
        double hist_t = -1;
        std::string hist_next;                 // the name of the next step (Reset to game)
    };
    std::map<std::string, TabState> tabs_;     // "items", "door_scenes", "roster:ST1"
    struct TabStep { std::string tab, what; std::vector<int> rows; std::vector<json> before, after; uint64_t serial = 0; };
    std::vector<TabStep> tab_undo_, tab_redo_;
    bool tab_more_ = false, tab_changed_only_ = false;   // More columns, Changed only
    char tab_flt_[96] = {0};
    char tab_find_[64] = {0};                  // the search of an open list (texts, rooms, files)
    std::string tab_scroll_key_;               // the table and row to bring in sight (Undo, --table-cell)
    int tab_scroll_row_ = -1;
    std::string tab_focus_key_;                // 02.11.2026 (4.2.18 rest, b2b_tables): the row Undo, Redo or History went to: marked,
    int tab_focus_row_ = -1;                   // in view under any filter until a filter changes
    bool tab_focus_lit_ = false;               // 02.11.2026 (b2b fixes): its mark, off at the next click in the rows (it stays in view)
    int tab_focus_seen_ = -1;                  // checks: the marked row this frame (-1 not drawn, 0 out of the view, 1 in it)
    float tab_focus_y_[3] = {0, 0, 0};         // checks: its top, the table's top and bottom on the screen
    std::string tab_cell_req_;                 // --table-cell ROW,KEY,VALUE (checks): one cell of the picked table changed
    bool tab_save_req_ = false;                // --table-save (checks, 08.11.2026): the picked table saved, without the build
    int tab_probe_ = 0, tab_probe_at_ = 0;     // --table-edit-probe: 1.. running, 100 done (<shot>.tables.txt)
    std::string tab_probe_log_;
    std::vector<std::string> tab_probe_names_;
    int tab_merge_probe_ = 0, tab_merge_at_ = 0;   // 02.11.2026 (4.2.18 rest): --table-merge-probe, 100 done (<shot>.merge.txt)
    std::string tab_merge_log_;
    int tab_hist_probe_ = 0, tab_hist_at_ = 0;     // 02.11.2026 (4.2.18 rest): --table-hist-probe, 100 done (<shot>.tabhist.txt)
    std::string tab_hist_log_;
    std::vector<uint64_t> tab_hist_serials_;
    std::string tab_key_of_sel() const;        // the picked table's key ("" - not an editable table)
    TabState* tab_get(const std::string& key); // read once (nullptr - not available)
    void tab_read_saved(TabState& t);          // `saved` from the work folder's json
    std::string tab_title(const std::string& key) const;
    void tables_view();
    void tables_history(bool force);           // a settled change of a table - a step (force: settled or not)
    void tables_step(bool undo);
    void tables_show(const std::string& key, int row);
    // 22.12.2026 (S187, the audit 4.8): an item's card at the right of tables - Items: its picture, its icon, its texts, the rooms
    // with it - each the way there; item_show - the way back from All textures and Item icons
    int tab_item_ = -1;
    void item_card(int id, int icon, int name_text, int about_text);
    void item_show(int id);
    std::map<int, std::pair<const DiscFile*, int>> item_pics_;   // an item's picture: its file, its place in it
    std::string item_pics_of_;                                   // the image they were read from
    unsigned iface_icon_tex(int n, int* w, int* h);              // the icon n of the inventory's lists (the mod's while Mods shows them)
    int tables_unsaved(std::string* names = nullptr) const;
    bool tables_dirty() const { return tables_unsaved() > 0; }
    bool tab_unsaved(const std::string& key) const;
    bool table_save(TabState& t, const std::string& key);   // its json into the work folder (false: t.msg says why)
    void tab_reverted(const std::string& key, bool had);    // 09.11.2026 (S24): as in the game, its file gone from mods (had - it had one)
    void tables_reset();                       // another image
    void tables_work_changed();                // another package: saved read again, a table without changes follows it
    void tables_probe_tick();
    void tables_merge_probe_tick();            // 02.11.2026 (4.2.18 rest): --table-merge-probe
    void tables_hist_probe_tick();             // 02.11.2026 (4.2.18 rest): --table-hist-probe
    void status_bar();
    bool choose_base();
    bool choose_mods();
    void start_export(const DiscFile* only);
    void start_convert(const fs::path& dir = fs::path());   // dir: that folder (none - the package worked in)
    // 31.10.2026: an HD texture pack into the work folder (hd_import.h), then Convert all - the game shows it at once. The
    // button over the texture grid, a folder dropped on the window, --hd-import <pack> (checks). 07.12.2026 (S108): into the
    // package Texture Packs (packs.h tex_packs_ready); hd_tp_was_ - how it was before (back so when nothing is written),
    // hd_tp_mods_ - its mods folder
    HdReport hd_rep_;
    bool job_is_hd_ = false;
    int hd_tp_was_ = 0;
    fs::path hd_tp_mods_;
    std::string hd_pack_;                      // the last pack (Replace the kept ones)
    std::deque<std::string> do_hd_import_;     // --hd-import, packs dropped: once the catalog is there, one per job (S108)
    void start_hd_import(const std::string& pack, bool replace);
    void hd_pack_items();   // 15.12.2026 (S140): A folder... and An archive... of an HD pack (the grid's button and the Mod menu)
    // 31.10.2026: the mod check (modcheck.h) after Convert all and the HD import: the report under theirs
    CheckReport chk_;
    void run_mod_check(const fs::path& root, const fs::path& src);   // in the job's thread
    fs::path source_root() const { return u8path(set_.base) / "source"; }
    fs::path mods_root() const { return set_.mods.empty() ? u8path(set_.base) / "mods" : u8path(set_.mods); }
};

// диалоги Windows
std::string pick_image_dialog(SDL_Window* w);
std::string pick_folder_dialog(SDL_Window* w, const char* title, const std::string& start);
std::string pick_csv_dialog(SDL_Window* w, bool save, const std::string& start);   // 31.10.2026: All texts
std::string pick_archive_dialog(SDL_Window* w, const std::string& start);           // 31.10.2026: an HD pack's zip, rar, 7z
std::string pick_game_dialog(SDL_Window* w, const std::string& start);              // 11.11.2026 (S37n): the game, an .exe or a .bat
std::string pick_replace_dialog(SDL_Window* w, int kind, const std::string& start);   // 08.11.2026 (S23): Replace... (RepTarget kind)
bool tour_dialog(std::string& out);   // 16.11.2026 (S75): in a tour (DCME_TOUR, checks) the script's answer instead of a file dialog
void open_in_explorer(const fs::path& p);
bool to_recycle_bin(const fs::path& p, bool nuke_warning = false);   // 08.11.2026 (S23): false - still there; (S131) a folder too,
                                                                    // nuke_warning: Windows asks before deleting for good what cannot go there
// 08.11.2026 (S23): a WAV as the game reads it (PCM 8/16/24 bit, float 32, 1-8 channels; ui_mods_media.cpp)
bool mods_wav_read(const fs::path& p, std::vector<int16_t>& pcm, int& ch, int& rate, std::string& err);

// where a picture of an owner of Library::tex_owner goes under source and mods: a<actor>, m<mesh>, r<room stem> (ui_tree.cpp)
std::string owner_dir(const Library& lib, const std::string& owner);

}  // namespace dc
