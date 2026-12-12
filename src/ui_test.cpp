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
                }
            }
        }
        std::lock_guard<std::mutex> lk(door_in_mu_);
        if (gen == door_in_gen_) {   // the rooms changed while it read: thrown away, read again (frame)
            door_in_ = std::move(m);
            door_in_ready_ = true;
        }
        door_in_busy_ = false;
    });
}

void App::door_in_stale() {
    std::lock_guard<std::mutex> lk(door_in_mu_);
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
    if (!r.f || r.f->cat != "rooms") return;
    // 11.11.2026 (S37n): what keeps the game from starting is said first, before a save or a build - no game (Game and folders
    // opens), no quicksave of it yet (the test starts from one: F10 once in that game)
    if (const std::string why = test_game_why(); !why.empty()) {
        status_ = why;
        folders_open();
        return;
    }
    ts_scan(true);
    if (!test_save()) {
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
    } else if (!r.here && !door_in_ready_.load()) status_ = T("Finding the doors of the rooms...", "Ищу двери комнат...");
}

void App::test_run(const TestReq& r) {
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
    if (!hit && !npick) return;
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
    } else if (hit) {
        ImGui::MenuItem(lbl, nullptr, false, false);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", tex_hit_.kind == 4   ? T("An enemy: its textures are under its model in the tree", "Враг: его текстуры - под его моделью в дереве")
                                    : tex_hit_.kind == 3 ? T("The item box: its textures are in CORE.DAT", "Коробка предмета: её текстуры - в CORE.DAT")
                                                         : T("No texture of the room here", "Здесь нет текстуры комнаты"));
    }
    // 10.11.2026 (S37, the player: "a polygon, when clicked, shows where it is and its UV unwrap... or just assign the texture
    // picked"): its texture and its unwrap (ui_polyuv.cpp) - a polygon of the room mesh (the room, a piece, an item's model)
    const bool poly_ok = npick > 0 || (hit && tex_hit_.kind <= 2 && tex_hit_.group != 0xFFFF && tex_hit_.rec != 0 && tex_hit_.mesh >= 0);
    if (ImGui::MenuItem("Polygon texture...", npick > 0 ? strfmt("%d picked", npick).c_str() : nullptr, false, poly_ok)) poly_open();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", !poly_ok ? "Not a polygon of this room's mesh"
                                : disp   ? "The picked polygons as one: a texture put from its strip goes on all of them as one unwrap,\n"
                                           "the others stay as they are. Pick others with it open: it shows them"
                                         : "This polygon's texture and its unwrap: pick a texture, drag the polygon over it");
    // 11.11.2026 (S38b): Display - the picked deleted (Hide; Del and Edit > Delete do the same)
    if (disp && npick > 0) {
        if (ImGui::MenuItem(strfmt("Delete %d picked", npick).c_str(), "Del")) act_ask('X');
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hidden (Hide): in the game too, by the bake. Ctrl+Z - back");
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
    if (g.empty()) return "No game for Test in game: choose it in Game and folders (DinoCrisisME.exe or the dev's .bat)";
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

// 15.11.2026 (S67, the audit's B10): the folder the chosen game takes its rooms' bakes from - what its code does with no
// setting is ..\..\RoomBake from its launch folder (pt_renderer.c: DC_ROOM_BAKE_DIR, else ..\..\RoomBake\display); a .bat that
// sets DC_ROOM_BAKE_DIR itself, or the studio's own environment (the game gets it) - that folder. The same folder as the
// studio's RoomBake: the game reads what Display and Bake lights write. An installed game has no such folder: it keeps the bakes
// it was built with. 10.12.2026 (S116): a studio with no RoomBake (the public one) writes them into the mod (mods\<package>\bake) -
// the dev game takes those through its view of the mods (DC_MODS_DIR), an installed game does not read them yet. Looked at again
// every 5 s (a .bat is read for it).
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
        } else if (bd.empty()) {   // (S116) a public studio: the rooms' bakes into the mod
            st = 2;
            say = "Save in Edit Mesh and Bake lights write the rooms' bakes into your mod (mods\\<package>\\bake).\n"
                  "An installed game keeps the bakes it was built with: it does not read the bakes of mods yet";
        } else {
            const fs::path dir = fs::absolute(g, ec).parent_path();
            std::string named;   // DC_ROOM_BAKE_DIR, when something sets it
            if (const char* e = std::getenv("DC_ROOM_BAKE_DIR"); e && *e) named = e;
            const std::string ext = upper(path_u8(g.extension()));
            if (named.empty() && (ext == ".BAT" || ext == ".CMD")) {
                std::ifstream f(g);
                std::string ln;
                while (std::getline(f, ln)) {
                    const std::string u = upper(ln);
                    const size_t a = u.find_first_not_of(" \t@");
                    if (a == std::string::npos || u.compare(a, 3, "REM") == 0 || u.compare(a, 2, "::") == 0) continue;
                    const size_t k = u.find("DC_ROOM_BAKE_DIR=");
                    if (k == std::string::npos || u.find("SET ") == std::string::npos || u.find("SET ") > k) continue;
                    std::string v = ln.substr(k + 17);
                    while (!v.empty() && strchr(" \t\r\n\"", v.back())) v.pop_back();
                    const size_t p0 = upper(v).find("%~DP0");
                    if (p0 != std::string::npos) v = v.substr(0, p0) + path_u8(dir) + "\\" + v.substr(p0 + 5);
                    if (!v.empty() && v.find('%') == std::string::npos) named = v;
                }
            }
            fs::path root = dir / ".." / ".." / "RoomBake";
            if (!named.empty()) {
                const fs::path d = u8path(named);
                root = (d.is_absolute() ? d : dir / d).parent_path();
            }
            const bool same = fs::equivalent(root, bd, ec) && !ec;
            st = same ? 0 : 3;
            say = same ? path_u8(g.filename()) + " reads the bakes of " + path_u8(bd)
                       : path_u8(g.filename()) + " does not read " + path_u8(bd) +
                             "\nThe dev game reads the RoomBake folder two folders above it; an installed game keeps the bakes it was built with";
        }
    }
    if (tip) *tip = say;
    return st;
}

void App::game_reads_line(int page) {
    const ImVec4 warn(1.0f, 0.62f, 0.3f, 1);
    if (page == 2) {   // Collision: Save is a part of the room's file in the mod - every game reads it (S72: Bake collision is gone)
        ImGui::TextDisabled("%s", "Your game reads this after Save");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Save builds the room's file into your mod: the game reads it with the mod");
        return;
    }
    std::string tip;
    const int st = game_bake_state(&tip);
    if (page == 1 && st == 0) {   // Light sources: the dev game takes the lights of the mod and of RoomBake with its new light on only
        ts_load();
        if (ts_.light) ImGui::TextDisabled("%s", "Your game reads this in Test in game: New light is on");
        else ImGui::TextColored(warn, "%s", "Your game does not read this yet: New light is off");
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The game takes these lights only with its new light on.\n"
                                    "Test in game turns it on when New light is ticked (the arrow at Test in game);\n"
                                    "the game started by itself keeps the light it is set to");
        return;
    }
    if (st == 0) ImGui::TextDisabled("%s", "Your game reads this");
    else ImGui::TextColored(warn, "%s", st == 1 ? "No game chosen yet" : "Your game does not read this yet");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip.c_str());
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
        names_done_ = false;   // names.txt into it (as choose_mods)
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
    const Row rows[6] = {
        {"img", "Disc image", "The Dino Crisis disc the studio reads (.cue, .bin or .iso)", img, img, "Not chosen"},
        {"game", "Game",
         "Test in game starts it: DinoCrisisME.exe, or a .bat that starts the game (the dev's run_dc_hle.bat).\n"
         "None chosen: DinoCrisisME.exe next to the mods folder",
         gp, set_.game.empty() && !gp.empty() ? gp + "   (next to the mods folder)" : gp, "Not chosen: DinoCrisisME.exe or the dev's .bat"},
        {"qs", "Quicksave",
         "The test starts from it (a copy) and walks through a door into the room: any quicksave, any room.\n"
         "Choose...: another one, and the bag, the weapons, flags",
         qs ? path_u8(qs->path) : std::string(), qs ? ts_save_label(*qs) + (chosen ? ", picked" : ", the newest") : std::string(),
         game_there ? "None in this game yet: press F10 once in it" : "-"},
        {"mods", "Mods folder", "Your mod is saved here, and the game the test starts reads it", mp, mp, "Not chosen"},
        {"src", "Source folder", "Export puts the game's files here: meshes, models, pictures, sounds", sp, sp, "Not chosen"},
        {"bake", "RoomBake folder",
         "The rooms' bakes the dev game reads: Edit Mesh's (display), Bake lights' (lights), and the game's export of a room.\n"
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
                if (lit) ImGui::TextColored(kOrangeT, "%s", fit.c_str());
                else ImGui::TextUnformatted(fit.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (lit ? r.path + "\n" + why : r.path).c_str());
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
    ImGui::End();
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
    fs::path copy;
    std::string err;
    if (!test_prepare(f, copy, err)) {
        status_ = err;
        return;
    }
    // the game's environment: ours on top of the studio's
    std::vector<std::pair<std::wstring, std::wstring>> add = {
        {L"DC_SS_FILE", copy.wstring()},
        {L"DC_TEST_ROOM", u8path(f->stem).wstring()},
        {L"DC_TEST_AT", std::to_wstring(di.x) + L"," + std::to_wstring(di.y) + L"," + std::to_wstring(di.z) + L"," + std::to_wstring(di.rot)},
        {L"DC_TEST_SCENE", std::to_wstring(di.scene)},
        {L"DC_BOOT_SCREENS", L"0"},
    };
    // 11.11.2026 (S37n): the studio's mods folder, whichever game it is (the game reads DC_MODS_DIR; the dev's .bat sets its own
    // only when there is none)
    if (!set_.mods.empty() || !set_.base.empty()) add.push_back({L"DC_MODS_DIR", fs::absolute(mods_root(), ec).wstring()});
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
    const std::string st = ts_summary();   // 09.11.2026 (S26): and with what
    status_ = st.empty() ? said
                         : said + ", state: " + st + (ts_skipped_ ? strfmt(" (%d flags are not in the quicksave)", ts_skipped_) : std::string());
}

}  // namespace dc
