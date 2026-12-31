// "Test in game" (10.10.2026, player: "the studio starts the game right in the room I work on, with the mod"). The newest
// quicksave of the game (data\quicksaves\ or data\) is the start (a copy: a quicksave made during the test does not touch the player's); the game then
// walks through a door into the picked room - the place, turn and scene of a door that leads there, from the door records of
// all rooms (the game: DC_TEST_ROOM / DC_TEST_AT / DC_TEST_SCENE, main.cpp). 11.11.2026 (S37n): the game is the one chosen in
// Game and folders (DinoCrisisME.exe or the dev's .bat), the start any quicksave of it - of any stage.
#include "ui.h"

#include <windows.h>

#include <imgui.h>

#include <cmath>
#include <fstream>

#include "i18n.h"
#include "placement.h"
#include "ui_pick.h"

namespace dc {

void App::door_in_start() {
    if (door_in_busy_.load() || door_in_ready_.load() || !disc_.is_open()) return;
    if (door_in_job_ && door_in_job_->joinable()) door_in_job_->join();   // the scan before: done (door_in_busy_)
    const fs::path img = disc_.image_path, mods = mods_root();
    int gen;
    {
        std::lock_guard<std::mutex> lk(door_in_mu_);
        gen = door_in_gen_;
    }
    door_in_busy_ = true;
    door_in_job_ = std::make_unique<std::thread>([this, img, mods, gen] {
        Disc d;                                   // its own handle on the image: the UI keeps reading with disc_
        std::string err;
        std::map<std::string, DoorIn> m;
        std::map<std::string, std::vector<DoorIn>> all;   // (S143) every door into each room, once
        // 31.10.2026: no load_exe here - it rebuilt the program image the UI reads at the same time (open_image loads it
        // before the catalog; the doors of a room do not need it)
        if (d.open(img, err)) {
            // 01.11.2026 (STUDIO_REVIEW_1101 4.1): a room built into mods is what the game reads (the own files of mods, then the
            // packages that are on, in the game's order: the last one wins); one that does not read - the disc's
            std::vector<fs::path> layers = {mods};
            PackSet ps;
            if (ps.scan(mods))
                for (auto& p : ps.packs) if (p.on) layers.push_back(mods / u8path(p.dir));
            for (auto& f : d.files) {
                if (f.cat != "rooms") continue;
                std::error_code ec;
                fs::path won;
                for (auto& l : layers) if (fs::is_regular_file(l / "rooms" / u8path(f.name), ec)) won = l / "rooms" / u8path(f.name);
                FileContent cm, cd;
                Bytes raw;
                const bool mod = !won.empty() && read_file(won, raw) && analyze_raw(d, f, std::move(raw), cm) && cm.is_room;
                if (!mod && (!analyze(d, f, cd) || !cd.is_room)) continue;
                const json j = room_doors_json(mod ? cm : cd);
                if (!j.contains("doors")) continue;
                for (auto& e : j["doors"]) {
                    const std::string to = upper(e.value("to", std::string()));
                    if (to.size() != 5 || to == f.stem) continue;
                    DoorIn di;
                    di.x = e.value("x", 0); di.y = e.value("y", 0); di.z = e.value("z", 0);
                    di.rot = e.value("rotation", 0); di.scene = e.value("scene", 0);
                    di.locked = e.value("lock", 0) != 0;
                    di.from = f.stem;
                    auto it = m.find(to);
                    if (it == m.end() || (it->second.locked && !di.locked)) m[to] = di;   // an open door rather than a locked one
                    std::vector<DoorIn>& v = all[to];
                    if (std::none_of(v.begin(), v.end(), [&](const DoorIn& o) {
                            return o.from == di.from && o.x == di.x && o.y == di.y && o.z == di.z && o.rot == di.rot;
                        }))
                        v.push_back(di);
                }
            }
        }
        std::lock_guard<std::mutex> lk(door_in_mu_);
        if (gen == door_in_gen_) {   // the rooms changed while it read: thrown away, read again (frame)
            door_in_ = std::move(m);
            door_ins_ = std::move(all);
            door_in_ready_ = true;
        }
        door_in_busy_ = false;
    });
}

void App::door_in_stale() {
    std::lock_guard<std::mutex> lk(door_in_mu_);
    scr_roster_.clear();   // (S143) the stage's roster the game reads may be another (his build's overlay)
    door_in_gen_++;
    door_in_ready_ = false;
    lim_gen_++;   // 01.11.2026: and the flags the rooms on disk hold (the limits' free flags)
}

const DiscFile* App::test_room() const {
    return (sel_.f && sel_.f->cat == "rooms") ? sel_.f : nullptr;
}

// 31.10.2026: the released game keeps its quicksaves in data\quicksaves\ (since 13.10.2026, savestate.c ss_dir_ready), the
// builds before it in data\ - the newest of both folders. 31.10.2026 (player: "in ST10E the game takes no one but the raptors -
// it hangs or closes when you go in"): the newest of the room's stage. The game loads a stage's code (STn.BIN at 0x800E8000) only
// on its own way between stages; the test's door writes the room and the stage and the code of the save's stage stays. The room
// then runs with another stage's code: a kind of the stage's table jumps into it - DISPATCH FATAL on entry. 09.11.2026 (S26):
// the quicksaves read and picked in ui_tstate.cpp (test_save: a picked one of the stage, else the newest)
// 11.11.2026 (S37n, the player: "make a quicksave, and from it into any room"): no stage asked any more - on the test's door to
// another stage the game loads that STn.BIN itself, before the room's file (measured 01.11.2026: a save of stage 1 -> ST407)

// 01.11.2026 (STUDIO_REVIEW_1101 4.1): every test (the button, the menu's from here) - what the editors show is what the game
// gets: the changes saved, built, then the game (frame: test_req_). Not while a job runs - the game would read half a build
void App::test_ask(const TestReq& r) {
    if (r.newgame ? !mode_on() : (!r.f || r.f->cat != "rooms")) return;   // 13.12.2026 (S124): or the game mode's NEW GAME
    // 11.11.2026 (S37n): what keeps the game from starting is said first, before a save or a build - no game (Game and folders
    // opens), no quicksave of it yet (the test starts from one: F10 once in that game)
    if (const std::string why = test_game_why(); !why.empty()) {
        status_ = why;
        folders_open();
        return;
    }
    ts_scan(true);
    if (!r.newgame && !test_save()) {   // (S124) a NEW GAME starts from no quicksave
        status_ = test_no_qs();
        folders_open();
        return;
    }
    if (job_) { status_ = T("Wait for the running job to end, then test", "Дождись конца текущей работы, потом проба"); return; }
    if (mod_ask(MOD_TEST, r)) return;   // 08.11.2026 (S20, D1): changes and no mod of one's own - its name first, then this test
    const int n = save_all(false);
    if (n < 0) return;   // one did not save (it says why)
    test_req_ = r;
    if (n > 0) {
        start_convert();
        test_after_build_ = true;
    } else if (!r.here && !r.newgame && !door_in_ready_.load()) status_ = T("Finding the doors of the rooms...", "Ищу двери комнат...");
}

void App::test_run(const TestReq& r) {
    if (r.newgame) {   // 13.12.2026 (S124, MODES_SPEC 9): the game mode's NEW GAME - its start (start.json), no quicksave, no room asked
        if (mode_on()) test_launch(nullptr, DoorIn(), "The game starts the NEW GAME of the mode " + mode_.title);
        return;
    }
    if (!r.f) return;
    DoorIn di;
    if (r.here) {   // DC_TEST_SCENE 0: no door's scene (the one tried in the game)
        di.x = r.at[0]; di.y = r.at[1]; di.z = r.at[2]; di.rot = r.at[3];
        test_launch(r.f, di, strfmt(T("The game starts in %s at the point clicked (%d, %d, %d)", "Игра запускается в %s в точке щелчка (%d, %d, %d)"),
                                    room_label(*r.f).c_str(), di.x, di.y, di.z));   // 02.11.2026 (4.2 rest, F16): rooms by name
        return;
    }
    {
        std::lock_guard<std::mutex> lk(door_in_mu_);
        auto it = door_in_.find(r.f->stem);
        if (it == door_in_.end()) {
            status_ = std::string(T("No door leads into ", "Ни одна дверь не ведёт в ")) + room_label(*r.f) +
                      T(" - right click on its floor: Test from here", " - правая кнопка по её полу: Проба отсюда");
            return;
        }
        di = it->second;
    }
    test_launch(r.f, di, strfmt(T("The game starts in %s (through the door from %s)", "Игра запускается в %s (через дверь из %s)"),
                                room_label(*r.f).c_str(), room_label(di.from).c_str()));
}

void App::test_here(const DiscFile* f, const float* p) {
    TestReq r;
    r.f = f;
    r.here = true;
    for (int k = 0; k < 3; k++) r.at[k] = std::clamp((int)lroundf(p[k]), -32768, 32767);   // the game reads ints only
    r.at[3] = (int)lroundf(view_heading() * 4096.0f / 6.2831853f) & 4095;                // she faces away from the view
    test_ask(r);
}

// 01.11.2026 (STUDIO_REVIEW_1101 4.1): the point clicked in a room view as a start - the game there, the ME camera from it
void App::here_menu(const DiscFile* f, const float* p, bool on_floor) {
    const bool room = f && f->cat == "rooms";
    // 01.11.2026 (review): what would refuse the test is said here, before the save and the build: a point off the game's
    // floor (she would stand in a wall or under the floor), no quicksave (the test starts from one). 11.11.2026 (S37n): any
    // quicksave of the game, of any stage; no game chosen - the item opens Game and folders
    static std::string qs_name, qs_game;
    static double qs_t = -10;
    if (room && ImGui::GetTime() - qs_t > 1.0) {
        qs_t = ImGui::GetTime();
        qs_game = test_game_why();
        const TsSave* s = qs_game.empty() ? test_save() : nullptr;
        qs_name = s ? path_u8(s->path.filename()) : std::string();
        const std::string st = ts_summary();
        if (s && !st.empty()) qs_name += ", state: " + st;
    }
    std::string why;
    if (job_) why = T("Wait for the running job to end", "Дождись конца текущей работы");
    else if (!on_floor) why = T("Not on the game's floor: right click on a floor", "Не на полу игры: правая кнопка по полу");
    else if (qs_game.empty() && qs_name.empty()) why = test_no_qs();
    if (ImGui::MenuItem(T("Test from here", "Проба отсюда"), nullptr, false, room && why.empty())) test_here(f, p);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !why.empty()       ? why.c_str()
                                : !qs_game.empty() ? (qs_game + "\nClick: Game and folders").c_str()
                                                   : strfmt(T("Regina starts here, facing the way the view looks.\nSaves and builds first, then starts from %s.",
                                                              "Регина начинает здесь, лицом туда, куда смотрит вид.\nСначала сохраняет и собирает, старт - из %s."),
                                                            qs_name.c_str()).c_str());
    // 13.12.2026 (S124, MODES_SPEC 3, S2): working in a game mode - its NEW GAME starts here (start.json), with the bag, the
    // weapons and the flags set in Test in game state
    if (mode_on() && room) {
        if (ImGui::MenuItem(T("The mode starts here", "Режим начинается здесь"), nullptr, false, on_floor && !job_)) {
            int at[4];
            for (int k = 0; k < 3; k++) at[k] = std::clamp((int)lroundf(p[k]), -32768, 32767);
            at[3] = (int)lroundf(view_heading() * 4096.0f / 6.2831853f) & 4095;   // she faces away from the view, as Test from here
            std::string msg;
            mode_start_write(f->stem, at, 0, msg);   // (S126) scene 0: a place clicked, no door's scene (as Test from here)
            status_ = msg;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", !on_floor ? T("Not on the game's floor: right click on a floor", "Не на полу игры: правая кнопка по полу")
                                              : T("The NEW GAME of the mode starts here, facing the way the view looks (start.json),\n"
                                                  "with the bag, the weapons and the flags set in Test in game state",
                                                  "NEW GAME режима начинается здесь, лицом туда, куда смотрит вид (start.json),\n"
                                                  "с сумкой, оружием и флагами из Test in game state"));
    }
    if (ImGui::MenuItem(T("View as Regina", "Вид за Региной"))) look_as_regina(p[0], p[1], p[2], view_heading());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The ME camera over her shoulder, Regina standing here.\nMoving the view gives the studio's view back.",
                                  "Камера ME из-за плеча, Регина стоит здесь.\nСдвиг вида возвращает вид студии."));
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.10): the texture of what the button was let go on (view_3d: tex_hit_) - the room's
    // texture grid with it marked (a piece's and an item's model are the room mesh too); an enemy's, the item box's - said why
    // 11.11.2026 (S37m): on Display Polygon texture... takes the view's pick - a polygon under the button or not
    const bool disp = poly_disp(f);
    const int npick = disp ? (int)disp_sel_.size() : 0;
    const bool hit = tex_hit_.ok && tex_hit_.f == f;
    // 22.12.2026 (S187, the review): Light sources and Camera collision - the pick when the button is on one of it (or on nothing)
    int nroom = 0;
    if (!disp && poly_room(f) && (!hit || (tex_hit_.kind == 0 && tex_hit_.fntri > 0))) {
        RoomPickTri t;
        if (hit) memcpy(t.v, tex_hit_.ftri, sizeof t.v);
        if (ppick_.f == f && !ppick_.keys.empty() && (!hit || rpick_has(t))) nroom = (int)ppick_.keys.size();
    }
    if (!hit && !npick && !nroom) return;
    ImGui::Separator();
    const char* lbl = T("Texture here", "Текстура здесь");
    Loaded* L = hit && tex_hit_.crop >= 0 ? load(f) : nullptr;
    const auto* cr = L ? &part_crops(*L, 10000 + tex_hit_.mesh) : nullptr;
    if (cr && tex_hit_.crop < (int)cr->size()) {
        const TexCrop& tc = (*cr)[tex_hit_.crop];
        const std::vector<int> own = owned_crops(*L, f, 10000 + tex_hit_.mesh);
        const int at = (int)(std::find(own.begin(), own.end(), tex_hit_.crop) - own.begin());
        const bool grid = at < (int)own.size();
        if (ImGui::MenuItem(grid ? strfmt("%s: #%02d", lbl, at).c_str() : lbl, strfmt("%dx%d", tc.w(), tc.h()).c_str())) tex_here_open();
        if (ImGui::IsItemHovered()) {
            std::string who = T("The room", "Комната");
            if (tex_hit_.kind == 1 && tex_hit_.owner >= 0 && tex_hit_.owner < (int)L->ed.pieces.size())
                who = entry_titles(*L, L->ed.pieces, 2)[tex_hit_.owner];   // 02.11.2026 (4.2 rest, F16): "Piece 5" says it
            else if (tex_hit_.kind == 2 && tex_hit_.owner >= 0 && tex_hit_.owner < (int)L->ed.items.size())
                who = T("Item: ", "Предмет: ") + entry_titles(*L, L->ed.items, 1)[tex_hit_.owner];
            ImGui::SetTooltip("%s\n%s%s", who.c_str(), tc.file_name().c_str(),
                              grid ? "" : T("\nShared with an earlier model: opens alone", "\nОбщая с моделью выше: откроется отдельно"));
        }
        // 14.12.2026 (S129, the player: "pick a texture, draw on it a rectangle or one with smoothed corners up to an oval; all inside
        // the shape lights the texture, as an emissive"): the Emissive window on this texture (ui_lights.cpp win_emis)
        if (L->c.is_room) {
            if (ImGui::MenuItem("Emissive...")) emis_open(f, 10000 + tex_hit_.mesh, tex_hit_.crop);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", "The areas of this texture that glow (drag over it) and the polygons they glow on\n(the room's look - saved with its lights)");
        }
    } else if (hit) {
        ImGui::MenuItem(lbl, nullptr, false, false);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", tex_hit_.kind == 4   ? T("An enemy: its textures are under its model in the tree", "Враг: его текстуры - под его моделью в дереве")
                                    : tex_hit_.kind == 3 ? T("The item box: its textures are in CORE.DAT", "Коробка предмета: её текстуры - в CORE.DAT")
                                                         : T("No texture of the room here", "Здесь нет текстуры комнаты"));
    }
    // 10.11.2026 (S37, the player: "a polygon, when clicked, shows where it is and its UV unwrap... or just assign the texture
    // picked"): its texture and its unwrap (ui_polyuv.cpp) - a polygon of the room mesh (the room, a piece, an item's model)
    const bool poly_ok = npick + nroom > 0 || (hit && tex_hit_.kind <= 2 && tex_hit_.group != 0xFFFF && tex_hit_.rec != 0 && tex_hit_.mesh >= 0);
    if (ImGui::MenuItem("Polygon texture...", npick + nroom > 0 ? strfmt("%d picked", npick + nroom).c_str() : nullptr, false, poly_ok)) poly_open();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !poly_ok ? "Not a polygon of this room's mesh"
                                : disp || nroom ? "The picked polygons as one: a texture put from its strip goes on all of them as one unwrap,\n"
                                           "the others stay as they are. Pick others with it open: it shows them"
                                         : "This polygon's texture and its unwrap: pick a texture, drag the polygon over it");
    // 11.11.2026 (S38b): Display - the picked deleted (Hide; Del and Edit > Delete do the same)
    if (disp && npick > 0) {
        if (ImGui::MenuItem(strfmt("Hide %d picked", npick).c_str(), "Del")) act_ask('X');
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("As Hide of the panel, at the place Where says: in the game too, by the bake. Ctrl+Z - back");
        // 11.11.2026 (S38d): a piece of them - beside them, or at their place with them hidden
        if (ImGui::MenuItem(strfmt("Duplicate %d picked", npick).c_str(), "Ctrl+D")) act_ask('D');
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("A copy beside them - a piece of its own (in the game too, by the build):\nits arrows move it, its rings turn it");
        if (ImGui::MenuItem(strfmt("Make piece of %d picked", npick).c_str())) act_ask('P');
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("A piece of them in their place, the originals hidden: it moves and turns as a whole");
    }
    // 10.11.2026 (S37k, the player: "several polygons... into Polygon texture as one UV, a piece as I picked it"): the window open on
    // a polygon of this model - this one taken into its piece, or out of it
    const int pm = poly_ok && hit && !disp ? poly_member(tex_hit_) : -2;   // (S37m) Display: the pick is the piece
    if (pm == -1 || pm == 1) {
        if (ImGui::MenuItem(pm == 1 ? "Remove from Polygon texture" : "Add to Polygon texture")) poly_take();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", pm == 1 ? "Out of the polygons of the Polygon texture window"
                                            : "Among the polygons of the Polygon texture window: one texture laid over them all as one");
    }
}

// 08.11.2026 (audit: "Test in game says nothing of the quicksave it needs until it refuses"): the quicksave the test starts from,
// or why there is none, for the button's tooltip; the folder read again at most once a second
std::string App::test_qs_note(const DiscFile* f) {
    if (!f || f->cat != "rooms") return std::string();
    return test_from_note(f);   // 11.11.2026 (S37n): the game, the quicksave (the picked one) and the state, or why not (ui_tstate.cpp)
}

// 11.11.2026 (S37n): the game Test in game starts - the one chosen in Game and folders (an .exe, or the dev's .bat), else
// DinoCrisisME.exe next to the mods folder (as before: an installed game with its own mods); empty - neither is there
fs::path App::test_game() const {
    if (!set_.game.empty()) return u8path(set_.game);
    if (set_.mods.empty() && set_.base.empty()) return fs::path();
    return mods_root().parent_path() / "DinoCrisisME.exe";
}

std::string App::test_game_why() {
    static fs::path for_game;
    static bool there = false;
    static double at = -10;
    const fs::path g = test_game();
    if (g.empty()) return "No game for Test in game: choose it in Game and folders (DinoCrisisME.exe)";
    if (g != for_game || ImGui::GetTime() - at > 1.0) {   // looked at again at most once a second
        for_game = g;
        at = ImGui::GetTime();
        std::error_code ec;
        there = fs::is_regular_file(g, ec);
    }
    if (!there)
        return set_.game.empty() ? std::string("No DinoCrisisME.exe next to the mods folder: choose the game in Game and folders")
                                 : "No game at " + path_u8(g) + ": choose it again in Game and folders";
    // the game the test starts reads the studio's mods folder (DC_MODS_DIR): none chosen - the game would not see the mod (the
    // dev's .bat would read its own)
    if (set_.mods.empty() && set_.base.empty())
        return "No mods folder for Test in game: choose it in Game and folders (your mod is saved there, the game reads it)";
    return std::string();
}

// 13.12.2026 (S127): what a .bat or .cmd sets a variable to ("set NAME=..." of a line not a REM, "if not defined NAME set NAME=..."
// too; %~dp0 - its folder; a value with another %...% is not known; the last one counts) - empty: it does not set it. The game's
// RoomBake (game_bake_state) and its mods folder (game_mods_dir) both take it
static std::string bat_set_value(const fs::path& bat, const char* var) {
    std::error_code ec;
    const fs::path dir = fs::absolute(bat, ec).parent_path();
    const std::string key = upper(var) + "=";
    std::string named;
    std::ifstream f(bat);
    std::string ln;
    while (std::getline(f, ln)) {
        const std::string u = upper(ln);
        const size_t a = u.find_first_not_of(" \t@");
        if (a == std::string::npos || u.compare(a, 3, "REM") == 0 || u.compare(a, 2, "::") == 0) continue;
        const size_t k = u.find(key);
        if (k == std::string::npos || u.find("SET ") == std::string::npos || u.find("SET ") > k) continue;
        std::string v = ln.substr(k + key.size());
        while (!v.empty() && strchr(" \t\r\n\"", v.back())) v.pop_back();
        const size_t p0 = upper(v).find("%~DP0");
        if (p0 != std::string::npos) v = v.substr(0, p0) + path_u8(dir) + "\\" + v.substr(p0 + 5);
        if (!v.empty() && v.find('%') == std::string::npos) named = v;
    }
    return named;
}

// 21.12.2026 (S179, the game session from his screenshot: "Your game does not read this yet: New light is off" is wrong - his game
// reads his light): the dev game shows the Light sources page's lights (lights.json, the light map for the game) with its GRAPHICS >
// Lighting on Full only (gfx.light 2 in dc_user.cfg beside it; Original 0 and Characters 1 keep the room's painted light -
// gpu_vk_raster.cpp dc_light_lj) and its new light on (DC_LIGHTS_JSON, DC_ROOM_RELIGHT: the dev's .bat sets both to 1 when they are
// not set; 0 - off, unless Test in game's New light gives 1). light: 0..3 (29.12.2026, S206: 3 Shadows Only - the light of the disc, these
// lamps throw their soft shadows in it), -1 - no dc_user.cfg or no key (the game's default,
// Characters); off - the variable set to 0 (the studio's environment, then the .bat), empty - none. Looked at again every 5 s
static void game_light_of(const fs::path& g, int& light, std::string& off, fs::path& cfg) {
    static fs::path for_game, cf;
    static double at = -10;
    static int lt = -1;
    static std::string of;
    if (g != for_game || ImGui::GetTime() - at > 5.0) {
        for_game = g;
        at = ImGui::GetTime();
        lt = -1;
        of.clear();
        std::error_code ec;
        const fs::path dir = fs::absolute(g, ec).parent_path();
        cf = dir / "dc_user.cfg";   // 30.12.2026 (S208): an installed game keeps it in its data folder
        if (!fs::is_regular_file(cf, ec) && fs::is_regular_file(dir / "data" / "dc_user.cfg", ec)) cf = dir / "data" / "dc_user.cfg";
        std::ifstream f(cf);
        std::string ln;
        while (std::getline(f, ln)) {   // the last line of a key wins, as the game reads it
            while (!ln.empty() && strchr(" \t\r\n", ln.back())) ln.pop_back();
            if (ln.rfind("gfx.light=", 0) == 0) lt = (int)std::lround(std::atof(ln.c_str() + 10));
        }
        const std::string ext = upper(path_u8(g.extension()));
        for (const char* v : {"DC_LIGHTS_JSON", "DC_ROOM_RELIGHT"}) {
            std::string s;
            if (const char* e = std::getenv(v); e && *e) s = e;   // the studio's environment: the game it starts gets it
            if (s.empty() && (ext == ".BAT" || ext == ".CMD")) s = bat_set_value(g, v);
            if (s == "0" && of.empty()) of = v;
        }
    }
    light = lt;
    off = of;
    cfg = cf;
}

namespace {
// 13.12.2026 (S127): folders compared as Windows does - case, "..", the end's slash do not count
std::wstring mr_low(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size());
    return s;
}
fs::path mr_norm(const fs::path& p) {
    std::error_code ec;
    fs::path q = fs::absolute(p, ec).lexically_normal();
    if (!q.has_filename() && q.has_relative_path()) q = q.parent_path();
    return q;
}
std::wstring mr_key(const fs::path& p) { return mr_low(mr_norm(p).wstring()); }
bool mr_same(const fs::path& a, const fs::path& b) {
    if (mr_key(a) == mr_key(b)) return true;
    std::error_code ec;
    return fs::equivalent(a, b, ec) && !ec;
}
bool mr_inside(const fs::path& in, const fs::path& dir) {   // strictly inside
    const std::wstring a = mr_key(in);
    std::wstring d = mr_key(dir);
    if (d.empty()) return false;
    if (d.back() != L'\\') d.push_back(L'\\');
    return a.size() > d.size() && a.compare(0, d.size(), d) == 0;
}
// p itself or the folder above it named mods with DinoCrisisME.exe beside it: an installed game's mods folder (empty - none)
fs::path mr_game_mods_of(const fs::path& p) {
    std::error_code ec;
    for (fs::path q = mr_norm(p); q.has_relative_path(); q = q.parent_path())
        if (mr_low(q.filename().wstring()) == L"mods" && fs::is_regular_file(q.parent_path() / "DinoCrisisME.exe", ec)) return q;
    return fs::path();
}
// the packages right in dir (pack_folder, the game's order; the merged rooms' package not: Merge makes it again)
std::vector<fs::path> mr_packs_in(const fs::path& dir) {
    std::vector<fs::path> v;
    for (const auto& po : pack_order(dir))
        if (!is_merged_pack(po.first)) v.push_back(dir / u8path(po.first));
    return v;
}
// (S198) the ones in a folder of mods, deeper than the game reads - made by hand only in a folder that could be a mod by its name: the
// cheat packs in _cheats and the packs of a folder switched off ("-") are where they belong
std::vector<fs::path> mr_deep_in(const fs::path& dir) {
    std::vector<fs::path> v;
    std::error_code ec;
    const bool any = pack_name(dir);
    for (const fs::path& q : mr_packs_in(dir))
        if (any || fs::is_regular_file(q / "mod.json", ec)) v.push_back(q);
    return v;
}
// does the game reading gm read w: gm itself, or a package right in it
bool mr_reads(const fs::path& gm, const fs::path& w) {
    return !gm.empty() && (mr_same(w, gm) || (mr_same(mr_norm(w).parent_path(), gm) && pack_folder(mr_norm(w))));
}
// a path as it lies under gm (HD\TestHD), else whole
std::string mr_rel(const fs::path& p, const fs::path& gm) {
    const std::wstring a = mr_norm(p).wstring();
    std::wstring g = mr_norm(gm).wstring();
    if (!g.empty() && g.back() != L'\\') g.push_back(L'\\');
    if (a.size() > g.size() && mr_low(a.substr(0, g.size())) == mr_low(g)) return path_u8(fs::path(a.substr(g.size())));
    return path_u8(p);
}
std::string mr_names(const std::vector<fs::path>& v, const fs::path& gm) {
    std::string s;
    for (size_t i = 0; i < v.size() && i < 5; i++) s += (i ? ", " : "") + mr_rel(v[i], gm);
    if (v.size() > 5) s += strfmt(" and %d more", (int)v.size() - 5);
    return s;
}
// box holds pkg and nothing else (mods\X\X: X can go, the package takes its name)
bool mr_only(const fs::path& box, const fs::path& pkg) {
    std::error_code ec;
    int k = 0;
    for (auto it = fs::directory_iterator(box, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        if (!mr_same(it->path(), pkg)) return false;
        k++;
    }
    return !ec && k == 1;
}
// a rename or a removal of Move that waits out a short hold of a file in it (the studio's own readers of the mods folder after a
// build, an antivirus looking at a new file): tried again for up to 3 s while Windows says it is in use; any other error at once
template <class F> void mr_retry(std::error_code& ec, F&& fn) {
    for (int i = 0;; i++) {
        ec.clear();
        fn(ec);
        if (!ec || i >= 30 || (ec.value() != ERROR_ACCESS_DENIED && ec.value() != ERROR_SHARING_VIOLATION && ec.value() != ERROR_LOCK_VIOLATION))
            return;
        Sleep(100);
    }
}
std::wstring mr_env(const wchar_t* name) {
    const DWORD k = GetEnvironmentVariableW(name, nullptr, 0);
    if (!k) return std::wstring();
    std::wstring s(k, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, &s[0], k);
    s.resize(got < k ? got : 0);
    return s;
}
}  // namespace

// 15.11.2026 (S67, the audit's B10): the folder the chosen game takes its rooms' bakes from - what its code does with no
// setting is ..\..\RoomBake from its launch folder (pt_renderer.c: DC_ROOM_BAKE_DIR, else ..\..\RoomBake\display); a .bat that
// sets DC_ROOM_BAKE_DIR itself, or the studio's own environment (the game gets it) - that folder. The same folder as the
// studio's RoomBake: the game reads what Display and Bake lights write. An installed game has no such folder: it keeps the bakes
// it was built with. 10.12.2026 (S116): a studio with no RoomBake (the public one) writes them into the mod. 30.12.2026 (S208): and
// the game reads them there with the mod (rooms\STxxx: edit_mesh.json since 1.08, lights.json and its light map since 1.09) - when it
// reads the studio's mods folder (mods_read). Looked at again every 5 s (a .bat is read for it).
int App::game_bake_state(std::string* tip) {
    static fs::path for_game, for_bake;
    static double at = -10;
    static int st = 1;
    static std::string say;
    const fs::path g = test_game(), bd = bake_dir();
    if (g != for_game || bd != for_bake || ImGui::GetTime() - at > 5.0) {
        for_game = g;
        for_bake = bd;
        at = ImGui::GetTime();
        std::error_code ec;
        if (g.empty() || !fs::is_regular_file(g, ec)) {
            st = 1;
            say = "No game chosen yet: Game and folders";
        } else if (bd.empty()) {   // (S116) a public studio: into the mod (below)
            st = 0;
        } else {
            const fs::path dir = fs::absolute(g, ec).parent_path();
            std::string named;   // DC_ROOM_BAKE_DIR, when something sets it
            if (const char* e = std::getenv("DC_ROOM_BAKE_DIR"); e && *e) named = e;
            const std::string ext = upper(path_u8(g.extension()));
            if (named.empty() && (ext == ".BAT" || ext == ".CMD")) named = bat_set_value(g, "DC_ROOM_BAKE_DIR");   // (S127) one reader
            fs::path root = dir / ".." / ".." / "RoomBake";
            if (!named.empty()) {
                const fs::path d = u8path(named);
                root = (d.is_absolute() ? d : dir / d).parent_path();
            }
            const bool same = fs::equivalent(root, bd, ec) && !ec;
            st = same ? 0 : 3;
            say = same ? path_u8(g.filename()) + " reads the bakes of " + path_u8(bd)
                       : path_u8(g.filename()) + " does not read " + path_u8(bd) +
                             "\nA game that stands two folders below RoomBake reads it; an installed game reads your mod's rooms";
        }
    }
    if (st != 1 && bd.empty()) {   // 30.12.2026 (S208): the mod's rooms - read when the game reads the studio's mods folder
        const ModsRead& mr = mods_read();
        st = mr.reads ? 0 : 2;
        say = mr.reads ? std::string("Save writes the room's edits into your mod (rooms\\STxxx): the game reads them with the mod\n(Dino Crisis ME 1.08 or later)")
                       : mr.line + "\n" + mr.tip;
    }
    if (tip) *tip = say;
    return st;
}

void App::game_reads_line(int page) {
    const ImVec4 warn(1.0f, 0.62f, 0.3f, 1);
    if (page == 2) {   // Collision: Save is a part of the room's file in the mod - every game reads it (S72: Bake collision is gone)
        if (const ModsRead& mr = mods_read(); !mr.reads) {   // 13.12.2026 (S127): unless the game does not read the studio's mod
            ImGui::TextColored(warn, "%s", "Your game does not read your mod: Game and folders");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (mr.line + "\n" + mr.tip).c_str());
            return;
        }
        ImGui::TextDisabled("%s", "Your game reads this after Save");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Save builds the room's file into your mod: the game reads it with the mod");
        return;
    }
    std::string tip;
    const int st = game_bake_state(&tip);
    if (page == 1 && st == 0) {   // Light sources: (S179) the dev game shows these lights with its GRAPHICS > Lighting on Full only
        int light = -1;
        std::string off;
        fs::path cfg;
        game_light_of(test_game(), light, off, cfg);
        ts_load();
        static const char* const kMode[4] = {"Original", "Characters", "Full", "Shadows Only"};
        const char* now = light >= 0 && light <= 3 ? kMode[light] : "Characters";
        if (!off.empty() && !ts_.light) {
            ImGui::TextColored(warn, "Your game does not show this: it sets %s=0", off.c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", "Its new light is off: it takes neither these lamps nor their light map.\n"
                                        "Test in game gives it on when New light is ticked (the arrow at Test in game)");
        } else if (light == 2) {
            ImGui::TextDisabled("%s", "Your game shows this: its Lighting is Full");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Its GRAPHICS > Lighting is Full (%s): the game lights the room with these lamps -\n"
                                  "the light map for the game - and the characters by them.\n"
                                  "Characters: these lamps on the characters alone, the room keeps its painted light.\n"
                                  "Shadows Only: the painted light everywhere, these lamps give soft shadows. Original: none",
                                  path_u8(cfg).c_str());
        } else if (light < 0 && bake_dir().empty()) {   // 30.12.2026 (S208): an installed game that keeps no such setting: a new one, or an old one
            ImGui::TextColored(warn, "%s", "The game shows this with Lighting: Full (1.09 or later)");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", "Save and Bake lights write the lamps and the light map into your mod (rooms\\STxxx).\n"
                                        "In the game: GRAPHICS > Lighting: Full - then the room takes them. Characters (the default): these lamps\n"
                                        "on the characters alone. Shadows Only: their soft shadows alone. Original: none.\n"
                                        "Dino Crisis ME 1.08 and older have no such setting and do not show these lights");
        } else {
            // 24.12.2026 (S189): the game's Characters lights the characters by these lamps now (its exe B0D22CF0), the room not
            ImGui::TextColored(warn, "The room shows this with Lighting: Full only - it is %s now", now);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("In the game: GRAPHICS > Lighting: Full - then the room takes these lamps and their light map.\n"
                                  "Characters: these lamps on the characters alone. Shadows Only: their soft shadows alone. Original: none.\n"
                                  "Now %s (%s%s)", now, path_u8(cfg).c_str(), light < 0 ? ": no gfx.light - the game's default" : ", gfx.light");
        }
        return;
    }
    if (st == 0) ImGui::TextDisabled("%s", "Your game reads this");
    else ImGui::TextColored(warn, "%s", st == 1 ? "No game chosen yet" : st == 2 ? "Your game does not read your mod: Game and folders" : "Your game does not read this yet");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip.c_str());
}

// 13.12.2026 (S127, GitHub issue 39): the mods folder the chosen game reads when it starts by itself - DC_MODS_DIR (the studio's
// environment, or a .bat that sets it: the dev's run_dc_hle.bat), else mods beside it (dc_mods.c: the folder of DinoCrisisME.exe);
// empty - no game there
fs::path App::game_mods_dir(bool* named) const {
    if (named) *named = false;
    const fs::path g = test_game();
    std::error_code ec;
    if (g.empty() || !fs::is_regular_file(g, ec)) return fs::path();
    const fs::path dir = fs::absolute(g, ec).parent_path();
    std::string v = path_u8(fs::path(mr_env(L"DC_MODS_DIR")));
    const std::string ext = upper(path_u8(g.extension()));
    if (v.empty() && (ext == ".BAT" || ext == ".CMD")) v = bat_set_value(g, "DC_MODS_DIR");
    if (v.empty()) return dir / "mods";
    if (named) *named = true;
    const fs::path d = u8path(v);
    return d.is_absolute() ? d : dir / d;
}

bool App::game_reads_dir(const fs::path& w) {
    const ModsRead& r = mods_read();
    return r.game_mods.empty() ? r.st == 0 : mr_reads(r.game_mods, w);   // no mods folder chosen: nothing said
}

const App::ModsRead& App::mods_read() {
    const std::string key = set_.mods + "|" + set_.base + "|" + set_.game + "|" + set_.work + (mode_on() ? "|mode" : "");
    if (key == mods_read_key_ && ImGui::GetTime() - mods_read_at_ < 5.0) return mods_read_;
    mods_read_key_ = key;
    mods_read_at_ = ImGui::GetTime();
    ModsRead r;
    if (set_.mods.empty() && set_.base.empty()) {   // no mods folder: Game and folders says so (test_game_why)
        mods_read_ = r;
        return mods_read_;
    }
    std::error_code ec;
    const fs::path m = mr_norm(mods_root());
    const std::string M = path_u8(m);
    bool named = false;
    fs::path gm = game_mods_dir(&named);
    if (gm.empty()) gm = mr_game_mods_of(m);   // no game there: the installed game's mods folder this one is (or lies in)
    const std::string only = "The game reads mods only from the mods folder beside its DinoCrisisME.exe";
    if (gm.empty()) {
        r.st = 3;
        r.reads = false;
        r.line = "No game beside this mods folder";
        r.tip = only + ": packages right in it.\nThis mods folder: " + M +
                "\nChoose the game in Game and folders: the studio says if it reads this folder";
        r.say = "mods folder: no game beside " + M + " - the game reads mods only from the mods folder beside its DinoCrisisME.exe";
        mods_read_ = r;
        return mods_read_;
    }
    gm = mr_norm(gm);
    r.game_mods = gm;
    const std::string G = path_u8(gm);
    const std::string head = (named ? "The game reads mods only from " + G + " (DC_MODS_DIR)" : only + " (" + G + ")") +
                             ": packages right in it.";
    const bool same = mr_same(m, gm);
    r.inside = !same && mr_inside(m, gm);
    const bool pack = fs::is_regular_file(m / "mod.json", ec) || (mr_same(m.parent_path(), gm) && pack_folder(m));
    if (same) {   // the packages in its folders that are not packages: deeper than it reads
        for (auto it = fs::directory_iterator(gm, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::error_code e2;
            const std::string d = path_u8(it->path().filename());
            if (d.empty() || d[0] == '.' || !it->is_directory(e2) || pack_folder(it->path())) continue;
            for (const fs::path& q : mr_deep_in(it->path())) r.deep.push_back(q);
        }
    } else if (r.inside) {
        if (pack && !mr_same(m.parent_path(), gm)) {
            r.self = true;
            r.deep.push_back(m);
        } else
            r.deep = mr_deep_in(m);   // (a package right in the game's mods folder is read itself: the packages inside it are not)
    }
    r.reads = mr_reads(gm, mode_on() ? m : work_root());
    const int n = (int)r.deep.size();
    const std::string names = mr_names(r.deep, gm);
    if (n) {
        r.st = 1;
        r.line = r.self ? std::string("Your game does not read this mod: it lies too deep")
                 : n == 1 ? std::string("Your game does not read 1 package of this mods folder")
                          : strfmt("Your game does not read %d packages of this mods folder", n);
        r.tip = head + "\n" + names + (n == 1 ? " lies" : " lie") + " deeper: the game does not see " + (n == 1 ? "it" : "them") +
                ".\nMove (Game and folders) puts " + (n == 1 ? "it" : "them") + " right into it" +
                (same ? "" : ", and the studio works on that folder") + ": the folders are moved, nothing is copied";
        r.say = "mods folder: the game does not read " + names + " - deeper than " + G + " (Move in Game and folders)";
    } else if (same || (pack && mr_same(m.parent_path(), gm))) {
        r.st = 0;   // it reads this folder, or this folder as a package right in its own
    } else if (r.inside) {
        r.st = 2;
        r.line = "Your game does not read this mods folder";
        r.tip = head + "\nThis mods folder lies inside it: " + M + "\nWork in it (Game and folders): the studio saves into " + G;
        r.say = "mods folder: the game reads " + G + ", not " + M + " inside it (Work in it: Game and folders)";
    } else {
        r.st = 2;
        r.line = "Your game reads another mods folder";
        r.tip = head + "\nThis mods folder: " + M +
                "\nTest in game gives its game this folder; started by itself, the game does not see your mod.\n"
                "Choose the mods folder or the game again in Game and folders";
        r.say = "mods folder: the game reads " + G + ", not " + M + " - only Test in game shows your mod";
    }
    r.fix = r.st == 1 || (r.st == 2 && r.inside);
    mods_read_ = r;
    return mods_read_;
}

// 13.12.2026 (S127): the folder Choose... of the mods folder takes for the one picked - the game's folder: its mods; a folder inside
// the game's mods folder: that mods folder, a package right in it - with it to work in; a folder with packages deeper than the
// game reads stays (Move in Game and folders brings them up); any other - as picked
std::string App::mods_pick(const std::string& picked, std::string& work) {
    work = set_.work;
    std::error_code ec;
    const fs::path p = mr_norm(u8path(picked));
    if (fs::exists(p / "DinoCrisisME.exe", ec)) return path_u8(p / "mods");
    fs::path gm = game_mods_dir();
    if (gm.empty() || !mr_inside(p, gm)) gm = mr_game_mods_of(p);
    if (gm.empty() || !mr_inside(p, gm)) return picked;
    const bool pack = fs::is_regular_file(p / "mod.json", ec);
    if (mr_same(p.parent_path(), gm) && pack_folder(p)) {
        work = path_u8(p.filename());
        return path_u8(mr_norm(gm));
    }
    if (pack || !mr_deep_in(p).empty()) return picked;
    return path_u8(mr_norm(gm));
}

// 13.12.2026 (S127): the studio on another mods folder (Choose..., Move) - the package to work in only when that folder has it, a
// mode of the old folder no more (S124), its packages and doors read again, the rooms from the package worked in now
void App::mods_set(const std::string& dir, const std::string& work) {
    std::error_code ec;
    const fs::path was = work_root();
    const bool other = !mr_same(u8path(dir), mods_root());
    std::string w = work;
    if (!w.empty() && (is_merged_pack(w) || !pack_folder(u8path(dir) / u8path(w)))) w.clear();
    set_.mods = dir;
    set_.work = w;
    if (other && !set_.mode.empty()) {
        set_.mode.clear();
        mode_apply();
    }
    packs_rescan();
    if (!mr_same(work_root(), was)) work_changed();
    save_settings();
    mods_read_at_ = -10;
}

// 13.12.2026 (S127): Move in Game and folders - the packages the game does not read (deeper than its mods folder) right into it:
// renamed, nothing copied, nothing written over (a name its mods folder has already stops it all), their order and on/off kept in its
// load_order.txt, the studio's own names.txt of the folder it worked on taken away, the folders they leave removed when empty (what
// is left in that folder named); then the studio works on that folder. One that cannot move (the game
// running, a file open): the ones moved go back. With nothing to move (a folder inside it): Work in it
void App::mods_read_move() {
    if (job_) {
        status_ = "Wait for the job to finish, then Move";
        return;
    }
    mods_read_at_ = -10;
    const ModsRead r = mods_read();   // a copy: mods_set looks again
    if (!r.fix) return;
    std::error_code ec;
    const fs::path gm = r.game_mods, m = mr_norm(mods_root());
    const std::string G = path_u8(gm);
    struct Mv {
        fs::path from, to;
        bool on = true, box = false;
    };
    std::vector<Mv> mv;
    std::set<std::wstring> seen;
    std::string taken, twice;
    bool had_order = false;
    for (const fs::path& d : r.deep) {
        Mv x;
        x.from = d;
        x.to = gm / d.filename();
        x.box = mr_same(d.parent_path(), x.to) && mr_only(x.to, d);
        for (const auto& po : pack_order(d.parent_path()))
            if (mr_same(d.parent_path() / u8path(po.first), d)) x.on = po.second;
        if (fs::is_regular_file(d.parent_path() / "load_order.txt", ec)) had_order = true;
        const std::string nm = path_u8(d.filename());
        if (!seen.insert(mr_key(x.to)).second) twice += (twice.empty() ? "" : ", ") + nm;
        else if (!x.box && fs::exists(x.to, ec)) taken += (taken.empty() ? "" : ", ") + nm;
        mv.push_back(x);
    }
    if (!taken.empty() || !twice.empty()) {
        status_ = "Nothing moved: " + (!taken.empty() ? G + " has " + taken + " already" : "more than one package is named " + twice) +
                  " - rename one of them, then Move again";
        return;
    }
    struct Step {
        int kind;   // 0 renamed a to b, 1 removed the empty folder a
        fs::path a, b;
    };
    std::vector<Step> steps;
    std::string err;
    for (const Mv& x : mv) {
        if (x.box) {   // mods\X\X: through a name of its own, X away, then X
            const fs::path tmp = gm / (x.to.filename().wstring() + L".dcme_move");
            mr_retry(ec, [&](std::error_code& e) { fs::rename(x.from, tmp, e); });
            if (ec) { err = path_u8(x.from); break; }
            steps.push_back({0, x.from, tmp});
            mr_retry(ec, [&](std::error_code& e) { fs::remove(x.to, e); });
            if (ec) { err = path_u8(x.to); break; }
            steps.push_back({1, x.to, fs::path()});
            mr_retry(ec, [&](std::error_code& e) { fs::rename(tmp, x.to, e); });
            if (ec) { err = path_u8(tmp); break; }
            steps.push_back({0, tmp, x.to});
        } else {
            mr_retry(ec, [&](std::error_code& e) { fs::rename(x.from, x.to, e); });
            if (ec) { err = path_u8(x.from); break; }
            steps.push_back({0, x.from, x.to});
        }
    }
    if (!err.empty()) {
        const int code = ec.value();   // Windows' own number of what stopped it (a report can name it)
        for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
            std::error_code e2;
            if (it->kind == 1) fs::create_directory(it->a, e2);
            else {
                fs::create_directories(it->a.parent_path(), e2);
                mr_retry(e2, [&](std::error_code& e) { fs::rename(it->b, it->a, e); });
            }
        }
        status_ = "Nothing moved: cannot move " + err + strfmt(" (Windows error %d: is the game running, or a file of it open?)", code);
        mods_read_at_ = -10;
        return;
    }
    if (!mr_same(m, gm)) {   // the studio's own names.txt of the folder it worked on (it wrote one into the mods folder it worked on
                             // up to S140); nothing else of that folder is taken away
        const fs::path nt = (r.self ? gm / m.filename() : m) / "names.txt";
        std::ifstream nf(nt);
        std::string first;
        std::getline(nf, first);
        nf.close();
        std::error_code e2;
        if (first.rfind("# Dino Crisis ME: every mesh of the game by name", 0) == 0) fs::remove(nt, e2);
    }
    for (const Mv& x : mv)   // the folders they left, when empty now (never the game's mods folder)
        for (fs::path q = x.from.parent_path(); mr_inside(q, gm); q = q.parent_path()) {
            std::error_code e2;
            if (!fs::is_directory(q, e2) || !fs::is_empty(q, e2) || e2) break;
            fs::remove(q, e2);
        }
    std::string stays;   // the folder the studio worked on, when something is left in it: named (the game does not read it)
    if (!r.self && !mr_same(m, gm) && fs::is_directory(m, ec)) {
        std::vector<fs::path> left;
        for (auto it = fs::directory_iterator(m, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) left.push_back(it->path());
        if (!left.empty()) stays = ". " + path_u8(m) + " stays with " + mr_names(left, m) + ": the game does not read it";
    }
    std::string werr;
    if (had_order && !mv.empty()) {   // their order and on/off: after the game's own, the merged rooms last
        PackSet ps;
        ps.scan(gm);
        std::set<std::wstring> moved;
        for (const Mv& x : mv) moved.insert(mr_low(x.to.filename().wstring()));
        std::vector<ModPack> keep, last;
        for (const ModPack& q : ps.packs)
            if (q.merged || is_merged_pack(q.dir)) last.push_back(q);
            else if (!moved.count(mr_low(u8path(q.dir).wstring()))) keep.push_back(q);
        for (const Mv& x : mv) {
            const int i = ps.find(path_u8(x.to.filename()));
            if (i < 0) continue;
            ModPack q = ps.packs[(size_t)i];
            q.on = x.on;
            keep.push_back(q);
        }
        keep.insert(keep.end(), last.begin(), last.end());
        ps.packs = keep;
        ps.save_order(werr);
    }
    const int n = (int)mv.size();
    mods_set(G, r.self ? path_u8(m.filename()) : set_.work);
    status_ = n ? strfmt("Moved %d package%s into %s: the game reads %s now", n, n == 1 ? "" : "s", G.c_str(), n == 1 ? "it" : "them")
                : "The studio works on " + G + " now: the game reads it";
    if (!werr.empty()) status_ += ". " + werr;
    status_ += stays;
}

std::string App::test_no_qs() {
    return "No quicksave in " + path_u8(ts_saves_of_) + " yet: press F10 once in that game, the test starts from it";
}

bool App::choose_game() {
    const fs::path g = test_game();
    const std::string start = !g.empty() ? path_u8(g.parent_path()) : exe_dir_;
    const std::string p = pick_game_dialog(win_, start);
    if (p.empty()) return false;
    set_.game = p;
    // no mods folder yet: the game's own (an installed game's mods, next to its DinoCrisisME.exe)
    std::error_code ec;
    const fs::path m = u8path(p).parent_path() / "mods";
    if (set_.mods.empty() && set_.base.empty() && fs::is_directory(m, ec)) {
        set_.mods = path_u8(m);
        door_in_stale();
    }
    save_settings();
    ts_scan(true);
    const std::string why = test_game_why();   // no mods folder yet: said (its row is lit)
    status_ = why.empty() ? "Test in game starts " + path_u8(u8path(p).filename()) : why;
    return true;
}

void App::folders_open() {
    show_folders_ = true;
    folders_front_ = true;
}

namespace {
const ImVec4 kOrangeT(1.0f, 0.62f, 0.25f, 1.0f);
// the end of a path that fits w (its start cut to "..."): the name and the folders nearest to it tell one path from another
std::string fit_tail(const std::string& s, float w) {
    if (ImGui::CalcTextSize(s.c_str()).x <= w) return s;
    for (size_t a = 1; a < s.size(); a++) {
        if (((unsigned char)s[a] & 0xC0) == 0x80) continue;   // inside a letter (UTF-8)
        const std::string t = "..." + s.substr(a);
        if (ImGui::CalcTextSize(t.c_str()).x <= w) return t;
    }
    return "...";
}
}  // namespace

// 11.11.2026 (S37n): Game and folders - a row each: what it is (its tooltip says more), where (the end of the path that fits, the
// whole of it under the mouse), Choose... and Open; under the game the quicksave its test starts from
void App::win_folders() {
    if (!show_folders_) return;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.22f), ImGuiCond_FirstUseEver,
                            ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(780, 0), ImGuiCond_FirstUseEver);
    if (folders_front_) {
        ImGui::SetNextWindowFocus();
        folders_front_ = false;
    }
    if (!ImGui::Begin("Game and folders###folders", &show_folders_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    win_esc(show_folders_);
    const std::string why = test_game_why();
    const fs::path game = test_game();
    std::error_code ec;
    const bool game_there = !game.empty() && fs::is_regular_file(game, ec);
    const bool has_mods = !set_.mods.empty() || !set_.base.empty();
    const int hot = why.empty() ? -1 : game_there ? 3 : 1;   // the row the test waits for: the game, else the mods folder
    bool chosen = false;
    const TsSave* qs = game_there ? test_save(&chosen) : nullptr;
    struct Row {
        const char *id, *name, *tip;
        std::string path, text, missing;   // the path (Open, the tooltip), what is shown, what is said when there is none
    };
    const std::string img = disc_.is_open() ? path_u8(disc_.image_path) : set_.image;
    const std::string gp = game.empty() ? std::string() : path_u8(game);
    const std::string mp = has_mods ? path_u8(mods_root()) : std::string();
    const std::string sp = set_.base.empty() ? std::string() : path_u8(source_root());
    // 15.11.2026 (S65, the audit's A2): the RoomBake folder too - it was asked for in Display only, with no way to choose another
    const fs::path bd = bake_dir();
    const std::string bp = bd.empty() ? std::string() : path_u8(bd);
    const ModsRead& mr = mods_read();   // 13.12.2026 (S127): does the game read the mods folder
    const Row rows[6] = {
        {"img", "Disc image", "The Dino Crisis disc the studio reads (.cue, .bin or .iso)", img, img, "Not chosen"},
        {"game", "Game",
         "Test in game starts it: DinoCrisisME.exe, or a .bat that starts the game.\n"
         "None chosen: DinoCrisisME.exe next to the mods folder",
         gp, set_.game.empty() && !gp.empty() ? gp + "   (next to the mods folder)" : gp, "Not chosen: DinoCrisisME.exe"},
        {"qs", "Quicksave",
         "The test starts from it (a copy) and walks through a door into the room: any quicksave, any room.\n"
         "Choose...: another one, and the bag, the weapons, flags",
         qs ? path_u8(qs->path) : std::string(), qs ? ts_save_label(*qs) + (chosen ? ", picked" : ", the newest") : std::string(),
         game_there ? "None in this game yet: press F10 once in it" : "-"},
        {"mods", "Mods folder", "Your mod is saved here, and the game the test starts reads it", mp, mp, "Not chosen"},
        {"src", "Source folder", "Export puts the game's files here: meshes, models, pictures, sounds", sp, sp, "Not chosen"},
        {"bake", "RoomBake folder",
         "The rooms' bakes the game reads: Edit Mesh's (display), Bake lights' (lights), and the game's export of a room.\n"
         "None chosen: the RoomBake folder beside the studio or above it.\n"
         "A studio with no RoomBake folder writes Edit Mesh's and Bake lights' into your mod (mods\\<package>\\bake)",
         bp, set_.bake.empty() && !bp.empty() ? bp + "   (found near the studio)" : bp, "Not chosen"},
    };
    int choose = -1, open = -1;
    const ImGuiStyle& st = ImGui::GetStyle();
    const float wb = ImGui::CalcTextSize("Choose...").x + ImGui::CalcTextSize("Open").x + st.FramePadding.x * 4 + st.ItemSpacing.x;
    if (ImGui::BeginTable("##fold", 3, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("##n", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("RoomBake folder").x + st.ItemSpacing.x);
        ImGui::TableSetupColumn("##p", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##b", ImGuiTableColumnFlags_WidthFixed, wb);
        for (int i = 0; i < 6; i++) {
            const Row& r = rows[i];
            const bool lit = i == hot;   // what the test waits for: its row
            ImGui::PushID(r.id);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(r.name);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r.tip);
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            if (r.text.empty()) {
                if (r.missing == "-") ImGui::TextDisabled("%s", "-");
                else ImGui::TextColored(kOrangeT, "%s", r.missing.c_str());
                if (lit && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", why.c_str());
            } else {
                const std::string fit = fit_tail(r.text, ImGui::GetContentRegionAvail().x);
                const bool mlit = i == 3 && mr.st != 0;   // (S127) a mods folder the game does not read
                if (lit || mlit) ImGui::TextColored(kOrangeT, "%s", fit.c_str());
                else ImGui::TextUnformatted(fit.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (lit ? r.path + "\n" + why : mlit ? r.path + "\n" + mr.line : r.path).c_str());
            }
            ImGui::TableNextColumn();
            if (lit ? primary_button("Choose...", true) : ImGui::Button("Choose...")) choose = i;
            ImGui::SameLine();
            ImGui::BeginDisabled(r.path.empty());
            if (ImGui::Button("Open")) open = i;
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", "Its folder in Explorer");
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    // 13.12.2026 (S127, GitHub issue 39): a mods folder the game does not read, or packages in it too deep - said under the rows;
    // inside the game's mods folder one click puts the packages (and the studio) right into it
    bool move = false;
    if (mr.st) {
        ImGui::Spacing();
        ImGui::TextColored(kOrangeT, "%s", mr.line.c_str());
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(mr.tip.c_str());
        ImGui::PopTextWrapPos();
        if (mr.fix) {
            const int n = (int)mr.deep.size();
            const std::string lb = n ? strfmt("Move %d package%s into the game's mods folder", n, n == 1 ? "" : "s")
                                     : std::string("Work in the game's mods folder");
            if (primary_button(lb.c_str(), job_ == nullptr)) move = true;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", (n ? "Into " + path_u8(mr.game_mods) + ": the folders are renamed, nothing is copied or written over" +
                                                 (mr.inside ? std::string(".\nThen the studio works on that folder") : std::string())
                                           : "The studio saves into " + path_u8(mr.game_mods) + " then: the game reads it")
                                            .c_str());
        }
    }
    ImGui::End();
    if (move) mods_read_move();
    // what was clicked, once the window is drawn (a new image reads everything again)
    if (choose == 0) {
        const std::string p = pick_image_dialog(win_);
        if (!p.empty()) open_image(p);
    } else if (choose == 1) choose_game();
    else if (choose == 2) show_tstate_ = true;
    else if (choose == 3) choose_mods();
    else if (choose == 4) choose_base();
    else if (choose == 5) {   // (S65) as Display's own Choose...: the bakes are read again, from the new folder
        const std::string p = pick_folder_dialog(win_, "The RoomBake folder (the game's export, the studio's bakes)", exe_dir_);
        if (!p.empty()) {
            set_.bake = p;
            save_settings();
            disp_t_ = -1;
            yours_dirty_ = true;
        }
    }
    if (open >= 0) {
        fs::path p = u8path(rows[open].path);
        if (open >= 3) fs::create_directories(p, ec);   // a folder: itself (made if it is not there yet)
        else p = p.parent_path();                        // a file: the folder it is in (opening it would start it)
        open_in_explorer(p);
    }
}

void App::test_launch(const DiscFile* f, const DoorIn& di, const std::string& said) {
    // 11.11.2026 (S37n): the game chosen in Game and folders (an .exe, or a .bat that starts it), else DinoCrisisME.exe next to the
    // mods folder
    if (const std::string why = test_game_why(); !why.empty()) {
        status_ = why;
        folders_open();
        return;
    }
    std::error_code ec;
    const fs::path game = fs::absolute(test_game(), ec), dir = game.parent_path();
    // 09.11.2026 (S26): the quicksave (the picked one, else the newest; 11.11.2026, S37n: of any stage) copied with the test's
    // state (the bag, the weapons, the flags: ui_tstate.cpp) into studio_test.dcss next to it, its .story with it
    // 13.12.2026 (S124, MODES_SPEC 9): no room - the game mode's NEW GAME (DC_TEST_MODE alone: no quicksave, no room asked)
    const bool newgame = !f;
    if (newgame && !mode_on()) return;
    fs::path copy;
    std::string err;
    if (!newgame && !test_prepare(f, copy, err)) {
        status_ = err;
        return;
    }
    // the game's environment: ours on top of the studio's
    std::vector<std::pair<std::wstring, std::wstring>> add;
    if (!newgame)
        add = {
            {L"DC_SS_FILE", copy.wstring()},
            {L"DC_TEST_ROOM", u8path(f->stem).wstring()},
            {L"DC_TEST_AT", std::to_wstring(di.x) + L"," + std::to_wstring(di.y) + L"," + std::to_wstring(di.z) + L"," + std::to_wstring(di.rot)},
            {L"DC_TEST_SCENE", std::to_wstring(di.scene)},
        };
    add.push_back({L"DC_BOOT_SCREENS", L"0"});
    // 11.11.2026 (S37n): the studio's mods folder, whichever game it is (the game reads DC_MODS_DIR; the dev's .bat sets its own
    // only when there is none)
    if (!set_.mods.empty() || !set_.base.empty()) add.push_back({L"DC_MODS_DIR", fs::absolute(mods_root(), ec).wstring()});
    // 13.12.2026 (S124, MODES_SPEC 9): working in a game mode - the game turns it on (its layers, its settings): DC_TEST_MODE with
    // its id; his studio's modes are beside his mods (DevMod\modes), so DC_MODES_DIR too (a public one's are packages of mods)
    if (mode_on()) {
        add.push_back({L"DC_TEST_MODE", u8path(mode_.id).wstring()});
        if (modes_root() != mods_root() && !modes_root().empty()) add.push_back({L"DC_MODES_DIR", fs::absolute(modes_root(), ec).wstring()});
    }
    // 12.11.2026 (S40): New light (Test in game state) - the new light in the test's game. The dev's .bat sets both to 0 (1.07)
    // only when they are not set; off - nothing given: the light the game is set to
    ts_load();
    if (ts_.light) {
        add.push_back({L"DC_LIGHTS_JSON", L"1"});
        add.push_back({L"DC_ROOM_RELIGHT", L"1"});
    }
    std::wstring env;
    {
        wchar_t* blk = GetEnvironmentStringsW();
        for (const wchar_t* p = blk; p && *p; p += wcslen(p) + 1) {
            const std::wstring kv = p;
            const size_t eq = kv.find(L'=', 1);
            bool ours = false;
            for (auto& a : add) if (eq != std::wstring::npos && !_wcsicmp(kv.substr(0, eq).c_str(), a.first.c_str())) ours = true;
            if (!ours) { env += kv; env.push_back(L'\0'); }
        }
        if (blk) FreeEnvironmentStringsW(blk);
        for (auto& a : add) { env += a.first + L"=" + a.second; env.push_back(L'\0'); }
        env.push_back(L'\0');
    }
    // 11.11.2026 (S37n): a .bat or .cmd through cmd.exe, its own window hidden (the game's window shows); an .exe as it is
    const std::string ext = upper(path_u8(game.extension()));
    const bool bat = ext == ".BAT" || ext == ".CMD";
    std::wstring app = game.wstring(), cmd = L"\"" + game.wstring() + L"\"";
    if (bat) {
        wchar_t cs[MAX_PATH] = {0};
        const DWORD n = GetEnvironmentVariableW(L"ComSpec", cs, MAX_PATH);
        app = n > 0 && n < MAX_PATH ? std::wstring(cs) : std::wstring(L"C:\\Windows\\System32\\cmd.exe");
        cmd = L"\"" + app + L"\" /d /s /c \"" + cmd + L"\"";
    }
    // --test-dry, and any checking run (--shot): what would start the game is written down and nothing is started - a check
    // never starts the player's game
    if (!test_dry_.empty() || !shot_path.empty()) {
        auto u8 = [](const std::wstring& w) { return path_u8(fs::path(w)); };
        std::string s = "app: " + u8(app) + "\ncmd: " + u8(cmd) + "\ncwd: " + path_u8(dir) + "\n";
        for (auto& a : add) s += "env: " + u8(a.first) + "=" + u8(a.second) + "\n";
        write_text(!test_dry_.empty() ? u8path(test_dry_) : u8path(shot_path + ".test_dry.txt"), s);
        status_ = said + " (a check: not started)";
        return;
    }
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(app.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT | (bat ? CREATE_NO_WINDOW : 0), &env[0],
                        dir.wstring().c_str(), &si, &pi)) {
        status_ = "cannot start " + path_u8(game);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    const std::string st = newgame ? std::string() : ts_summary();   // 09.11.2026 (S26): and with what (S124: a NEW GAME - its start)
    status_ = st.empty() ? said
                         : said + ", state: " + st + (ts_skipped_ ? strfmt(" (%d flags are not in the quicksave)", ts_skipped_) : std::string());
}

// --mods-read-probe <log> (13.12.2026, S127; with --shot; its folders beside the log, made by probe_s127.py: g1 - a game (an empty
// DinoCrisisME.exe) with mods\Keep, mods\HD\TestHD39 (a picture of Regina changed), mods\HD\OffPack, HD's load_order.txt (-OffPack)
// and names.txt; other\mods, lonely\mods; g2\run.bat setting DC_MODS_DIR to devmods, devmods\HD2\P3; his.txt - his game and mods
// folder, only read): the state of a mods folder inside the game's (issue 39), Move (a name taken, then moved: the order, on and
// off, the folder left), packages deeper in the game's mods folder (a box of the same name), Rebuild mod in a folder the game does
// not read (the line, the report, index.txt) and after Move, another folder, Work in it, no game, a .bat's DC_MODS_DIR, Choose...'s
// folder, his own settings. Only the probe's folders are written
void App::mods_read_probe() {
    static int step = 0, pass = 0, fail = 0;
    static std::string log, k_game, k_mods, k_work;
    const int n = ++mr_probe_n_;
    if (n < 0) return;
    const fs::path out = u8path(mr_probe_), dir = out.parent_path(), g1 = dir / "g1", gm1 = g1 / "mods", hd = gm1 / "HD";
    auto say = [&](const std::string& s) { log += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        (ok ? pass : fail)++;
        say(std::string(ok ? "OK    " : "FAIL  ") + what);
    };
    auto finish = [&]() {
        set_.game = k_game;
        set_.mods = k_mods;
        set_.work = k_work;
        show_folders_ = false;
        show_packs_ = false;
        packs_rescan();
        mods_read_at_ = -10;
        say(strfmt("\nPASS %d, FAIL %d", pass, fail));
        write_text(out, log);
        mr_probe_n_ = -1000;
    };
    auto has = [](const fs::path& p) {
        std::error_code ec;
        return fs::exists(p, ec);
    };
    auto look = [&]() {
        mods_read_at_ = -10;
        return mods_read();   // a copy
    };
    auto names = [](const ModsRead& r) {
        std::string s;
        for (const fs::path& p : r.deep) s += (s.empty() ? "" : ",") + path_u8(p.filename());
        return s;
    };
    auto order = [](const fs::path& m) {
        std::string s;
        for (const auto& po : pack_order(m)) s += (s.empty() ? "" : " ") + std::string(po.second ? "" : "-") + po.first;
        return s;
    };
    auto use = [&](const fs::path& game, const fs::path& mods, const std::string& work) {
        set_.game = game.empty() ? std::string() : path_u8(game);
        set_.mods = path_u8(mods);
        set_.work = work;
        packs_rescan();
    };
    auto file_text = [](const fs::path& p) {
        Bytes b;
        read_file(p, b);
        return std::string(b.begin(), b.end());
    };
    if (n > 30000) {
        say("timed out at step " + std::to_string(step));
        finish();
        return;
    }
    if (n < 10 || job_) return;   // a build: the next step once it is done
    std::error_code ec;
    if (step == 0) {
        k_game = set_.game;
        k_mods = set_.mods;
        k_work = set_.work;
        say("mods read probe: " + path_u8(dir));
        // A: the studio on <game>\mods\HD, no game chosen (issue 39)
        use(fs::path(), hd, "TestHD39");
        ModsRead r = look();
        check(r.st == 1 && r.fix && r.inside && !r.reads && mr_same(r.game_mods, gm1) && names(r) == "OffPack,TestHD39",
              strfmt("A <game>\\mods\\HD: st %d, reads %d, the game's mods ", r.st, (int)r.reads) + path_u8(r.game_mods) + ", deeper " +
                  names(r) + " | " + r.line);
        say("      | " + r.tip);
        // B: a name the game's mods folder has already - nothing moved
        fs::create_directories(gm1 / "OffPack", ec);
        mods_read_move();
        check(status_.rfind("Nothing moved: ", 0) == 0 && status_.find("OffPack") != std::string::npos && has(hd / "OffPack" / "mod.json") &&
                  has(hd / "TestHD39" / "mod.json") && mr_same(u8path(set_.mods), hd),
              "B a name taken: " + status_);
        fs::remove(gm1 / "OffPack", ec);
        // C: Move - right into <game>\mods, their order and on/off, HD keeps its own files, the studio on <game>\mods
        mods_read_move();
        r = look();
        check(status_.rfind("Moved 2 packages into ", 0) == 0 && status_.find(" stays with load_order.txt, names.txt: ") != std::string::npos &&
                  has(gm1 / "OffPack" / "mod.json") && has(gm1 / "TestHD39" / "characters") &&
                  !has(hd / "OffPack") && !has(hd / "TestHD39") && has(hd / "names.txt") && mr_same(u8path(set_.mods), gm1) &&
                  set_.work == "TestHD39" && r.st == 0 && r.reads,
              "C Move: " + status_ + " | work " + set_.work + strfmt(", st %d", r.st));
        check(order(gm1) == "Keep -OffPack TestHD39", "C the game's order: " + order(gm1));
        step = 1;
        return;
    }
    if (step == 1) {   // E: packages deeper in the game's mods folder itself, one in a box of its own name
        fs::create_directories(gm1 / "Box" / "Pkg2", ec);
        write_text(gm1 / "Box" / "Pkg2" / "mod.json", "{\"name\": \"Pkg2\"}\n");
        fs::create_directories(gm1 / "Zed" / "Zed", ec);
        write_text(gm1 / "Zed" / "Zed" / "mod.json", "{\"name\": \"Zed\"}\n");
        write_text(gm1 / "Zed" / "Zed" / "a.txt", "a\n");
        ModsRead r = look();
        check(r.st == 1 && r.fix && !r.inside && r.reads && names(r) == "Pkg2,Zed", strfmt("E deeper in the game's mods: st %d, ", r.st) + names(r) + " | " + r.line);
        mods_read_move();
        r = look();
        check(has(gm1 / "Pkg2" / "mod.json") && has(gm1 / "Zed" / "mod.json") && has(gm1 / "Zed" / "a.txt") && !has(gm1 / "Zed" / "Zed") &&
                  !has(gm1 / "Box") && !has(gm1 / "Zed.dcme_move") && r.st == 0 && mr_same(u8path(set_.mods), gm1),
              "E Move: " + status_ + strfmt(" | st %d", r.st));
        check(order(gm1) == "Keep -OffPack TestHD39 Pkg2 Zed", "E the game's order: " + order(gm1));
        step = 2;
        return;
    }
    const fs::path hd2 = gm1 / "HD2", tb = hd2 / "TestB";
    if (step == 2) {   // D: Rebuild mod in a folder the game does not read
        fs::create_directories(hd2, ec);
        fs::copy(gm1 / "TestHD39", tb, fs::copy_options::recursive, ec);
        fs::remove_all(tb / "textures", ec);
        use(fs::path(), hd2, "TestB");
        const ModsRead r = look();
        check(r.st == 1 && !r.reads && names(r) == "TestB", strfmt("D <game>\\mods\\HD2 with TestB: st %d, reads %d", r.st, (int)r.reads));
        show_folders_ = true;   // Game and folders and Mod packages drawn with it: the line, Move
        show_packs_ = true;
        start_convert();
        step = 3;
        return;
    }
    if (step == 3) {
        bool said = false, idx_line = false;
        for (const std::string& l : conv_.lines) {
            said = said || l.rfind("mods folder: the game does not read", 0) == 0;
            idx_line = idx_line || l.rfind("textures: index.txt lists", 0) == 0;
        }
        const std::string idx = file_text(tb / "textures" / "index.txt");
        check(status_.find("does not read") != std::string::npos && said && idx_line && idx.find("../characters/regina/tp008e") != std::string::npos,
              "D Rebuild mod: " + status_ + strfmt(" | report: the folder's line %d, index.txt's line %d, index.txt %d bytes", (int)said, (int)idx_line, (int)idx.size()));
        for (const std::string& l : conv_.lines)
            if (l.rfind("textures:", 0) == 0 || l.rfind("mods folder:", 0) == 0) say("      | " + l);
        mods_read_move();
        check(has(gm1 / "TestB" / "textures" / "index.txt") && !has(hd2) && status_.find(" stays with ") == std::string::npos &&
                  mr_same(u8path(set_.mods), gm1) && set_.work == "TestB",
              "D Move (the studio's names.txt of HD2 goes, HD2 with it): " + status_ + " | work " + set_.work);
        start_convert();
        step = 4;
        return;
    }
    // step 4
    bool said = false;
    for (const std::string& l : conv_.lines) said = said || l.rfind("mods folder:", 0) == 0;
    check(status_.find("does not read") == std::string::npos && !said && !conv_.errors, "D Rebuild mod after Move: " + status_);
    show_folders_ = false;
    show_packs_ = false;
    // F: another folder - the chosen game reads its own
    use(g1 / "DinoCrisisME.exe", dir / "other" / "mods", "");
    ModsRead r = look();
    check(r.st == 2 && !r.reads && !r.fix && mr_same(r.game_mods, gm1), strfmt("F another folder: st %d | ", r.st) + r.line);
    // F2: a folder inside the game's mods with no package - Work in it
    fs::create_directories(gm1 / "EmptyHD", ec);
    use(g1 / "DinoCrisisME.exe", gm1 / "EmptyHD", "");
    r = look();
    check(r.st == 2 && r.fix && r.inside && r.deep.empty(), strfmt("F2 inside, nothing to move: st %d | ", r.st) + r.line);
    mods_read_move();
    check(mr_same(u8path(set_.mods), gm1) && has(gm1 / "EmptyHD") && look().st == 0, "F2 Work in it: " + status_);
    // G: no game beside the folder
    use(fs::path(), dir / "lonely" / "mods", "");
    r = look();
    check(r.st == 3 && !r.reads && r.game_mods.empty(), strfmt("G no game: st %d | ", r.st) + r.line);
    // H: a .bat that sets DC_MODS_DIR (a REM line of another folder not counted)
    if (!mr_env(L"DC_MODS_DIR").empty()) say("SKIP  H: the studio's own DC_MODS_DIR is set");
    else {
        use(dir / "g2" / "run.bat", dir / "devmods" / "HD2", "");
        r = look();
        check(r.st == 1 && r.inside && mr_same(r.game_mods, dir / "devmods") && names(r) == "P3",
              strfmt("H a .bat's DC_MODS_DIR: st %d, the game's mods ", r.st) + path_u8(r.game_mods) + ", deeper " + names(r));
    }
    // I: Choose...'s folder for the one picked
    use(fs::path(), dir / "lonely" / "mods", "");
    fs::create_directories(gm1 / "HD3" / "Pk", ec);
    write_text(gm1 / "HD3" / "Pk" / "mod.json", "{\"name\": \"Pk\"}\n");
    fs::create_directories(gm1 / "EmptyHD2", ec);
    std::string w;
    const bool i1 = mr_same(u8path(mods_pick(path_u8(g1), w)), gm1);
    const bool i2 = mr_same(u8path(mods_pick(path_u8(gm1 / "TestHD39"), w)), gm1) && w == "TestHD39";
    const bool i3 = mr_same(u8path(mods_pick(path_u8(gm1 / "EmptyHD2"), w)), gm1);
    const bool i4 = mr_same(u8path(mods_pick(path_u8(gm1 / "HD3"), w)), gm1 / "HD3");
    const bool i5 = mr_same(u8path(mods_pick(path_u8(dir / "other" / "mods"), w)), dir / "other" / "mods");
    check(i1 && i2 && i3 && i4 && i5, strfmt("I Choose...: the game's folder %d, a package in its mods %d, a folder in it %d, packages deeper %d, another %d",
                                             (int)i1, (int)i2, (int)i3, (int)i4, (int)i5));
    // L (26.12.2026, S198): folders made by hand, no mod.json - one with a folder of the game inside is read; one in a box of its own name is
    // too deep, and Move brings it up; the cheat packs, a folder switched off with "-", a room's folders hold none
    fs::remove_all(gm1 / "HD3", ec);   // (I's)
    for (const char* q : {"Hand/characters", "Twice/Twice/rooms", "_cheats/pack/characters", "-Away/pack/characters", "rooms/ST101/textures", "Empty3"})
        fs::create_directories(gm1 / q, ec);
    use(fs::path(), gm1, "Hand");
    r = look();
    check(r.st == 1 && r.reads && names(r) == "Twice" && set_.work == "Hand" && mr_same(work_root(), gm1 / "Hand"),
          strfmt("L by hand: st %d, reads %d, deeper ", r.st, (int)r.reads) + names(r) + ", work " + set_.work);
    mods_read_move();
    r = look();
    check(r.st == 0 && has(gm1 / "Twice" / "rooms") && !has(gm1 / "Twice" / "Twice") && has(gm1 / "_cheats" / "pack") && has(gm1 / "-Away" / "pack") &&
              set_.work == "Hand" && order(gm1) == "Keep -OffPack TestHD39 Hand Pkg2 TestB Twice Zed",
          "L Move: " + status_ + strfmt(" | st %d, the order: ", r.st) + order(gm1));
    const bool l1 = mr_same(u8path(mods_pick(path_u8(gm1 / "Hand"), w)), gm1) && w == "Hand";
    const bool l2 = mr_same(u8path(mods_pick(path_u8(gm1 / "_cheats"), w)), gm1);
    use(g1 / "DinoCrisisME.exe", gm1 / "Hand", "");
    r = look();
    check(l1 && l2 && r.st == 0 && r.reads, strfmt("L Choose...: a folder by hand %d, _cheats %d; as the mods folder itself: st %d", (int)l1, (int)l2, r.st));
    // K: his own settings (his.txt: his game, his mods folder - only read, nothing of his scanned but by mods_read)
    std::string his = file_text(dir / "his.txt");
    const size_t nl = his.find('\n');
    if (nl == std::string::npos) say("SKIP  K: no his.txt");
    else {
        std::string hg = his.substr(0, nl), hm = his.substr(nl + 1);
        while (!hg.empty() && strchr("\r\n", hg.back())) hg.pop_back();
        while (!hm.empty() && strchr("\r\n", hm.back())) hm.pop_back();
        set_.game = hg;
        set_.mods = hm;
        set_.work.clear();
        r = look();
        check(r.st == 0 && r.reads && mr_same(r.game_mods, u8path(hm)), strfmt("K his settings: st %d, the game reads ", r.st) + path_u8(r.game_mods));
    }
    finish();
}

}  // namespace dc
