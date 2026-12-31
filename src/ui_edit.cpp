// Правка комнаты прямо в приложении: тексты (любой длины), враги и предметы (поля, копия, убрать), скрипт целиком
// (script.txt). «Сохранить» кладёт файлы правок в mods\rooms\<ИМЯ>\ (texts.json, enemies.json, items.json, script.txt) и
// запускает «Сконвертировать всё»: игра берёт собранную комнату (скрипт пересобирается, script_edit.h). «Как в игре» —
// убрать файл правок. Правки, сохранённые раньше, подхватываются из mods при открытии комнаты.
#include <imgui.h>
#include <imgui_internal.h>   // 02.11.2026 (b2 fixes): RenderColorComponentMarker (the axes of a group's place); b2b_wording: TempInputIsActive (its drag)

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <sstream>

#include "i18n.h"
#include "pieces.h"
#include "placement.h"
#include "script_edit.h"
#include "species.h"
#include "twosided.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

static int str_resize(ImGuiInputTextCallbackData* d) {
    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        std::string* s = (std::string*)d->UserData;
        s->resize((size_t)d->BufTextLen);
        d->Buf = (char*)s->c_str();
    }
    return 0;
}
static bool input_str(const char* id, std::string& s, ImVec2 size, bool multiline = true) {
    const ImGuiInputTextFlags fl = ImGuiInputTextFlags_CallbackResize;
    if (multiline) return ImGui::InputTextMultiline(id, (char*)s.c_str(), s.capacity() + 1, size, fl, str_resize, &s);
    return ImGui::InputText(id, (char*)s.c_str(), s.capacity() + 1, fl, str_resize, &s);
}

fs::path App::room_mods_dir(const DiscFile& f) const { return work_root() / "rooms" / u8path(f.stem); }   // 10.10: or the package

static bool read_json_file(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return false;
    }
    return true;
}

// тексты комнаты: как в игре, поверх - texts.json из mods (31.10.2026: и после Save to mods страницы All texts)
void App::reload_room_texts(Loaded& L) {
    RoomEdit& E = L.ed;
    E.texts.clear();
    for (auto& s : L.c.room.strings) E.texts.push_back(s.text);
    auto lay = [&](const fs::path& p) {   // false - the file is there and does not read
        std::error_code ec;
        if (p.empty() || !fs::is_regular_file(p, ec)) return true;
        json j;
        if (!read_json_file(p, j) || !j.is_object() || !j.count("texts") || !j["texts"].is_array()) return false;
        for (auto& t : j["texts"]) {
            if (!t.is_object() || !t.count("index") || !t["index"].is_number_integer() || !t.count("text") || !t["text"].is_string()) continue;   // (S182) a wrong type threw
            const int i = t["index"].get<int>();
            if (i >= 0 && (size_t)i < E.texts.size()) E.texts[(size_t)i] = t["text"].get<std::string>();
        }
        return true;
    };
    lay(room_under_file(*L.c.file, "texts.json"));   // 13.12.2026 (S124): a game mode - the room's texts as the game has them under it
    E.texts_orig = E.texts;
    E.bad[0].clear();
    if (!lay(room_mods_dir(*L.c.file) / "texts.json")) part_bad(E, 0, "texts.json", std::string());
    E.dirty_texts = false;
    // 01.11.2026: what the work folder holds now - and where the next change starts from (the reload is not a step of undo)
    if (E.hist_on) {
        E.saved.texts = std::make_shared<const std::vector<std::string>>(E.texts);
        E.hist_now.texts = E.saved.texts;
    }
}

void App::ensure_edit(Loaded& L) {
    RoomEdit& E = L.ed;
    if (E.loaded || !L.c.is_room || !L.c.file) return;
    E.loaded = true;
    ensure_placement(L);
    const fs::path md = room_mods_dir(*L.c.file);
    reload_room_texts(L);
    json j;
    // враги и предметы: файл правок в mods (с копиями и убранными) или как в игре
    E.enemies = L.enemies;
    E.items = L.items;
    // 13.12.2026 (S124): a game mode - a file the mode has not got is the game's under it (room_file)
    std::error_code fec;
    for (int k = 1; k <= 2; k++) {   // (S182) a file that does not read says so (RoomEdit::bad)
        const char* name = k == 2 ? "items.json" : "enemies.json";
        const char* list = k == 2 ? "items" : "enemies";
        const fs::path p = room_file(*L.c.file, name);
        E.bad[k].clear();
        if (!fs::is_regular_file(p, fec)) continue;
        if (read_json_file(p, j) && j.is_object() && j.count(list) && j[list].is_array()) (k == 2 ? E.items : E.enemies) = j[list];
        else part_bad(E, k, name, std::string());
    }
    // скрипт
    E.script.clear();
    {
        Bytes b;
        if (read_file(md / "script.txt", b)) E.script.assign(b.begin(), b.end());
    }
    ScriptImage im;
    std::string err;
    if (script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, im, err)) E.script_orig = script_to_text(im, L.c.file->stem);
    {   // (S124) a game mode: the script as the game has it under the mode is the room's "as in the game"
        Bytes b;
        const fs::path u = room_under_file(*L.c.file, "script.txt");
        if (!u.empty() && read_file(u, b)) E.script_orig.assign(b.begin(), b.end());
    }
    if (E.script.empty()) E.script = E.script_orig;
    E.pieces = room_pieces(L.c, E.script);   // 06.10.2026: placed pieces - from the script text (saved edits count)
    E.pieces_src = E.script;
    E.pieces_orig = room_pieces(L.c, E.script_orig);
    cams_load(L);   // 01.11.2026 (4.2.12): the camera records (ui_cams.cpp)
    coll_load(L);   // 01.11.2026 (4.2.13): the collision and the footstep zones (ui_coll.cpp)
    ccam_load(L);   // 08.11.2026 (S22g): the camera collision (ui_camcoll.cpp)
    lights_load(L);   // 09.11.2026 (S32): the light sources (ui_lights.cpp)
    polys_load(L);    // 10.11.2026 (S37): the polygons' textures (ui_polyuv.cpp)
    E.dirty_texts = E.dirty_enemies = E.dirty_items = E.dirty_script = E.dirty_pieces = E.dirty_cams = false;
    E.dirty_coll = E.dirty_steps = E.dirty_ccam = E.dirty_lights = E.dirty_polys = false;
    E.msg.clear();
    for (const std::string& b : E.bad)   // (S182) a file of the mod that does not read: said at once, over its page while it is so
        if (!b.empty()) {
            say_no(E, b);
            break;
        }
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): a script.txt of a newer Studio - this one may read it wrong or not at all; review:
    // the scenario and the pieces keep it as it is (a line over them says so), its text still edits
    E.script_newer = E.script != E.script_orig && script_text_format(E.script) > kScriptTextFormat;
    edit_saved(L, -1);   // 01.11.2026: the work folder holds all of it; undo starts here
}

// сохранить правку (что: 0 тексты, 1 враги, 2 предметы, 3 скрипт; 01.11.2026: 4 cameras, 5 collision, 6 footsteps) в mods и
// собрать (01.11.2026: build false - the caller
// builds once after all its parts; false back - not saved, E.msg says why)
bool App::save_edit(Loaded& L, int what, bool build) {
    RoomEdit& E = L.ed;
    if (set_.mods.empty() && !choose_mods()) return false;   // the game's mods folder
    const DiscFile& f = *L.c.file;
    const fs::path md = room_mods_dir(f);
    std::error_code ec;
    if (what != 7) fs::create_directories(md, ec);   // (S22g) the camera collision goes into collision\, not rooms\<room>
    std::string bak, bad;   // bad - what was said of the file there (again when the new one is not written)
    fs::path bad_p;
    if (what >= 0 && what < 10 && !E.bad[what].empty()) {   // 22.12.2026 (S182): the file there did not read - aside, nothing of it lost
        static const char* const files[10] = {"texts.json", "enemies.json", "items.json", "", "cameras.json", "collision.json", "footsteps.json", "", "lights.json",
                                              "polygon_uv.json"};
        fs::path p = md / files[what];
        if (what == 6 && !fs::exists(p, ec)) p = md / "triggers.json";
        if (*files[what] && fs::exists(p, ec)) {
            bak = put_aside(p);
            if (bak.empty()) {
                E.msg = "Not saved: " + path_u8(p.filename()) + " does not read and cannot be put aside";
                return false;
            }
            bad_p = p;
        }
        bad.swap(E.bad[what]);
    }
    bool ok = true;
    if (what == 0) {
        json arr = json::array();
        for (size_t i = 0; i < E.texts.size(); i++) arr.push_back({{"index", i}, {"text", E.texts[i]}});
        json j = {{"format", "dc-texts-1"}, {"room", f.stem},
                  {"about", "Texts of the room. \\n = new line, {#N} = game glyph N, {XXXX} = control code. Any length: the script is rebuilt."},
                  {"texts", arr}};
        ok = write_text(md / "texts.json", j.dump(1), WF_DISK);
    } else if (what == 1 || what == 2) {
        const bool it = what == 2;
        json j = it ? room_items_json(L.c) : room_enemies_json(L.c);
        // 01.11.2026: an enemy the scenario moved keeps the panel's own place in the file (the build takes the scenario's)
        j[it ? "items" : "enemies"] = it ? E.items : enemies_panel(E);
        ok = write_text(md / (it ? "items.json" : "enemies.json"), j.dump(1), WF_DISK);
    } else if (what == 3) {
        std::vector<ScriptAtom> atoms;
        ScriptImage im;
        std::string err;
        if (!script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, im, err) || !script_from_text(im, E.script, atoms, err)) {
            E.msg = std::string(T("Not saved: ", "Не сохранено: ")) + err;
            return false;
        }
        Bytes sec;
        if (!script_assemble(im, atoms, sec, err)) {
            E.msg = std::string(T("Not saved: ", "Не сохранено: ")) + err;
            return false;
        }
        ok = E.script == E.script_orig ? remove_gone(md / "script.txt") : write_text(md / "script.txt", E.script, WF_DISK);
    } else if (what == 4) ok = cams_save(L, md);   // 01.11.2026 (4.2.12): cameras.json
    else if (what == 5 || what == 6) ok = coll_save(L, md, what == 6);   // 01.11.2026 (4.2.13): collision.json, footsteps.json
    else if (what == 7) ok = ccam_save(L);   // 08.11.2026 (S22g): collision\<its name>.obj of the work package
    else if (what == 8) {   // 09.11.2026 (S32): lights.json
        ok = lights_save(L, md);
        // 21.12.2026 (S177, the game session for the player: ten rooms with his lights and no light map - "somewhere the maps are not
        // baked, though they were re-baked many times"): the lights Save wrote get their map for the game, asked on the room's Light
        // sources page (lights_bake_row: now when it shows, else when it shows next; a map the view leaves before its bake ends still
        // finishes and is written). DCME_MAP_ON_SAVE=0 - as before (Bake lights, Bake all lights)
        static const int on_save = [] {
            const char* e = std::getenv("DCME_MAP_ON_SAVE");
            return e && *e == '0' ? 0 : 1;
        }();
        if (ok && on_save && look_probe_.empty() && lights_probe_.empty() && fs::is_regular_file(md / "lights.json", ec))
            lm_want_.insert(L.c.file);
    }
    else if (what == 9) ok = polys_save(L, md);    // 10.11.2026 (S37): polygon_uv.json
    if (!ok) {
        if (!bad.empty()) {   // (S182, the review) the old file back in its place: it was the only one
            put_back(bad_p, bak);
            E.bad[what].swap(bad);
        }
        E.msg = "Not saved: the file does not go into " + path_u8(md) + " (the disk is full, or the file is held by another program)";
        return false;
    }
    edit_saved(L, what);
    E.msg = build ? T("Saved to mods, building...", "Сохранено в mods, сборка...") : T("Saved to mods", "Сохранено в mods");
    if (!bak.empty()) E.msg += "; the old file did not read: kept as " + bak;
    if (what == 8 && E.lights_clash) {   // 27.12.2026 (S204): lights_poll
        E.lights_clash = false;
        E.msg += "; the numbers changed outside the studio too are yours now";
    }
    if (build) start_convert();
    return true;
}

// 01.11.2026: only this part goes back as in the game (its file leaves mods); the unsaved changes of the other parts stay,
// and Undo brings this part back as it was (Save to mods writes it again)
void App::revert_edit(Loaded& L, int what, bool build) {
    RoomEdit& E = L.ed;
    const fs::path md = room_mods_dir(*L.c.file);
    std::error_code ec;
    static const char* files[10] = {"texts.json", "enemies.json", "items.json", "script.txt", "cameras.json", "collision.json", "footsteps.json", "",
                                    "lights.json", "polygon_uv.json"};
    const char* names[10] = {T("Texts as in the game", "тексты как в игре"), T("Actors as in the game", "враги как в игре"),
                            T("Items as in the game", "предметы как в игре"), T("Script as in the game", "скрипт как в игре"),
                            T("Cameras as in the game", "камеры как в игре"), T("Collision as in the game", "коллизия как в игре"),
                            T("Footsteps as in the game", "звук шагов как в игре"), "Camera collision as in the game",
                            "Light sources as in the game", "Polygon textures as in the game"};
    if (what == 7) ccam_remove(L);   // 08.11.2026 (S22g): its file is in collision\ of the work package, not in rooms\<room>
    else if (!remove_gone(md / files[what]) || (what == 6 && !remove_gone(md / "triggers.json"))) {   // (4.2.13) triggers.json: the old name of footsteps.json the build still reads
        E.msg = std::string("Not reverted: ") + files[what] + " is held by another program";   // (S182, the review) said gone, it was still built
        return;
    }
    if (what == 8) {
        fs::remove(md / "light.dclm", ec);   // (S182) its light map goes with it
        fs::remove(md / "shade.dcao", ec);   // (S199) and its contact shadows
    }
    E.bad[what].clear();
    if (what == 0) E.texts = E.texts_orig;
    else if (what == 1) {
        E.enemies = L.enemies;
        json j;   // 13.12.2026 (S124): a game mode - as the game has it under the mode
        if (read_json_file(room_under_file(*L.c.file, "enemies.json"), j) && j.count("enemies")) E.enemies = j["enemies"];
        E.scn_mirror.clear();
        if (E.scn_im_ok) scenario_view_sync(L);    // an enemy the scenario moves stands there again
    } else if (what == 2) {
        E.items = L.items;
        json j;   // (S124)
        if (read_json_file(room_under_file(*L.c.file, "items.json"), j) && j.count("items")) E.items = j["items"];
    }
    else if (what == 4) E.cams = E.cams_orig;   // 01.11.2026 (4.2.12)
    else if (what == 5) E.coll = E.coll_orig;   // 01.11.2026 (4.2.13)
    else if (what == 6) E.steps = E.steps_orig;
    else if (what == 7) E.ccam = E.ccam_orig;   // 08.11.2026 (S22g)
    else if (what == 8) {   // 09.11.2026 (S32); 12.11.2026 (S38h): the room's look with them
        E.lights = E.lights_orig;
        E.look = E.look_orig;
    }
    else if (what == 9) {                            // 10.11.2026 (S37)
        E.polys.clear();
        if (mode_on()) polys_load(L);                // 13.12.2026 (S124): a game mode - the ones the game has under the mode
    }
    else {
        E.script = E.script_orig;
        E.script_newer = false;
        E.pieces = room_pieces(L.c, E.script);
        E.pieces_src = E.script;
        E.scn_from.clear();
        if (E.scn_im_ok) scenario_sync(L);
    }
    edit_saved(L, what);
    E.hist_next = names[what];
    edit_view_refresh(L);
    if (what == 7) {   // (S22g) the game reads collision\ itself when it enters the room: nothing to build
        E.msg = "As in the game (its file is removed from mods)";
        return;
    }
    if (!build) {   // 09.11.2026 (S24): My mod's Revert - its file is in the Recycle Bin already, the build is its own
        E.msg = "As in the game (the change is removed from mods)";
        return;
    }
    E.msg = T("As in the game (the change is removed from mods), building...", "Как в игре (правка убрана из mods), сборка...");
    start_convert();
}

// the top of a room editor (08.11.2026, S17: its Save, Undo, Redo and Revert to game... are the header's - here what that Revert
// takes back; the message of a room editor is over its view, texts and the script's text keep it under the header)
void App::edit_bar(Loaded& L, int what, bool dirty) {
    static const char* files[10] = {"texts.json", "enemies.json", "items.json", "script.txt", "cameras.json", "collision.json", "footsteps.json",
                                    "camera collision", "lights.json", "polygon_uv.json"};
    // 08.11.2026 (S22g): the camera collision's file is collision\<its name> of the work package (ccam_load knows it)
    const bool have = what == 7 ? L.ed.ccam_mod : fs::exists(room_mods_dir(*L.c.file) / files[what]);
    // 08.11.2026 (S17, D3): Save, Undo, Redo and Revert to game... are the header's (one Save of every change, Ctrl+S); this part
    // of the room is what its Revert takes back
    revert_decl(files[what], have || dirty, reset_text(have, what == 7 ? L.ed.ccam_name.c_str() : files[what]), [this, &L, what] { revert_edit(L, what); });
    // 16.11.2026 (S70, the audit's B13): and what its To last save takes back
    revert_saved_decl(dirty, "The changes of this part of the room since the last save go.", [this, &L, what] { edit_to_saved(L, what); });
    if (what == 3) script_newer_line(L.ed);
    if (what >= 0 && what < 10 && !L.ed.bad[what].empty()) {   // (S182) its file in the mod does not read
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "%s", L.ed.bad[what].c_str());
        ImGui::PopTextWrapPos();
    }
    if (!L.ed.msg.empty() && (what < 0 || what >= 10 || L.ed.msg != L.ed.bad[what]) && (what == 0 || what == 3 || what >= 4)) {
        const bool no = L.ed.msg.rfind("Not ", 0) == 0 || L.ed.msg.rfind("Cannot ", 0) == 0 ||   // (S182) what did not go is orange
                        (!L.ed.msg_no.empty() && L.ed.msg == L.ed.msg_no);                       // (S204) and what say_no says, as over the view
        ImGui::PushTextWrapPos(0);
        if (no) ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "%s", L.ed.msg.c_str());
        else ImGui::TextDisabled("%s", L.ed.msg.c_str());
        ImGui::PopTextWrapPos();
    }
}

// 01.11.2026 (review: "Save looks the same with nothing to save; As in the game drops work without a word"): Save stands out only
// when there is something new; Revert to game... asks first. 08.11.2026 (S17, D3): one Save - every change, into the package the
// studio saves into, then one build (Ctrl+S)
bool App::save_button(int n, const std::string& names) {
    // 08.11.2026 (S18, D4): orange while there is something to save, else off as any button that is off (it was grey and took clicks)
    const bool r = primary_button(n ? strfmt(T("Save (%d)###hsave", "Сохранить (%d)###hsave"), n).c_str() : T("Save###hsave", "Сохранить###hsave"), n > 0);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", n ? (T("Every change into ", "Все правки в ") + work_label() + T(", then the build (Ctrl+S): ", ", затем сборка (Ctrl+S): ") +
                                     names).c_str()
                                  : T("Every change is saved", "Все правки сохранены"));
    return r && n > 0;
}

std::string reset_text(bool have, const char* file) {
    return have ? strfmt(T("%s leaves mods: this part of the room as in the game.", "%s уходит из mods: эта часть комнаты как в игре."), file)
                : std::string(T("The unsaved changes go: this part of the room as in the game.", "Несохранённые правки уходят: эта часть комнаты как в игре."));
}

void script_newer_line(const RoomEdit& E) {
    if (!E.script_newer) return;
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.3f, 1), "%s", T("script.txt is from a newer Studio: the scenario and the pieces only show it. Update the Studio to edit them.",
                                                            "script.txt из более новой студии: сценарий и части его только показывают. Обнови студию, чтобы править."));
    ImGui::PopTextWrapPos();
}

// ---------------------------------------------------------------- тексты
void App::view_texts(const FileContent& c) {
    Loaded* L = load(sel_.f);
    if (!L) return;
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    edit_bar(*L, 0, E.dirty_texts);
    // 08.11.2026 (S18, audit D11: one text field): each text as the game's texts read everywhere - its lines, the codes as boxes;
    // a click - its field (it was a field each, 50 px tall, with bare codes); the texts of codes only (voiced lines) under More,
    // by the game's text (a row does not jump while it is changed)
    ImGui::TextDisabled("%s", "Click a text to change it (Enter: a new line). The mouse on a box says what that code does.");
    std::vector<int> main_rows, more_rows;
    for (size_t i = 0; i < E.texts.size() && i < c.room.strings.size(); i++)
        (text_codes_only(i < E.texts_orig.size() ? E.texts_orig[i] : E.texts[i]) ? more_rows : main_rows).push_back((int)i);
    ImGui::BeginChild("txsheet", ImVec2(0, 0));
    auto rows = [&](const std::vector<int>& ids, const char* tid) {
        if (!ImGui::BeginTable(tid, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) return;
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 40);
        ImGui::TableSetupColumn("Text");
        for (int i : ids) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const bool changed = E.texts[i] != E.texts_orig[i];
            if (changed) ImGui::TextColored(ImVec4(1, 0.7f, 0.3f, 1), "%d*", i);
            else ImGui::TextDisabled("%d", i);
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            if (text_cell("##t", E.texts[i], ImGui::GetColorU32(changed ? ImVec4(1, 0.7f, 0.3f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_Text))))
                E.dirty_texts = true;
            ImGui::PopID();
        }
        ImGui::EndTable();
    };
    rows(main_rows, "texts");
    if (!more_rows.empty()) {
        const bool open = ImGui::TreeNode("##txmore", "More (%d): codes only", (int)more_rows.size());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Texts of the game's codes and spaces only: voiced lines (the voice speaks, the box shows nothing) and pauses");
        if (open) {
            rows(more_rows, "texts2");
            ImGui::TreePop();
        }
    }
    ImGui::EndChild();
}

// 08.11.2026 (S18, audit D11: one text field): a text as the game's texts read everywhere (its lines, the font's signs, the game's
// codes as boxes - the mouse on one says what it does); a click on it - its field with the codes as they are written ({XXXX};
// Enter: a new line), a click outside it - the text again. True when it changed
bool App::text_cell(const char* id, std::string& s, unsigned col) {
    ImGui::PushID(id);
    const ImGuiID me = ImGui::GetID("##tc");
    bool ch = false;
    if (tc_edit_ == me) {
        int lines = 1;
        for (char c : s) lines += c == '\n';
        if (tc_focus_) {
            ImGui::SetKeyboardFocusHere();
            tc_focus_ = false;
        }
        ch = input_str("##tce", s, ImVec2(-1, ImGui::GetTextLineHeight() * (lines + 1) + ImGui::GetStyle().FramePadding.y * 2));
        if (ImGui::IsItemDeactivated() || (!ImGui::IsItemActive() && !ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))
            tc_edit_ = 0;
    } else {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float aw = ImGui::GetContentRegionAvail().x, h = text_rich(s, col, false);
        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p, ImVec2(p.x + aw, p.y + h))) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                tc_edit_ = me;
                tc_focus_ = true;
            }
        }
    }
    ImGui::PopID();
    return ch;
}

// ---------------------------------------------------------------- скрипт
void App::view_script(const FileContent& c) {
    (void)c;
    Loaded* L = load(sel_.f);
    if (!L) return;
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    edit_bar(*L, 3, E.dirty_script);
    ImGui::TextDisabled("%s", T("Line = command (hex). Keep @XXXX. No @: a new command.",
                                "Строка = команда (hex). @XXXX не трогать. Без @: новая команда."));
    if (input_str("##script", E.script, ImVec2(-1, -1))) E.dirty_script = true;
}

// ---------------------------------------------------------------- враги и предметы (панель рядом с 3D)
static int jint(const json& e, const char* k, int def = 0) { return e.count(k) && e[k].is_number() ? e[k].get<int>() : def; }

// 06.10.2026: a new enemy is a plain ACTOR record (op 20) whatever its model came from (a roster or follower record): its
// kind, model and motions, a place of its own, its own death flag (make_new) - the build writes it so. 14.12.2026 (S132, the
// player: "all the dinosaurs added through the studio know about Regina when you come into the room; by default they should
// not know"): ai 0 - unaware at first, as the game's own (it was ai 1, hunting at once)
static void enemy_as_actor(json& c) {
    if (c.value("op", std::string("20")) == "20") return;
    json n;
    for (const char* k : {"kind", "kind_name", "variant", "model", "motions", "species", "copy_of"})
        if (c.count(k)) n[k] = c[k];
    n["op"] = "20";
    n["ai"] = 0;
    n["hp"] = 0;
    n["death_flag"] = 0;
    n["x"] = jint(c, "x"); n["y"] = jint(c, "y"); n["z"] = jint(c, "z"); n["rotation"] = jint(c, "rotation");
    c = n;
}

// 06.10.2026 (player: "let the item be turned - about all three axes"): an item's turn (x, y up, z; 4096 = 360) as the game
// shows it now - its section after the script's edits and the Studio's own (pieces.cpp), 0 without a model; a turn changed
// in the Studio stores all three (the build writes a TURN of the section with them)
static void item_rot(const Loaded& L, const json& items, const json& e, int r[3]) {
    r[0] = r[1] = r[2] = 0;
    int idx = -1;
    for (size_t k = 0; k < items.size(); k++) if (&items[k] == &e) idx = (int)k;
    for (auto& m : room_item_models(L.c, L.ed.script, items))
        if (m.value("index", -2) == idx) { r[0] = m.value("rx", 0) & 4095; r[1] = m.value("ry", 0) & 4095; r[2] = m.value("rz", 0) & 4095; return; }
    if (e.count("rx")) r[0] = e["rx"].get<int>() & 4095;
    if (e.count("ry")) r[1] = e["ry"].get<int>() & 4095;
    if (e.count("rz")) r[2] = e["rz"].get<int>() & 4095;
}
static void item_rot_set(json& e, const int r[3]) {
    e["rx"] = r[0] & 4095; e["ry"] = r[1] & 4095; e["rz"] = r[2] & 4095;
}

// 06.10.2026: человек в списке врагов — по имени персонажа (модель команды появления → ключ → каталог: Гейл, Рик…)
static std::string person_of(const Library& lib, const FileContent& c, const json& e) {
    if (!lib.ready.load() || e.value("kind_name", std::string()) != "human") return std::string();
    uint32_t addr = 0;
    try { addr = (uint32_t)std::stoul(e.value("model", std::string("0")), nullptr, 16); } catch (...) { return std::string(); }
    for (const ActorPart& a : c.actors) {
        if (a.block < 0 || a.block >= (int)c.blocks.size()) continue;
        const RamBlock& b = c.blocks[a.block];
        if (b.dest + a.model.hdr != addr) continue;
        const uint64_t k = actor_key_blk(b.data, b.dest, a.model.hdr);
        for (const LibActor& la : lib.actors)
            if (la.key == k && la.chr >= 0 && la.chr < (int)lib.chars.size() && !lib.chars[la.chr].en.empty()) {
                std::string n = T(lib.chars[la.chr].en.c_str(), lib.chars[la.chr].ru.c_str());
                if (!la.var_en.empty()) n += std::string(", ") + (g_lang == LANG_RU ? la.var_ru : la.var_en);
                return n;
            }
    }
    return std::string();
}

// 06.10.2026 (player: "an added enemy comes once; killed - never again; like items"; "hidden, quest... make them a choice"):
// a new copy gets its own flag at once (kept in its json - the same flag on every later build), an item is seen
int App::new_flag(bool enemy) {
    if (!flags_ready_.load()) return -1;
    const std::set<int> used = flags_used(enemy);
    for (int b = enemy ? 255 : flags_bits7_ - 1; b >= 1; b--)       // from the top: away from the game's own
        if (!used.count(b)) return b;
    return -1;
}

// 01.11.2026: the flags taken - the game's, every room saved in mods and its packages, the unsaved ones of this session (the
// strip of the room's limits counts the free ones the same way)
std::set<int> App::flags_used(bool enemy) {
    std::set<int> used = enemy ? flags45_ : flags7_;
    const char* key = enemy ? "death_flag" : "taken_flag";
    const char* arrk = enemy ? "enemies" : "items";
    std::error_code ec;
    // 01.11.2026 (review): what the rooms saved in mods and packages hold is read from disk again after a save, a build, a
    // change of packages or folder (lim_gen_) and every 10 s (a file edited by hand) - it was every frame of a drag
    const int w = enemy ? 1 : 0;
    if (fu_gen_[w] != lim_gen_ || ImGui::GetTime() - fu_t_[w] > 10.0) {
        fu_gen_[w] = lim_gen_;
        fu_t_[w] = ImGui::GetTime();
        std::set<int>& disk = fu_disk_[w];
        disk.clear();
        // 10.10: mods or the package the studio works in; 01.11.2026: and every other package, on or off - two packages never
        // give one flag (killed in one, the other's enemy would never come; it looked at the work folder only)
        std::vector<fs::path> roots = {work_root() / "rooms", mods_root() / "rooms"};
        if (!set_.mods.empty())   // a package (packs.h pack_folder; the list of the packages window may be old)
            for (auto& d : fs::directory_iterator(mods_root(), ec))
                if (d.is_directory(ec) && pack_folder(d.path())) roots.push_back(d.path() / "rooms");
        std::sort(roots.begin(), roots.end());
        roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
        for (const fs::path& rooms : roots) {
            if (!set_.mods.empty() && fs::is_directory(rooms, ec))       // new things of every room saved in mods
                for (auto& d : fs::directory_iterator(rooms, ec)) {
                    Bytes b;
                    if (!d.is_directory() || !read_file(d.path() / (std::string(arrk) + ".json"), b)) continue;
                    try {
                        json j = json::parse(b.begin(), b.end());
                        for (auto& e : j.at(arrk))
                            if (e.count("copy_of") && e.count(key) && e[key].is_number()) disk.insert(e[key].get<int>());
                    } catch (...) {
                    }
                }
            // 14.10.2026: enemies a scenario adds (new 0x20 lines "#N  20 ss kk vv DF ..." of script.txt; the unsaved ones below);
            // 01.11.2026 (review): and the items it adds (new lines "#N  28 zz 04 ...": the taken flag at +32)
            if (!set_.mods.empty() && fs::is_directory(rooms, ec))
                for (auto& d : fs::directory_iterator(rooms, ec)) {
                    Bytes b;
                    if (!d.is_directory() || !read_file(d.path() / "script.txt", b)) continue;
                    std::string line;
                    std::istringstream in(std::string(b.begin(), b.end()));
                    while (std::getline(in, line)) {
                        if (line.empty() || line[0] != '#') continue;
                        std::istringstream ls(line);
                        std::string lab, t;
                        std::vector<std::string> h;
                        ls >> lab;
                        while (h.size() < 34 && ls >> t && t[0] != ';') h.push_back(t);
                        if (enemy && h.size() >= 5 && h[0] == "20" && h[4].size() == 2) disk.insert((int)strtol(h[4].c_str(), nullptr, 16));
                        if (!enemy && h.size() >= 34 && h[0] == "28" && h[2] == "04" && h[32].size() == 2 && h[33].size() == 2)
                            disk.insert((int)strtol((h[33] + h[32]).c_str(), nullptr, 16));
                    }
                }
        }
    }
    used.insert(fu_disk_[w].begin(), fu_disk_[w].end());
    for (auto& kv : cache_) {
        if (!kv.second) continue;
        for (auto& a : kv.second->ed.scn_atoms) {
            if (a.old >= 0 || a.kind != ScriptAtom::OP) continue;
            if (enemy && a.b.size() >= 5 && a.b[0] == 0x20) used.insert(a.b[4]);
            if (!enemy && a.b.size() >= 34 && a.b[0] == 0x28 && a.b[2] == 4) used.insert(le16(&a.b[32]));
        }
    }
    for (auto& kv : cache_) {                                       // and the unsaved ones of this session
        if (!kv.second) continue;
        const json& arr = enemy ? kv.second->ed.enemies : kv.second->ed.items;
        if (!arr.is_array()) continue;
        for (auto& e : arr)
            if (e.count("copy_of") && e.count(key) && e[key].is_number()) used.insert(e[key].get<int>());
    }
    return used;
}

void App::make_new(json& c, bool items) {
    if (items) {
        c["hidden"] = "00000000";
        if (jint(c, "item", 0) == 0xFF || jint(c, "item", 0) == 0) c["item"] = 1;   // a hiding place copies as a real item
        if (c.count("item_name")) c["item_name"] = item_name(jint(c, "item", 1));    // 01.11.2026: the label of the json follows
        const int f = new_flag(false);
        if (f >= 0) c["taken_flag"] = f; else c.erase("taken_flag");               // the build picks one
    } else if (c.value("op", std::string()) == "20") {
        const int f = new_flag(true);
        if (f >= 0) c["death_flag"] = f; else c["death_flag"] = 0;                 // 0: the build picks one
    }
}

// ---------------------------------------------------------------- 06.10.2026: враг = вид (внешность), роль, характер
// Player: "sort the enemies by what they are: a scene one, or a mob you fight and can kill; two raptors that even look
// different - that is all the kinds; the variants into one plain choice". Measured: every raptor of the game is one model
// (21 bones, 300 triangles); the texture makes the two looks (stages 1-3 olive-green, stage 5 grey). A raptor of a scene
// (ST10D: 3 motions) given the hunting brain asks for motions its table has not - the model twists and flies; a fighter
// carries the full set (59-70). The variant of a raptor is a row of the attack table (0x8009AE48, rows 0..8): 0-2 never
// leap and wait longer, 3-5 leap now and then, 6-8 leap often; 9 and 10 are past the table (scene raptors).

// motions in a record's table (the table ends where the first motion begins). 06.10.2026: an entry that is a link
// {u32 another motion, u32 -1} does not count - every raptor table has 76 entries, a scene raptor's (ST10D) links all but
// 3 of them to those 3; counted as the library counts (library.cpp, LibSpecies::nmot)
static int table_motions(const FileContent& c, uint32_t tab) {
    auto rd32 = [&](uint32_t addr, uint32_t& v) {
        for (auto& b : c.blocks)
            if (addr >= b.dest && addr + 4 <= b.dest + b.data.size()) { v = le32(&b.data[addr - b.dest]); return true; }
        return false;
    };
    uint32_t first = 0;
    int n = 0;
    for (int i = 0; i < 300; i++) {
        uint32_t v = 0, w = 0;
        if (!rd32(tab + (uint32_t)i * 4u, v) || v < 0x80000000u || v >= 0x80200000u) break;
        if (i == 0) first = v;
        if (first && tab + (uint32_t)i * 4u >= first) break;
        if (rd32(v + 4u, w) && w == 0xFFFFFFFFu) continue;
        n++;
    }
    return n;
}

static std::string species_name(const Library& lib, const LibSpecies& s) {
    for (const LibActor& la : lib.actors)
        if (la.key == s.key && la.chr >= 0 && la.chr < (int)lib.chars.size() && !lib.chars[la.chr].en.empty()) {
            std::string n = T(lib.chars[la.chr].en.c_str(), lib.chars[la.chr].ru.c_str());
            if (!la.var_en.empty()) n += std::string(", ") + (g_lang == LANG_RU ? la.var_ru : la.var_en);
            return n;
        }
    // 06.10.2026 (player: "one is called Model, another Dinosaur - fix the names"): the catalog's name of the body (compsognathus,
    // dino = Therizinosaurus), not the kind's (small_creature had no label)
    if (!s.actor.empty()) {
        const std::string n = actor_label(s.actor);
        if (n != actor_label(std::string())) return n;   // a known body; people without a name of their own - by kind below
    }
    return s.kind_name.empty() ? strfmt("kind %d", s.kind) : actor_label(s.kind_name);
}

static const char* color_label(const std::string& c) {
    if (c == "green") return T("green", "зелёный");
    if (c == "grey") return T("grey", "серый");
    if (c == "brown") return T("brown", "бурый");
    if (c == "blue") return T("blue", "синий");
    if (c == "purple") return T("purple", "фиолетовый");
    if (c == "dark") return T("dark", "тёмный");
    return "";
}

// a record's look: its model in this room (or the kind it was given from another room) and the motions its table has
bool App::enemy_record_look(Loaded& L, const json& o, uint64_t& key, uint64_t& look, int& nmot) {
    key = look = 0;
    nmot = 0;
    uint32_t model = 0, tab = 0;
    try {
        model = (uint32_t)std::stoul(o.value("model", std::string("0")), nullptr, 16);
        tab = (uint32_t)std::stoul(o.value("motions", std::string("0")), nullptr, 16);
    } catch (...) { return false; }
    if (o.count("species") && o["species"].is_object()) {
        const std::string room = o["species"].value("room", std::string());
        for (auto& s : lib_.species)
            if (s.f && s.f->stem == room && strfmt("%08X", s.model) == o["species"].value("model", std::string()) &&
                strfmt("%08X", s.motions) == o["species"].value("motions", std::string())) {
                key = s.key; look = s.look; nmot = s.nmot;
                return true;
            }
        return false;
    }
    for (const ActorPart& a : L.c.actors) {
        if (a.block < 0 || a.block >= (int)L.c.blocks.size() || L.c.blocks[a.block].dest + a.model.hdr != model) continue;
        key = actor_key_blk(L.c.blocks[a.block].data, L.c.blocks[a.block].dest, a.model.hdr);
        auto& lk = look_cache_[std::make_pair(L.c.file, model)];
        if (!lk.first) { std::string col; model_look(L.c.vram, a.model, lk.second, col); lk.first = true; }
        look = lk.second;
        nmot = table_motions(L.c, tab);
        return true;
    }
    return false;
}

// 06.10.2026 (player: "where is adding any enemy to any room - only the raptor is there; where are the dinosaurs"): every
// kind of the game; a kind of another stage brings its stage's code on save (convert.cpp: a bank + the stage's table)
std::vector<App::EnemyLook> App::enemy_looks() {
    std::vector<EnemyLook> looks;
    if (lib_.ready.load())
        for (auto& s : lib_.species) {
            if (s.actor.empty() || s.kind < 0 || s.kind > 31) continue;
            EnemyLook* have = nullptr;
            for (auto& l : looks) if (l.kind == s.kind && l.key == s.key && l.look == s.look) have = &l;
            if (have) { if (s.nmot > have->full->nmot) have->full = &s; continue; }
            looks.push_back({s.kind, s.key, s.look, std::string(), &s});
        }
    for (auto& l : looks) {
        int same = 0, maxmot = 0;
        for (auto& o : looks) {
            same += o.kind == l.kind && o.key == l.key;
            if (o.kind == l.kind) maxmot = std::max(maxmot, o.full->nmot);   // the fullest set of the kind = a fighter's
        }
        l.name = species_name(lib_, *l.full);
        if (same > 1 && *color_label(l.full->color)) l.name += std::string(" (") + color_label(l.full->color) + ")";
        // 06.10.2026: a version with a scene's few motions (the T-rex of ST201 waits for its room's script) - marked
        if (l.kind != 1 && l.full->nmot * 2 < maxmot) l.name += T(" (scene)", " (сцена)");
    }
    return looks;
}

// take a look with a role: the room's own model and motions when they serve (a fighter needs a full set), else the look's
// full set from the room that has it (the build puts it into the memory for mods)
void App::enemy_apply_look(Loaded& L, json& e, const EnemyLook& l, bool enemy, int variant) {
    // 14.12.2026 (S132): a fighter that stays a fighter of the same kind keeps its start (the raptor's Start: unaware / knows at
    // once; a game record's own number); else a fighter starts unaware (ai 0), as the game's own
    const bool keep_ai = jint(e, "kind", -1) == l.kind && e.count("ai") && e["ai"].is_number() && !(jint(e, "ai") & 0x80);
    const int was_ai = jint(e, "ai");
    e["kind"] = l.kind;
    e["kind_name"] = l.full->kind_name;
    const json* own = nullptr;
    for (auto& o : L.enemies) {
        if (o.value("op", std::string()) != "20") continue;
        uint64_t k2, lk2;
        int n2;
        if (enemy_record_look(L, o, k2, lk2, n2) && k2 == l.key && lk2 == l.look && (!enemy || n2 * 2 >= l.full->nmot)) { own = &o; break; }
    }
    if (own) {
        e["model"] = (*own)["model"];
        e["motions"] = (*own)["motions"];
        e.erase("species");
    } else {
        e["model"] = strfmt("%08X", l.full->model);
        e["motions"] = strfmt("%08X", l.full->motions);
        e["species"] = {{"room", l.full->f->stem}, {"model", strfmt("%08X", l.full->model)},
                        {"motions", strfmt("%08X", l.full->motions)}, {"actor", l.full->actor}};
    }
    if (l.kind == 1) {                                       // people: as the game has them (no fighting)
        e["ai"] = l.full->ai >= 0 ? l.full->ai : 0;
        e["variant"] = l.full->variant;
        e.erase("role");
    } else if (l.kind == 2) {
        e["ai"] = enemy ? (keep_ai ? was_ai : 0) : 0x80;     // unaware at first (S132) or its own start / the script moves it
        e["variant"] = variant;
        e["role"] = enemy ? "enemy" : "scene";
    } else {
        // 06.10.2026: the other dinosaurs keep the variant of the room they come from; the script takes over with bit 0x80
        // (the behaviour number of that room under it), as with the raptor. 14.12.2026 (S132): a fighter starts with ai 0 as
        // most of the game's own (the compsognathi 14 of 17, the pteranodons all 11, the T-rex 5 of 12; the compsognathus's code
        // reads 0 and 1 alike, the T-rex's of stage 4 only the bit 0x80), or keeps its own while it stays a fighter of its kind
        const int sai = l.full->ai >= 0 ? l.full->ai : 1;
        e["ai"] = enemy ? (keep_ai ? was_ai : 0) : (sai | 0x80);
        e["variant"] = l.full->variant;
        e["role"] = enemy ? "enemy" : "scene";
    }
}

// 01.11.2026 (STUDIO_REVIEW_1101 4.1): the role of an enemy record as enemy_look_role finds it, for the colour of its mark -
// 0 enemy, 1 person, 2 scene actor; the catalog's fullest set of the look tells a scene's few motions (without it: enemy)
int App::enemy_role(Loaded& L, const json& e) {
    if (jint(e, "kind") == 1) return 1;
    if (e.value("op", std::string("20")) != "20") return 0;          // a roster dinosaur, a follower: enemies
    const std::string role = e.value("role", std::string());
    if (role == "scene") return 2;
    if (role == "enemy") return 0;
    if (jint(e, "ai") & 0x80) return 2;
    if (e.count("copy_of")) return 0;
    uint64_t rkey = 0, rlook = 0;
    int rmot = 0, full = 0;
    if (!lib_.ready.load() || !enemy_record_look(L, e, rkey, rlook, rmot)) return 0;
    for (auto& s : lib_.species)
        if (!s.actor.empty() && s.kind == jint(e, "kind") && s.key == rkey && s.look == rlook) full = std::max(full, s.nmot);
    return rmot * 2 < full ? 2 : 0;
}

// 14.12.2026 (S132, the player: "AI 0, 1, 2 - write what they are: its state? it attacks, it walks around, it just has not
// noticed, a calm state... label them instead of AI 1, AI 2"): a raptor's start (the record's ai) by what it does. The game's
// code (SLUS): 0 - sub 1, it stands (motion 0), its sight and hearing each frame; 1 - sub 0x19, it comes for Regina at once;
// 2 - sub 0x1A, it plays motion 2 with its own sight and hearing each frame (func_80039930: 2-5 m, in front, past walls), then
// sub 0x1B (motions 3 and 18, sound 63) and on into sub 0x19 or the other chase states. In the game only ST30A's raptor (s08,
// a scene with people) has 2; motion 2 is not checked in other rooms, so 2 is kept, not offered. Another number: the game's own
static std::string raptor_start_name(int ai) {
    static const char* sn[3][2] = {{"calm, unaware", "спокоен, не заметил"}, {"knows, attacks", "знает, нападает"},
                                   {"busy (game's scene)", "занят (сцена игры)"}};
    if (ai >= 0 && ai <= 2) return T(sn[ai][0], sn[ai][1]);
    return strfmt(T("game's own (ai %d)", "свой из игры (ai %d)"), ai);
}

void App::enemy_look_role(Loaded& L, json& e, bool& changed) {
    const int stage = L.c.file && L.c.file->stem.size() >= 3 ? L.c.file->stem[2] - '0' : 0;
    const std::vector<EnemyLook> looks = enemy_looks();
    uint64_t rkey = 0, rlook = 0;
    int rmot = 0;
    const bool known = lib_.ready.load() && enemy_record_look(L, e, rkey, rlook, rmot);
    int cur = -1;
    for (size_t k = 0; k < looks.size(); k++)
        if (known && looks[k].kind == jint(e, "kind") && looks[k].key == rkey && looks[k].look == rlook) cur = (int)k;
    const bool person = jint(e, "kind") == 1;
    // the role: as set in the Studio; else the game's: the script moves it (AI bit 0x80) or its table is a scene's
    std::string role = e.value("role", std::string());
    if (role != "enemy" && role != "scene") {
        if (person || (jint(e, "ai") & 0x80)) role = "scene";
        else if (e.count("copy_of")) role = "enemy";                                     // an added one is there to fight
        else role = (cur >= 0 && rmot * 2 < looks[cur].full->nmot) ? "scene" : "enemy";
    }
    auto fierce_of = [](int v) { return v <= 2 ? 0 : v <= 5 ? 1 : 2; };
    static const int kFierce[3] = {1, 4, 7};
    auto apply = [&](const EnemyLook& l, bool enemy, int variant) {
        enemy_apply_look(L, e, l, enemy, variant);
        changed = true;
    };
    const int fv = jint(e, "variant");
    const int vdef = (jint(e, "kind") == 2 && fv > 8) ? 4 : fv;   // a scene raptor's 9/10: past the attack table
    // an added fighter still with a scene's motions (the Studio before 06.10 evening): the full set now
    if (role == "enemy" && !person && cur >= 0 && e.count("copy_of") && rmot * 2 < looks[cur].full->nmot) {
        apply(looks[cur], true, vdef);
        rmot = looks[cur].full->nmot;
    }
    // 01.11.2026 (review): where a look of another room comes from - in the tooltip of the enemy, not in lines under it
    std::string note;
    if (!person && cur >= 0 && e.count("species") && e["species"].is_object()) {
        // 06.10.2026: the build takes this room's own model of the same body (its pictures are here, species.cpp)
        bool body_here = false;
        for (const ActorPart& a : L.c.actors)
            if (a.block >= 0 && a.block < (int)L.c.blocks.size() &&
                actor_key_blk(L.c.blocks[a.block].data, L.c.blocks[a.block].dest, a.model.hdr) == looks[cur].key) body_here = true;
        const std::string room = e["species"].value("room", std::string());
        // 01.11.2026 (4.2.14): this room's model only when it wears the same pictures (or the kind's find no place here)
        // 02.11.2026 (4.2 rest, F16): what comes from that room, in one line (memory for mods); the stage's code in another
        const FkDraw* fd = fk_of(L, e);
        const int how = fd ? fd->how : body_here ? 0 : 3;
        if (how == 0 || how == 2)
            note += "\n" + strfmt(how == 2 ? T("From %s: motions; this room's model and colors", "Из %s: движения; модель и цвета этой комнаты")
                                           : T("From %s: motions; this room's model", "Из %s: движения; модель этой комнаты"), room_label(room).c_str());
        else if (body_here)   // its own pictures in this room's video memory
            note += "\n" + strfmt(T("From %s: model and motions", "Из %s: модель и движения"), room_label(room).c_str());
        else   // 06.10.2026: its pictures go with its model to mods\rooms\<ROOM>\kinds (the game draws it from there)
            note += "\n" + strfmt(T("From %s: model, motions, pictures", "Из %s: модель, движения, картинки"), room_label(room).c_str());
        note += T(" (memory for mods)", " (память модов)");
        if (room.size() >= 3 && room[2] - '0' != stage) note += "\n" + strfmt(T("Behaviour: the code of stage %c", "Поведение: код этапа %c"), room[2]);
    }
    ImGui::SetNextItemWidth(240);
    const std::string shown = cur >= 0 ? looks[cur].name : (person_of(lib_, L.c, e).empty() ? actor_label(e.value("kind_name", std::string()))
                                                                                         : person_of(lib_, L.c, e));
    // 31.10.2026 (player: "in ST10E the game takes no one but the raptors"): a room with only people to copy (ST10E: Gail) -
    // the copy of a person made a dinosaur is an added one too, there to fight; it stood as a scene's before
    const bool added_person = person && e.count("copy_of");
    if (ImGui::BeginCombo(T("enemy", "враг"), shown.c_str(), ImGuiComboFlags_HeightLargest)) {
        for (size_t k = 0; k < looks.size(); k++) {
            ImGui::PushID((int)k);
            if (ImGui::Selectable(looks[k].name.c_str(), (int)k == cur) && (int)k != cur)
                apply(looks[k], looks[k].kind != 1 && (role == "enemy" || added_person),
                      looks[k].kind == 2 ? kFierce[fierce_of(vdef)] : looks[k].full->variant);
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", (std::string(T("Any enemy of the game by its look; one of another room comes in on save",
                                               "Любой враг игры по внешности; враг другой комнаты копируется при сохранении")) + note).c_str());
    if (!person && cur >= 0) {
        const bool enemy = role == "enemy";
        ImGui::SetNextItemWidth(120);
        if (ImGui::BeginCombo(T("role", "роль"), enemy ? T("enemy", "враг") : T("scene", "сцена"))) {
            if (ImGui::Selectable(T("enemy", "враг"), enemy) && !enemy) apply(looks[cur], true, jint(e, "kind") == 2 ? kFierce[fierce_of(vdef)] : vdef);
            if (ImGui::Selectable(T("scene", "сцена"), !enemy) && enemy) apply(looks[cur], false, fv);
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("Enemy: hunts, fights, can be killed. Scene: stands, only the room's script moves it.",
                                      "Враг: охотится, дерётся, его можно убить. Сцена: стоит, двигает его только скрипт комнаты."));
        if (enemy && jint(e, "kind") == 2) {
            static const char* fn[3][2] = {{"calm", "спокойный"}, {"normal", "обычный"}, {"fierce", "яростный"}};
            const int f = fierce_of(vdef);
            ImGui::SetNextItemWidth(120);
            if (ImGui::BeginCombo(T("temper", "характер"), T(fn[f][0], fn[f][1]))) {
                for (int k = 0; k < 3; k++)
                    if (ImGui::Selectable(T(fn[k][0], fn[k][1]), k == f) && k != f) { e["variant"] = kFierce[k]; changed = true; }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("Calm: never leaps. Normal: leaps now and then. Fierce: leaps often.",
                                          "Спокойный: не прыгает. Обычный: иногда прыгает. Яростный: прыгает часто."));
            // 14.12.2026 (S132, the player: "set their starting behaviour: do they know about you at once or not; by default they
            // should not know - only when you come near or into their sight do they see you and chase, or hear you"): the raptor's
            // start, the record's ai, named by what it does (raptor_start_name); the distances as the main session measured them
            // in the game (14.12). Offered: calm and knows; the game's own number (ST30A's 2) shown and kept, not offered
            const int ai = jint(e, "ai");
            ImGui::SetNextItemWidth(175);
            if (ImGui::BeginCombo(T("start", "в начале"), raptor_start_name(ai).c_str())) {
                for (int k = 0; k < 2; k++)
                    if (ImGui::Selectable(raptor_start_name(k).c_str(), k == ai) && k != ai) { e["ai"] = k; changed = true; }
                if (ai != 0 && ai != 1) ImGui::Selectable(raptor_start_name(ai).c_str(), true);   // the game's own, kept
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("What it does when Regina comes in.\nCalm, unaware, as the game's own raptors: it stands "
                                          "until it sees or hears her. In front of it it notices her standing within 2.5-3.5 m, "
                                          "walking within 5 m, running or shooting within 7 m; behind it or past a wall, closer. A "
                                          "hit wakes it at once.\nKnows, attacks: it comes for her from anywhere in the room at once."
                                          "\nBusy (game's scene): in the game only the raptor of ST30A's scene has it - it plays its "
                                          "own motion until it sees or hears her, then comes for her (by the game's code; not "
                                          "checked in the game). It is kept, not offered to other raptors.",
                                          "Что он делает, когда Регина входит.\nСпокоен, не заметил, как рапторы игры: стоит, пока "
                                          "не увидит или не услышит её. Перед собой замечает стоящую ближе 2,5-3,5 м, идущую ближе "
                                          "5 м, бегущую или стреляющую ближе 7 м; сзади или за стеной - ближе. Попадание будит "
                                          "сразу.\nЗнает, нападает: сразу идёт к ней из любой точки комнаты.\nЗанят (сцена игры): "
                                          "в игре он только у раптора сцены ST30A - играет своё движение, пока не увидит или не "
                                          "услышит её, потом идёт к ней (по коду игры; в игре не проверено). Остаётся как есть, "
                                          "другим рапторам не предлагается."));
        }
    }
}

std::string App::entry_title(Loaded& L, const json& e, int what) {
    if (what == 2) {
        // 02.11.2026 (4.2 rest, F16): a piece as the Script view's lines call it - its number, what the room uses it for (an item
        // zone's model, a laser; as scn_room_names says) - not by its mesh group's number (the record's line and tooltip say that)
        const int slot = e.value("slot", -1);
        if (const std::string fr = e.value("from", std::string()); !fr.empty()) {   // 08.11.2026 (item 25): a piece of another room
            if (const int np = e.value("polys", 0); np > 0)   // 11.11.2026 (S38d): of picked polygons
                return strfmt(T("Piece %d (%d polygons of %s)", "Кусок %d (%d полигонов из %s)"), slot, np, fr.substr(0, fr.find(' ')).c_str());
            return strfmt(T("Piece %d (from %s)", "Кусок %d (из %s)"), slot, fr.substr(0, fr.find(' ')).c_str());
        }
        std::string note;
        bool mixed = false;
        auto put = [&](const std::string& n) {   // used for different things: no note (scn_room_names' put)
            if (mixed) return;
            if (note.empty()) note = n;
            else if (note != n) { note.clear(); mixed = true; }
        };
        if (L.ed.items.is_array() && slot != 255)
            for (const json& it : L.ed.items)
                if (it.is_object() && !it.value("removed", false) && jint(it, "model_section", 255) == slot) {
                    const int id = jint(it, "item", 0) & 0xFF;
                    const std::string n = id == 0xFF ? std::string(T("a random item", "случайный предмет")) : item_title(id);
                    put(strfmt(T("model of %s", "модель: %s"), n.empty() ? strfmt(T("item %d", "предмет %d"), id).c_str() : n.c_str()));
                }
        if (L.ed.pieces.is_array())
            for (const json& q : L.ed.pieces)
                if (q.is_object() && jint(q, "slot", -1) == slot && jint(q, "anim", 0) == 4) put(T("laser", "лазер"));
        return strfmt(T("Piece %d", "Кусок %d"), slot) + (note.empty() ? std::string() : " (" + note + ")");
    }
    if (what == 1) {   // 01.11.2026 (review): the count only when more than one (a random item's zone has 0)
        const int id = jint(e, "item", 0), n = jint(e, "count", 1);
        return (id == 0xFF ? std::string(T("Random item", "Случайный предмет")) : item_title(id)) + (n > 1 ? strfmt(" x%d", n) : std::string());
    }
    std::string who = person_of(lib_, L.c, e);
    // 01.11.2026: a kind of another room by its own name (the people of another room had "Human")
    if (who.empty() && e.count("species") && e["species"].is_object() && lib_.ready.load())
        for (auto& s : lib_.species)
            if (s.f && s.f->stem == e["species"].value("room", std::string()) && strfmt("%08X", s.model) == e["species"].value("model", std::string())) {
                who = species_name(lib_, s);
                break;
            }
    const std::string kn = e.value("kind_name", std::string());
    return !who.empty() ? who : kn.empty() ? strfmt(T("kind %d", "вид %d"), jint(e, "kind")) : actor_label(kn);
}

std::vector<std::string> App::entry_titles(Loaded& L, const json& arr, int what) {
    std::vector<std::string> t(arr.is_array() ? arr.size() : 0);
    auto listed = [&](int i) { return what != 2 || (arr[i].value("placed", false) && arr[i].value("lead", i) == i); };
    std::map<std::string, int> total, seen;
    for (int i = 0; i < (int)t.size(); i++)
        if (listed(i)) total[t[i] = entry_title(L, arr[i], what)]++;
    for (int i = 0; i < (int)t.size(); i++)
        if (listed(i) && total[t[i]] > 1) t[i] += strfmt(" #%d", ++seen[t[i]]);
    return t;
}

// 01.11.2026 (the player: "do not overload the interface with text"): one short line of the main moves, the whole list in the
// tooltip of the line and of the (?) at its end
void hint_line(const char* line, const char* all) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
    // (S187) the line wraps before the (?): a line as wide as the panel put it past the edge
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(60.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("(?)").x - ImGui::GetStyle().ItemSpacing.x));
    ImGui::TextUnformatted(line);
    ImGui::PopTextWrapPos();
    const bool hov = ImGui::IsItemHovered();
    ImGui::SameLine();
    ImGui::TextUnformatted("(?)");
    ImGui::PopStyleColor();
    if (hov || ImGui::IsItemHovered()) ImGui::SetTooltip("%s", all);
}

// 01.11.2026 (review): a dim tag on the right of a list's row (c: its colour, 0 - dim), its tooltip
struct RowTag { const char* t; const char* tip; ImU32 c; };

// over a list's row just drawn (c0 - where it began): the square of an enemy's role (role >= 0: the colour of its mark, the
// role in its tooltip) in the room left at the start of the title, the tags on the right (sel: on the pick's colour)
static void row_marks(ImVec2 c0, int role, const std::vector<RowTag>& tags, bool sel) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fs = ImGui::GetFontSize(), fh = ImGui::GetFrameHeight(), cy = c0.y + fh / 2;
    const bool win = ImGui::IsWindowHovered();
    if (role >= 0) {
        const float* rc = role_color(role);
        // 08.11.2026 (S22e): the row is a leaf since S22a - its title starts at the frame's padding, not after an arrow (the square
        // sat on the name's end)
        const float h = fs * 0.3f,
                    x = ImGui::GetItemRectMin().x + st.FramePadding.x + std::max(0.0f, (ImGui::CalcTextSize("    ").x - 2 * h) / 2 - 1);
        const ImVec2 a(x, cy - h), b(x + 2 * h, cy + h);
        dl->AddRectFilled(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), IM_COL32(10, 11, 14, 220), 2.0f);
        dl->AddRectFilled(a, b, IM_COL32((int)(rc[0] * 255), (int)(rc[1] * 255), (int)(rc[2] * 255), 255), 2.0f);
        if (win && ImGui::IsMouseHoveringRect(ImVec2(a.x - 3, c0.y), ImVec2(b.x + 3, c0.y + fh)))
            ImGui::SetTooltip("%s", role == 1   ? T("Person", "Человек")
                                    : role == 2 ? T("Scene actor: stands, the room's script moves it", "Актёр сцены: стоит, двигает его скрипт комнаты")
                                                : T("Enemy: hunts, fights, can be killed", "Враг: охотится, дерётся, его можно убить"));
    }
    float x = ImGui::GetItemRectMax().x - st.FramePadding.x * 2;
    for (auto it = tags.rbegin(); it != tags.rend(); ++it) {
        const ImVec2 ts = ImGui::CalcTextSize(it->t);
        x -= ts.x;
        const ImU32 c = it->c ? it->c : sel ? IM_COL32(255, 255, 255, 190) : ImGui::GetColorU32(ImGuiCol_TextDisabled);
        dl->AddText(ImVec2(x, c0.y + st.FramePadding.y), c, it->t);
        if (win && ImGui::IsMouseHoveringRect(ImVec2(x - 2, c0.y), ImVec2(x + ts.x + 2, c0.y + fh))) ImGui::SetTooltip("%s", it->tip);
        x -= st.ItemSpacing.x * 2;
    }
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): the picks of a list - the group (2 or more, edit_sel_ the active one among them) or
// edit_sel_ alone; a pick of one made anywhere (edit_sel_ set alone) ends the group
void App::group_check(int n) {
    edit_group_.erase(std::remove_if(edit_group_.begin(), edit_group_.end(), [&](int i) { return i < 0 || i >= n; }), edit_group_.end());
    if (edit_group_.size() < 2 || std::find(edit_group_.begin(), edit_group_.end(), edit_sel_) == edit_group_.end()) edit_group_.clear();
}

std::vector<int> App::picks(int n) {
    group_check(n);
    if (!edit_group_.empty()) return edit_group_;
    if (edit_sel_ >= 0 && edit_sel_ < n) return {edit_sel_};
    return {};
}

bool App::picked(int i) const {
    return i >= 0 && (i == edit_sel_ || std::find(edit_group_.begin(), edit_group_.end(), i) != edit_group_.end());
}

void App::pick_set(std::vector<int> g, int active) {
    std::sort(g.begin(), g.end());
    g.erase(std::unique(g.begin(), g.end()), g.end());
    if (g.size() >= 2) {
        if (std::find(g.begin(), g.end(), active) == g.end()) active = g.back();
        edit_group_ = std::move(g);
        edit_sel_ = active;
    } else {
        edit_group_.clear();
        edit_sel_ = g.empty() ? -1 : g[0];
    }
}

const char* App::del_word(const json& arr, const std::vector<int>& g) const {
    for (int i : g)
        if (i >= 0 && i < (int)arr.size() && !arr[i].value("removed", false) && arr[i].count("copy_of")) return T("Delete", "Удалить");
    return T("Remove", "Убрать");
}

std::string App::group_word(int what, int n) {
    if (g_lang != LANG_RU) return strfmt(what == 1 ? "%d items" : what == 2 ? "%d pieces" : "%d enemies", n);
    const int f = n % 10 == 1 && n % 100 != 11 ? 0 : n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14) ? 1 : 2;
    static const char* w[3][3] = {{"враг", "врага", "врагов"}, {"предмет", "предмета", "предметов"}, {"кусок", "куска", "кусков"}};
    return strfmt("%d %s", n, w[what >= 0 && what < 3 ? what : 0][f]);
}

// the name of a step of a group of what (0 enemies, 1 items, 2 pieces): en around "3 enemies", ru a noun and the plural (b2b fixes),
// the count after it ("Move 3 enemies", "Сдвиг: враги (3)")
static std::string group_step_name(int what, int n, const char* en, const char* ru) {
    if (g_lang != LANG_RU) return strfmt(en, strfmt(what == 1 ? "%d items" : what == 2 ? "%d pieces" : "%d enemies", n).c_str());
    static const char* acc[3] = {"враги", "предметы", "куски"};   // 02.11.2026 (b2b fixes): "Сдвиг: враги (3)"
    return strfmt(ru, acc[what >= 0 && what < 3 ? what : 0]) + strfmt(" (%d)", n);
}

// a click on a row of a list: alone; Ctrl - added to the picks or taken from them; Shift - the rows from the active one to it
// (removed ones left out, 02.11.2026 b2 fixes: its two ends too - only a lone click picks a removed one, for Restore); live(k):
// row k is shown in the view
static std::vector<int> row_click(std::vector<int> g, int active, int i, const std::vector<char>& live, bool& range, int& act) {
    const ImGuiIO& io = ImGui::GetIO();
    range = false;
    act = i;
    if (io.KeyCtrl && !g.empty() && i < (int)live.size() && live[i]) {   // (a removed one is picked alone: Restore)
        auto it = std::find(g.begin(), g.end(), i);
        if (it == g.end()) g.push_back(i);
        else {
            g.erase(it);
            act = g.empty() ? -1 : i == active ? g.back() : active;
        }
        return g;
    }
    if (io.KeyShift && active >= 0) {
        range = true;
        act = active;   // the active one stays: the next Shift+click goes from it again
        std::vector<int> r;
        for (int k = std::min(active, i); k <= std::max(active, i); k++)
            if (k < (int)live.size() && live[k]) r.push_back(k);
        return r;
    }
    return {i};
}

// 02.11.2026 (b2 fixes, finding 23): the (?) of the enemies', items' and pieces' editors - one text in three short groups (pick,
// move, view); pieces move by the manipulator's arrow and are not copied
static const char* edit_help(bool pieces) {
    if (pieces)
        return T("Pick: click; Shift+click (or Ctrl+click) adds or takes one; Ctrl+drag: a box (Shift as you let go: added)\n"
                 "Ctrl+A: all, Esc: none; Shift+click in the list: a range\n\n"
                 "Move: drag a mark or the square - at its height; Shift in a drag: height (or the up arrow); an arrow: along it\n"
                 "Q / E or the ring: turn\nIn a drag: Ctrl - no step; Esc or right click - back\n\n"
                 "View: a drag where nothing is (or Alt + drag) turns it, right drag moves it; F looks at the pick\n"
                 "Right button held + W A S D: fly (Shift: faster, wheel: speed)\n\n"
                 "Right click: a piece's actions, a piece of another room here, the game from here",
                 "Выбор: щелчок; Ctrl+щелчок добавляет или убирает; Shift + тянуть: рамка\nCtrl+A: все, Esc: ничего; Shift+щелчок в списке: подряд\n\n"
                 "Двигать: стрелка - вдоль неё, квадрат - на своей высоте; Shift при перетаскивании: вверх / вниз\nКольцо или Q / E: повернуть\nПри перетаскивании: Esc или правый щелчок - отмена\n\n"
                 "Вид: F показывает; Alt + тянуть вращает, правая кнопка сдвигает\nПравая кнопка + W A S D: полёт (Shift: быстрее, колесо: скорость)");
    return T("Pick: click; Shift+click (or Ctrl+click) adds or takes one; Ctrl+drag: a box (Shift as you let go: added)\n"
             "Ctrl+A: all, Esc: none; Shift+click in the list: a range\n\n"
             "Move: drag a mark - along the floor (the square: at its height); Shift in a drag: height (or the up arrow)\n"
             "Q / E or the ring: turn\nIn a drag: Ctrl - no step; Esc or right click - back\nEnd: onto the floor; Delete: remove\n"
             "Ctrl+X, C, V, D: cut, copy, paste at the mouse, duplicate\n\n"
             "View: a drag where nothing is (or Alt + drag) turns it, right drag moves it; F looks at the pick\n"
             "Right button held + W A S D: fly\n\n"
             "Right click: add here; on a mark - its actions; the game from here",
             "Выбор: щелчок; Ctrl+щелчок добавляет или убирает; Shift + тянуть: рамка\nCtrl+A: все, Esc: ничего; Shift+щелчок в списке: подряд\n\n"
             "Двигать: тянуть по полу, квадрат - на своей высоте, стрелка Y или Shift при перетаскивании - высота; Q / E: поворот\n"
             "При перетаскивании: Esc или правый щелчок - отмена\nEnd: на пол; Delete: убрать\n"
             "Ctrl+X, C, V, D: вырезать, копировать, вставить у мыши, дублировать\n\n"
             "Вид: F показывает; Alt + тянуть вращает, правая кнопка сдвигает\nПравая кнопка + W A S D: полёт; правый щелчок: добавить, проба в игре");
}

void App::placement_panel(Loaded& L, bool items) {
    RoomEdit& E = L.ed;
    json& arr = items ? E.items : E.enemies;
    edit_bar(L, items ? 2 : 1, items ? E.dirty_items : E.dirty_enemies);
    hint_line(T(move_hint(true, true, nullptr, "add here").c_str(), "Правая кнопка: добавить. Тянуть: двигать. Q/E: поворот."), edit_help(false));
    room_add_row(L, items ? 1 : 0);   // (S187)
    bool changed = false;
    int copy_from = -1;
    const std::string add_no = add_why(L, items ? 1 : 0);   // 01.11.2026: the room takes no more (its limits)
    const std::string add_no_q = items ? add_no : add_why(L, 0, false, nullptr, true);   // 14.12.2026 (S133): a dinosaur's copy (the queue)
    // 01.11.2026 (review): a row - the record's title as the view names it; what it is dim on the right (New, Removed, Roster,
    // Follows; their tooltips); an enemy's role by the colour of its mark (a square). The record of the pick is the one open
    // (another pick opens its own, closes the rest); the row under the mouse shows its mark yellow in the view, the row of the
    // mark under the mouse is yellow
    const std::vector<std::string> titles = entry_titles(L, arr, items ? 1 : 0);
    // 02.11.2026 (4.2.15): with a group picked no record is open - its rows marked, the fields all of it shares above the list
    const bool mine = edit_file_ == L.c.file && edit_items_ == (items ? 1 : 0);
    if (mine) group_check((int)arr.size());
    const int pick = mine && edit_group_.empty() ? edit_sel_ : -1;
    open_pick_ = pick;
    open_list_ = &arr;
    if (mine && !edit_group_.empty()) group_panel(L, items ? 1 : 0, edit_group_);
    ImGui::BeginChild("list");
    // 08.11.2026 (S22a, D8 "one list"): every record of the room is a row of the Room tab (the Outliner, on the left) and a mark in the
    // view; here only the pick - its record open - or the group's rows (a click picks one alone)
    if (arr.empty())
        ImGui::TextDisabled("%s", items ? T("No items. Right click in the view: add here.", "Предметов нет. Правая кнопка в виде: добавить.")
                                        : T("No enemies. Right click in the view: add here.", "Врагов нет. Правая кнопка в виде: добавить."));
    else if ((pick < 0 || pick >= (int)arr.size()) && !(mine && !edit_group_.empty()))
        ImGui::TextDisabled("%s", items ? "Pick an item: click it in the view, or in Room." : "Pick an actor: click it in the view, or in Room.");
    for (size_t i = 0; i < arr.size(); i++) {
        if ((int)i != pick && !(mine && !edit_group_.empty() && picked((int)i))) continue;
        json& e = arr[i];
        ImGui::PushID((int)i);
        const bool removed = e.value("removed", false);
        const bool added = e.count("copy_of") > 0;
        const int role = !items && i < edit_roles_.size() ? edit_roles_[i] : -1;
        const std::string title = (role >= 0 ? "    " : "") + titles[i];   // room for the role's square
        std::vector<RowTag> tags;
        if (added) tags.push_back({T("New", "Новый"), T("Added in the Studio", "Добавлен в студии"), IM_COL32(150, 235, 150, 255)});
        if (removed) tags.push_back({T("Removed", "Убран"), T("Not in the game. Restore brings it back.", "Его нет в игре. «Вернуть» вернёт."), 0});
        if (!items && e.value("op", std::string()) == "59")
            tags.push_back({T("Roster", "Ростер"), T("A dinosaur of the stage roster", "Динозавр из ростера этапа"), 0});
        if (!items && e.value("op", std::string()) == "5B")
            tags.push_back({T("Follows", "Следом"), T("A dinosaur that follows into the room", "Динозавр, который идёт следом"), 0});
        // 01.11.2026 (batch1, review: a borrowed enemy looked native): the room its look comes from
        std::string from_tag;
        if (!items && e.count("species") && e["species"].is_object()) {
            from_tag = strfmt(T("from %s", "из %s"), room_label(e["species"].value("room", std::string())).c_str());   // (4.2 rest, F16) by name
            tags.push_back({from_tag.c_str(), T("Model and motions from that room: memory for mods", "Модель и движения из той комнаты: память модов"), 0});
        }
        const bool is_sel = pick == (int)i;
        const bool in_pick = is_sel || (mine && !edit_group_.empty() && picked((int)i));   // 02.11.2026 (4.2.15): the group's rows
        const bool in_grp = !is_sel && in_pick;   // 08.11.2026 (S22a): a row of the group - its title only (a click picks it alone)
        const bool hot_row = edit_hov_ == (int)i && edit_file_ == L.c.file && edit_items_ == (items ? 1 : 0);
        if (removed || hot_row) ImGui::PushStyleColor(ImGuiCol_Text, hot_row ? ImVec4(1.0f, 0.86f, 0.27f, 1) : ImVec4(0.6f, 0.6f, 0.6f, 1));
        // 02.11.2026 (b2 fixes, finding 14): the active one of a group (Face one way, a Shift+click range go by it) brighter
        const bool lead = in_pick && mine && !edit_group_.empty() && (int)i == edit_sel_;
        if (in_pick) ImGui::PushStyleColor(ImGuiCol_Header, lead ? ImVec4(0.93f, 0.56f, 0.22f, 1) : ImVec4(0.56f, 0.32f, 0.14f, 1));   // (b2b fixes) the others darker
        else push_grey_header();   // 08.11.2026 (S18, D4): a row not picked grey (every row was orange)
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        const bool open = ImGui::CollapsingHeader((title + "###h").c_str(), ImGuiTreeNodeFlags_Leaf) && !in_grp;
        if (in_grp && ImGui::IsItemClicked()) {
            pick_set({(int)i}, (int)i);
            placement_refresh(L, items);
        }
        row_marks(c0, role, tags, in_pick);
        ImGui::PopStyleColor();   // the row's colour (picked or grey)
        if (mine && (int)i == edit_sel_ && in_pick && edit_scroll_) { ImGui::SetScrollHereY(0.2f); edit_scroll_ = false; }
        if (removed || hot_row) ImGui::PopStyleColor();
        if (open) {
            ImGui::Indent(8);
            mods_mark(items ? mods_of_item(L, e) : mods_of_enemy(L, e));   // 01.11.2026 (item 20): the game draws a model of mods
            auto num = [&](const char* label, const char* key, int lo, int hi) {
                if (!e.count(key)) return;
                int v = jint(e, key);
                ImGui::SetNextItemWidth(90);
                if (ImGui::InputInt(label, &v, 0, 0)) { e[key] = std::clamp(v, lo, hi); changed = true; }
            };
            if (items) {
                // предмет: что и сколько; место — середина зоны (сдвиг всех углов) и размер
                int id = jint(e, "item");
                ImGui::SetNextItemWidth(220);
                if (ImGui::BeginCombo(T("item", "предмет"), id == 0xFF ? T("random", "случайный") : item_name(id).c_str(), ImGuiComboFlags_HeightLargest)) {
                    for (int k = 1; k < 0x70; k++) {
                        const std::string n = item_name(k);
                        if (n.empty() || n == "?") continue;
                        if (ImGui::Selectable(strfmt("%3d  %s", k, n.c_str()).c_str(), k == id)) {
                            e["item"] = k;
                            if (e.count("item_name")) e["item_name"] = n;   // 01.11.2026: the json's label follows (it said the old one)
                            changed = true;
                        }
                    }
                    ImGui::EndCombo();
                }
                num(T("count", "количество"), "count", 0, 999);
                // 02.11.2026 (4.2.16): its taken flag by name, from the list of bank 7 (the items that share one, the free ones)
                if (e.count("taken_flag") && e["taken_flag"].is_number()) {
                    int k = 7000 + std::clamp(jint(e, "taken_flag"), 0, 999);
                    if (flag_pick(T("taken flag", "флаг «взят»"), k, 7, 7, flags_bits7_, 220)) { e["taken_flag"] = k % 1000; changed = true; }
                }
                if (e.count("zone") && e["zone"].size() == 4) {
                    json& q = e["zone"];
                    float cx = 0, cz = 0, x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
                    for (int k = 0; k < 4; k++) {
                        const float x = q[k][0].get<int>(), z = q[k][1].get<int>();
                        cx += x / 4; cz += z / 4;
                        x0 = std::min(x0, x); x1 = std::max(x1, x); z0 = std::min(z0, z); z1 = std::max(z1, z);
                    }
                    // 06.10.2026 (игрок: «нормальные величины, а не нативные из игры»): метры (в игре — миллиметры)
                    // 02.11.2026 (4.2.22): the one position field (exact to the mm, the view's step for a drag)
                    int pos[2] = {(int)lroundf(cx), (int)lroundf(cz)};
                    ImGui::SetNextItemWidth(180);
                    if (pos_field(T("place X, Z", "место X, Z"), pos, "xz")) {
                        const int dx = pos[0] - (int)lroundf(cx), dz = pos[1] - (int)lroundf(cz);
                        for (int k = 0; k < 4; k++) { q[k][0] = q[k][0].get<int>() + dx; q[k][1] = q[k][1].get<int>() + dz; }
                        changed = true;
                    }
                    int sz[2] = {(int)lroundf(x1 - x0), (int)lroundf(z1 - z0)};
                    ImGui::SetNextItemWidth(180);
                    if (pos_field(T("zone size", "размер зоны"), sz, "ss", 0, 65535)) {
                        const float sx = (x1 > x0) ? std::max(200.0f, (float)sz[0]) / (x1 - x0) : 1,
                                    szz = (z1 > z0) ? std::max(200.0f, (float)sz[1]) / (z1 - z0) : 1;
                        for (int k = 0; k < 4; k++) {
                            q[k][0] = (int)lroundf(cx + (q[k][0].get<int>() - cx) * sx);
                            q[k][1] = (int)lroundf(cz + (q[k][1].get<int>() - cz) * szz);
                        }
                        changed = true;
                    }
                }
                num(T("floor", "этаж"), "floor", 0, 7);
                {   // 06.10.2026: seen, or hidden (found only by searching the spot)
                    const bool hid = e.value("hidden", std::string("00000000")) != "00000000";
                    ImGui::SetNextItemWidth(120);
                    if (ImGui::BeginCombo(T("shown", "видно"), hid ? T("hidden", "спрятан") : T("visible", "виден"))) {
                        if (ImGui::Selectable(T("visible", "виден"), !hid) && hid) { e["hidden"] = "00000000"; changed = true; }
                        if (ImGui::Selectable(T("hidden", "спрятан"), hid) && !hid) { e["hidden"] = "00000001"; changed = true; }
                        ImGui::EndCombo();
                    }
                }
                {   // 06.10.2026 (player: "let the item be turned - about all three axes"): written into the room's script
                    int r[3];
                    item_rot(L, arr, e, r);
                    float deg[3];
                    for (int k = 0; k < 3; k++) { deg[k] = r[k] * 360.0f / 4096.0f; if (deg[k] > 180.0f) deg[k] -= 360.0f; }
                    ImGui::SetNextItemWidth(240);
                    if (ImGui::InputFloat3(T("turn X, Y, Z (°)", "поворот X, Y, Z (°)"), deg, "%.1f")) {
                        for (int k = 0; k < 3; k++) r[k] = (int)lroundf(deg[k] * 4096.0f / 360.0f) & 4095;
                        item_rot_set(e, r);
                        changed = true;
                    }
                }
            } else {
                // 06.10.2026: метры (высота — вверх), градусы; в игре — миллиметры (Y вниз) и 4096 на круг
                // 02.11.2026 (4.2.22): the one position field (exact to the mm, the view's step for a drag)
                if (e.count("x") && e.count("z")) {
                    int p[3] = {jint(e, "x"), jint(e, "y"), jint(e, "z")};
                    ImGui::SetNextItemWidth(240);
                    if (pos_field(T("X, height, Z", "X, высота, Z"), p, "xyz")) {
                        e["x"] = p[0];
                        if (e.count("y")) e["y"] = p[1];
                        e["z"] = p[2];
                        changed = true;
                    }
                } else ImGui::TextDisabled("%s", T("Place: from the stage roster", "Место: из ростера этапа"));
                if (e.count("rotation")) {
                    float deg = (jint(e, "rotation") & 4095) * 360.0f / 4096.0f;
                    ImGui::SetNextItemWidth(90);
                    if (ImGui::InputFloat(T("turn (°)", "поворот (°)"), &deg, 0, 0, "%.1f")) {
                        e["rotation"] = (int)lroundf(deg * 4096.0f / 360.0f) & 4095;
                        changed = true;
                    }
                }
                if (e.count("slot")) {   // 01.11.2026 (review): in the record, not in the row
                    if (e.count("rotation")) ImGui::SameLine(0, 16);
                    ImGui::TextDisabled("%s", strfmt(T("slot %d", "слот %d"), jint(e, "slot")).c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Its place among the room's actors in the game", "Его место среди актёров комнаты в игре"));
                } else if (!items && added) {   // 14.12.2026 (S133): a new dinosaur over the room's 10 actor slots - the creature queue
                    const RoomLimits lim = room_limits(L);
                    for (size_t q = 0; q < lim.qholders.size(); q++) {
                        if (lim.qholders[q].en != (int)i) continue;
                        if (e.count("rotation")) ImGui::SameLine(0, 16);
                        ImGui::TextDisabled("%s", strfmt(T("in the queue: %d of %d", "в очереди: %d из %d"), (int)q + 1, (int)lim.qholders.size()).c_str());
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("%s", T("Over the room's 10 actor slots: it comes in when a slot is free (at the entry,\n"
                                                      "or when another one dies). Only a game with the creature queue lets it in\n"
                                                      "(not Dino Crisis ME 1.08 or older)",
                                                      "Сверх 10 слотов актёров комнаты: выходит, когда слот свободен (при входе\n"
                                                      "или когда другой погибает). Его впускает только игра с очередью существ\n"
                                                      "(не Dino Crisis ME 1.08 и раньше)"));
                    }
                }
                // 06.10.2026 (player: "sort the enemies by what they are: a scene one, or a mob you fight and can kill; there are
                // two raptors that even look different - that is all the kinds; the variants into one plain choice, like hidden
                // for items"): the enemy is a LOOK (kind + model + the picture it wears) with a ROLE - enemy (hunts, fights,
                // dies: the full set of the kind's motions) or scene (stands, only the room's script moves it) - and, for a
                // raptor, how FIERCE it is (the variant picks a row of the game's attack table: three tiers). A look this room
                // does not have, or an enemy whose motions here are a scene's (3 of 65), takes the full set from the room
                // that has it - the build puts it into the memory for mods (no room memory needed).
                if (e.value("op", std::string("20")) == "20") enemy_look_role(L, e, changed);
                else {
                    ImGui::TextDisabled("%s", e.value("op", std::string()) == "59"
                                                  ? T("A dinosaur of the stage roster", "Динозавр из ростера этапа")
                                                  : T("A dinosaur that follows into the room", "Динозавр, который идёт следом"));
                    num(T("roster room", "комната ростера"), "roster_room", 0, 255);
                    // 02.11.2026 (4.2 rest, F16): the room of this stage it names (the roster's rows: stage << 8 | room), by name
                    if (L.c.file && L.c.file->stem.size() >= 3 && e.count("roster_room") && e["roster_room"].is_number()) {
                        const int st = (int)strtol(L.c.file->stem.substr(2, 1).c_str(), nullptr, 16);
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s", room_label((st << 8) | (jint(e, "roster_room") & 0xFF)).c_str());
                    }
                }
                num(T("health (0: default)", "здоровье (0: обычное)"), "hp", 0, 65535);
                // 02.11.2026 (4.2.16): its death flag by name, from the list of bank 4 (killed once - never again; 0: always comes)
                if (e.value("op", std::string("20")) == "20" && e.count("death_flag") && e["death_flag"].is_number()) {
                    int k = 4000 + std::clamp(jint(e, "death_flag"), 0, 255);
                    if (flag_pick(T("death flag", "флаг смерти"), k, 4, 4, 0, 220)) { e["death_flag"] = k % 1000; changed = true; }
                }
            }
            const std::string& dup_no = !items && enemy_rec_queueable(e) ? add_no_q : add_no;   // 14.12.2026 (S133): the queue
            ImGui::BeginDisabled(!dup_no.empty());
            if (ImGui::Button(T("Duplicate", "Дублировать"))) copy_from = (int)i;
            ImGui::EndDisabled();
            if (!dup_no.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", dup_no.c_str());
            ImGui::SameLine();
            if (added) {
                if (ImGui::Button(T("Delete", "Удалить"))) { arr.erase(arr.begin() + (long)i); changed = true; ImGui::Unindent(8); ImGui::PopID(); break; }
            } else {
                ImGui::BeginDisabled(removed && !add_no.empty());   // a record brought back takes its place again
                if (ImGui::Button(removed ? T("Restore", "Вернуть") : T("Remove", "Убрать"))) {
                    if (removed) e.erase("removed");
                    else e["removed"] = true;
                    changed = true;
                }
                ImGui::EndDisabled();
                if (removed && !add_no.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", add_no.c_str());
            }
            ImGui::Unindent(8);
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (copy_from >= 0) {
        json c = arr[copy_from];
        const int src = c.count("copy_of") ? c["copy_of"].get<int>() : c.value("offset", -1);
        if (src >= 0 || c.count("copy_of")) {   // 01.11.2026: an enemy or item made from nothing (copy_of -1) copies as one
            for (const char* k : {"offset", "removed", "subroutine", "slot", "zone_index", "taken_flag", "model_section"}) c.erase(k);
            c["copy_of"] = src;
            if (!items) enemy_as_actor(c);
            // рядом с образцом: на 600 мм по x
            if (items && c.count("zone")) for (auto& v : c["zone"]) v[0] = v[0].get<int>() + 600;
            if (!items && c.count("x")) c["x"] = c["x"].get<int>() + 600;
            make_new(c, items);
            arr.push_back(c);
            edit_sel_ = (int)arr.size() - 1;   // 01.11.2026 (review): the copy picked, its record open
            edit_scroll_ = true;
            changed = true;
        }
    }
    if (changed) {
        (items ? E.dirty_items : E.dirty_enemies) = true;
        placement_refresh(L, items);
    }
}

// 01.11.2026: the piece (its lead's commands) in the state of the room the view shows - one of them left shown
static bool piece_in_state(const RoomEdit& E, int lead) {
    const std::set<int64_t>* sh = E.shown_now();   // (S50) the scene's step picked too
    if (!sh) return true;
    for (int i = 0; i < (int)E.pieces.size(); i++)
        if (E.pieces[i].value("lead", i) == lead && sh->count(E.pieces[i].value("at", (int64_t)-1))) return true;
    return false;
}

void App::placement_refresh(Loaded& L, int what) {
    // 06.10.2026: an item's model follows its zone in the view (room_item_models)
    if ((what == 1 || what == 0) && L.c.is_room) room_mesh(L, true);
    if (what == 0) {                                   // 01.11.2026: the colour of each enemy's mark by its role
        edit_roles_.clear();
        for (const json& e : L.ed.enemies) edit_roles_.push_back(enemy_role(L, e));
        edit_roles_lib_ = lib_.ready.load();
    }
    placement_lines(L, what);
}

void App::placement_lines(Loaded& L, int what) {
    std::vector<float> lines;
    room_lines_others(L, what, lines);   // 08.11.2026 (S22a): the other kinds' marks (their eyes in the Room tab), dim
    const bool mine = edit_file_ == L.c.file && edit_items_ == what;
    const int sel = mine ? edit_sel_ : -1, hov = mine ? edit_hov_ : -1;
    if (what == 2) {                                   // pieces: a cross and a post at the place (the picked one white)
        for (int i = 0; i < (int)L.ed.pieces.size(); i++) {
            const json& p = L.ed.pieces[i];
            if (!p.value("placed", false) || p.value("lead", i) != i || !piece_in_state(L.ed, i)) continue;
            const float x = (float)p.value("x", 0), y = (float)p.value("y", 0), z = (float)p.value("z", 0);
            // (01.11.2026: under the mouse yellow; 02.11.2026 (4.2.15): the group's white too)
            const bool in = i == sel || (mine && std::find(edit_group_.begin(), edit_group_.end(), i) != edit_group_.end());
            const float c0 = in || i == hov ? 1.0f : 0.35f, c1 = in ? 1.0f : i == hov ? 0.86f : 1.0f,
                        c2 = in ? 1.0f : i == hov ? 0.27f : 0.55f;
            const float s = 250;
            const float m[36] = {x - s, y, z, c0, c1, c2, x + s, y, z, c0, c1, c2, x, y, z - s, c0, c1, c2, x, y, z + s, c0, c1, c2,
                                 x, y, z, c0, c1, c2, x, y - 900, z, c0, c1, c2};
            lines.insert(lines.end(), m, m + 36);
        }
        v3d_.set_lines(lines);
        return;
    }
    placement_overlay_sel(what == 1 ? L.ed.items : L.ed.enemies, what, sel, lines, what == 0 ? &edit_roles_ : nullptr, hov,
                          mine && !edit_group_.empty() ? &edit_group_ : nullptr);   // 02.11.2026 (4.2.15)
    v3d_.set_lines(lines);
}

// an edit of a piece goes to every command that puts the same piece at the same place (pieces.cpp "lead")
static void pieces_sync(json& pcs, int lead) {
    if (lead < 0 || lead >= (int)pcs.size()) return;
    for (auto& p : pcs)
        if (p.value("lead", -1) == lead)
            for (const char* k : {"x", "y", "z", "rx", "ry", "rz"}) p[k] = pcs[lead][k];
}

// 01.11.2026: the pieces are of the script text: changed elsewhere (scenario, text, undo) - read from it again; a piece
// edited here goes into the script at once (Save to mods of the pieces, of the scenario and of the script are one file)
void pieces_fresh(Loaded& L) {   // (S193) ui_ride.cpp too
    RoomEdit& E = L.ed;
    if (E.pieces_src == E.script) return;
    E.pieces = room_pieces(L.c, E.script);
    E.pieces_src = E.script;
}
static void pieces_write(RoomEdit& E) {
    if (E.script_newer) {   // 01.11.2026 (review): read only - the pieces come back from the text
        E.msg = T("Not applied: script.txt is from a newer Studio", "Не применено: script.txt из более новой студии");
        E.pieces_src.clear();
        return;
    }
    std::string err;
    if (pieces_to_script(E.pieces, E.script, err)) E.pieces_src = E.script;
    else E.msg = "Not applied to the script: " + err;
    E.dirty_pieces = E.dirty_script = true;
}

// ---------------------------------------------------------------- the room on one screen (S22a)
// 08.11.2026 (S22a, D8, PLAN_43 S2-S4): whatever of the room the view shows is picked there on any of its pages - the marks of the
// other kinds (their eye on in the Room tab), the models of actors, items and pieces, the zones of doors and zones; another kind's
// thing opens its page with it picked (its panel - the inspector). The Room tab is the one list of them (room_outliner)
std::vector<char> App::room_live(Loaded& L, int what) {
    if (what == 2) pieces_fresh(L);
    const json& arr = what == 1 ? L.ed.items : what == 2 ? L.ed.pieces : L.ed.enemies;
    std::vector<char> live(arr.size());
    for (int i = 0; i < (int)arr.size(); i++) live[i] = room_row_live(L, what, i) ? 1 : 0;
    return live;
}

bool App::room_row_live(Loaded& L, int what, int i) {
    const RoomEdit& E = L.ed;
    const json& arr = what == 1 ? E.items : what == 2 ? E.pieces : E.enemies;
    if (i < 0 || i >= (int)arr.size() || arr[i].value("removed", false)) return false;
    return what != 2 || (arr[i].value("placed", false) && arr[i].value("lead", i) == i && piece_in_state(E, i));
}

// a row of the Room tab: its page not up - opened with it picked (room_jump); up - picked as a row of a list (Ctrl - added or
// taken, Shift - the rows from the active one to it)
void App::room_row_click(Loaded& L, int what, int i) {
    const DiscFile* f = L.c.file;
    const Kind k = what == 1 ? K_ITEMS : what == 2 ? K_PIECES : K_ENEMIES;
    room_open_kind_ = what;
    if (!(sel_.f == f && sel_.k == k && edit_file_ == f && edit_items_ == what)) {
        room_jump(f, what, i);
        return;
    }
    const json& arr = what == 1 ? L.ed.items : what == 2 ? L.ed.pieces : L.ed.enemies;
    bool range;
    int act;
    const std::vector<int> g = row_click(picks((int)arr.size()), edit_sel_, i, room_live(L, what), range, act);
    pick_set(g, act);
    edit_scroll_ = true;
    manip_.reset();
    placement_refresh(L, what);
}

// the mark of another kind (its eye on) nearest to the view's point mx, my (up to 18 px): its foot, the middle and the top of its post
bool App::room_mark_at(Loaded& L, int active, float mx, float my, int& kind, int& idx) {
    kind = idx = -1;
    float bd = 18.0f * 18.0f;
    for (int k = 0; k < 3; k++) {
        if (k == active || !room_layer_[k]) continue;
        if (k == 2) pieces_fresh(L);
        const json& arr = k == 1 ? L.ed.items : k == 2 ? L.ed.pieces : L.ed.enemies;
        for (int i = 0; i < (int)arr.size(); i++) {
            float x, y, z;
            if (!room_row_live(L, k, i) || !placement_point(arr[i], k == 1, x, y, z)) continue;
            for (float up : {0.0f, k == 1 ? 300.0f : 900.0f, k == 1 ? 600.0f : k == 2 ? 900.0f : 1800.0f}) {
                float sx, sy;
                if (!v3d_.project(x, y - up, z, sx, sy)) continue;
                const float d = (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
                if (d < bd) {
                    bd = d;
                    kind = k;
                    idx = i;
                }
            }
        }
    }
    for (int k = 5; k <= 6; k++) {   // 08.11.2026 (S22b): the Script's lights (a jack), effects and sounds (a cross and a post)
        std::vector<int> rows;
        if (k == active || !room_layer_[k] || !sl_rows(L, k, rows)) continue;
        static const float ups[2][3] = {{0.0f, 250.0f, -250.0f}, {0.0f, 300.0f, 600.0f}};
        for (int i : rows) {
            float x, y, z;
            if (!sl_point(L.ed.scn_atoms[i], x, y, z)) continue;
            for (float up : ups[k - 5]) {
                float sx, sy;
                if (!v3d_.project(x, y - up, z, sx, sy)) continue;
                const float d = (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
                if (d < bd) {
                    bd = d;
                    kind = k;
                    idx = i;
                }
            }
        }
    }
    if (active != 7 && room_layer_[7]) {   // 08.11.2026 (S22c): the cameras' eyes and targets, the event shots'
        std::vector<float> pts;
        cams_mark_pts(L, pts);
        for (size_t p = 0; p + 3 < pts.size(); p += 4) {
            float sx, sy;
            if (!v3d_.project(pts[p + 1], pts[p + 2], pts[p + 3], sx, sy)) continue;
            const float d = (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
            if (d < bd) {
                bd = d;
                kind = 7;
                idx = (int)pts[p];
            }
        }
    }
    if (active != 11 && room_layer_[11]) {   // 09.11.2026 (S32): the light sources' bulbs
        std::vector<float> pts;
        lights_mark_pts(L, pts);
        for (size_t p = 0; p + 3 < pts.size(); p += 4) {
            float sx, sy;
            if (!v3d_.project(pts[p + 1], pts[p + 2], pts[p + 3], sx, sy)) continue;
            const float d = (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
            if (d < bd) {
                bd = d;
                kind = 11;
                idx = (int)pts[p];
            }
        }
    }
    return kind >= 0;
}

// the model the view shows at mx, my: an actor's (0), an item's model or box (1), a placed piece (2, its lead) - one the view shows
bool App::edit_model_hit(Loaded& L, float mx, float my, int& kind, int& idx) {
    kind = idx = -1;
    MeshHit h;
    if (!mesh_pick(L, mx, my, h, false)) return false;
    if (h.kind == 1) kind = 2;
    else if (h.kind == 2 || h.kind == 3) kind = 1;
    else if (h.kind == 4) kind = 0;
    idx = h.owner;
    if (kind < 0 || !room_row_live(L, kind, idx)) {
        kind = idx = -1;
        return false;
    }
    return true;
}

// what of the room is at the view's point, the page's own marks aside (its view picks them): another kind's mark, a model, the
// zone of a door or a zone on the floor there (the page's kind first; the picked one there already - the next line of that zone)
bool App::room_hit(Loaded& L, int active, float mx, float my, RoomHit& h) {
    h = RoomHit();
    if (!L.c.is_room) return false;
    int k = -1, i = -1;
    if (room_mark_at(L, active, mx, my, k, i) || edit_model_hit(L, mx, my, k, i)) {
        h.kind = k;
        h.idx = i;
        if (k == 5 || k == 6) h.key = scn_key(L.ed.scn_atoms[i]);   // (S22b) a line of the Script
        else if (k == 7 && i >= kRoomShot) h.key = scn_key(L.ed.scn_atoms[i - kRoomShot]);   // (S22c) an event shot
        return true;
    }
    static const int order[2][2] = {{3, 4}, {4, 3}};
    for (int z : order[active == 4 ? 1 : 0]) {
        if (z != active && !room_layer_[z]) continue;
        std::vector<int> at;
        const std::vector<std::string> keys = dz_under(L, z == 3, mx, my, &at);
        if (keys.empty() || at.size() != keys.size()) continue;
        size_t n = 0;
        if (z == active && L.c.file && dz_room_ == L.c.file->stem) {   // one zone of two lines (a door in two events): each in turn
            auto it = std::find(keys.begin(), keys.end(), dz_key_);
            if (it != keys.end() && it + 1 != keys.end()) n = (size_t)(it - keys.begin()) + 1;
        }
        h.kind = z;
        h.idx = at[n];
        h.key = keys[n];
        return true;
    }
    // 08.11.2026 (S22c, PLAN_43 S7): the footsteps' zones, the cameras' zones, the collision last - each only while its eye is on
    int li = -1;
    if (active != 9 && room_layer_[9] && coll_hit(L, true, mx, my, li)) {
        h.kind = 9;
        h.idx = li;
        return true;
    }
    if (active != 7 && room_layer_[7] && cams_zone_hit(L, mx, my, li)) {
        h.kind = 7;
        h.idx = li;
        return true;
    }
    if (active != 8 && room_layer_[8] && coll_hit(L, false, mx, my, li)) {
        h.kind = 8;
        h.idx = li;
        return true;
    }
    if (active != 10 && room_layer_[10]) {   // 08.11.2026 (S22g): the camera collision - its part
        const int fc = ccam_hit(L, mx, my);
        if (fc >= 0) {
            h.kind = 10;
            h.idx = L.ed.ccam.fp[fc];
            return true;
        }
    }
    return false;
}

// it picked: of the page's kind - picked here; of another - its page opened with it picked
void App::room_pick(Loaded& L, int active, const RoomHit& h) {
    if (h.kind < 0) return;
    room_open_kind_ = h.kind;
    if (h.kind >= 7) {   // 08.11.2026 (S22c): a camera, a floor, a wall, a footsteps zone - its page with it picked; a shot - Script
        if (!h.key.empty()) room_pick_line(L, h.key);
        // (08.11.2026, S22f: a camera's mark clicked in the view - through it only while the view looks through a camera, as a
        // zone's click on the Cameras page; else its eye and target stay in sight to drag)
        else layer_pick(L, h.kind, h.idx, h.kind != 7 || view_cam_ >= 0);
        return;
    }
    if (h.kind >= 5) {   // 08.11.2026 (S22b): a light, an effect or a sound - Script with its line picked
        room_pick_line(L, h.key);
        return;
    }
    if (h.kind >= 3) {
        room_pick_dz(L, h.kind == 3, h.key);
        return;
    }
    if (h.kind != active) {
        room_jump(L.c.file, h.kind, h.idx);
        return;
    }
    if (h.idx != edit_sel_ || !edit_group_.empty()) {
        pick_set({h.idx}, h.idx);
        edit_scroll_ = true;
        manip_.reset();
        placement_refresh(L, active);
    }
}

// 08.11.2026 (S22e): the room view's page as a kind (the view's pages a click again on the same spot works on)
int App::room_page_kind() const {
    switch (sel_.k) {
    case K_ENEMIES: return 0;
    case K_ITEMS: return 1;
    case K_PIECES: return 2;
    case K_DOORS: return 3;
    case K_ZONES: return 4;
    case K_SCRIPT: return 5;
    case K_CAMS: return 7;
    case K_COLL: return 8;
    case K_TRIGS: return 9;
    case K_CCOLL: return 10;   // 08.11.2026 (S22g)
    case K_LIGHTS: return 11;  // 09.11.2026 (S32)
    default: return -1;
    }
}

// 08.11.2026 (S22e, PLAN_43 S9): every thing of the room at the view's point, as a click takes them: the marks within 18 px (the
// nearest first: the page's own and, on the Room view's pages, the other kinds' with their eye on), the model there, the lines of
// the doors and zones whose zone it is in (the page's kind first), the footsteps' zones, the cameras' zones, the collision (the
// nearest first). Cameras, Collision and Footsteps - their own only; Script - its event's lines as its view takes them (cyc_own_)
std::vector<App::RoomHit> App::room_hits_all(Loaded& L, int page, float mx, float my) {
    std::vector<RoomHit> out;
    if (!L.c.is_room) return out;
    if (page == 5) return cyc_own_;
    const bool room = page >= 0 && page <= 4;   // the Room view's pages: every kind with its eye on
    auto on = [&](int k) { return k == page || (room && room_layer_[k]); };
    struct Mark { float d; RoomHit h; };
    std::vector<Mark> marks;
    auto mark = [&](int k, int i, const std::string& key, float x, float y, float z) {
        float sx, sy;
        if (!v3d_.project(x, y, z, sx, sy)) return;
        const float d = (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
        if (d >= 18.0f * 18.0f) return;
        for (Mark& m : marks)
            if (m.h.kind == k && m.h.idx == i) {
                m.d = std::min(m.d, d);
                return;
            }
        RoomHit h;
        h.kind = k;
        h.idx = i;
        h.key = key;
        marks.push_back({d, h});
    };
    for (int k = 0; k < 3 && room; k++) {
        if (!on(k)) continue;
        if (k == 2) pieces_fresh(L);
        const json& arr = k == 1 ? L.ed.items : k == 2 ? L.ed.pieces : L.ed.enemies;
        for (int i = 0; i < (int)arr.size(); i++) {
            float x, y, z;
            if (!room_row_live(L, k, i) || !placement_point(arr[i], k == 1, x, y, z)) continue;
            for (float up : {0.0f, k == 1 ? 300.0f : 900.0f, k == 1 ? 600.0f : k == 2 ? 900.0f : 1800.0f}) mark(k, i, std::string(), x, y - up, z);
        }
    }
    for (int k = 5; k <= 6 && room; k++) {
        std::vector<int> rows;
        if (!room_layer_[k] || !sl_rows(L, k, rows)) continue;
        static const float ups[2][3] = {{0.0f, 250.0f, -250.0f}, {0.0f, 300.0f, 600.0f}};
        for (int i : rows) {
            float x, y, z;
            if (!sl_point(L.ed.scn_atoms[i], x, y, z)) continue;
            for (float up : ups[k - 5]) mark(k, i, scn_key(L.ed.scn_atoms[i]), x, y - up, z);
        }
    }
    if ((room || page == 7) && on(7)) {
        std::vector<float> pts;
        cams_mark_pts(L, pts);
        for (size_t p = 0; p + 3 < pts.size(); p += 4) {
            const int id = (int)pts[p];
            if (page == 7 && id >= kRoomShot) continue;   // the event shots: lines of the Script (its page, not this one)
            const std::string key = id >= kRoomShot && id - kRoomShot < (int)L.ed.scn_atoms.size() ? scn_key(L.ed.scn_atoms[id - kRoomShot]) : std::string();
            mark(7, id, key, pts[p + 1], pts[p + 2], pts[p + 3]);
        }
    }
    if ((room || page == 11) && on(11)) {   // 09.11.2026 (S32): the light sources' bulbs
        std::vector<float> pts;
        lights_mark_pts(L, pts);
        for (size_t p = 0; p + 3 < pts.size(); p += 4) mark(11, (int)pts[p], std::string(), pts[p + 1], pts[p + 2], pts[p + 3]);
    }
    std::stable_sort(marks.begin(), marks.end(), [](const Mark& a, const Mark& b) { return a.d < b.d; });
    for (const Mark& m : marks) out.push_back(m.h);
    auto add = [&](int k, int i, const std::string& key) {
        for (const RoomHit& o : out)
            if (o.kind == k && o.idx == i && o.key == key) return;
        RoomHit h;
        h.kind = k;
        h.idx = i;
        h.key = key;
        out.push_back(h);
    };
    int mk = -1, mi = -1;
    if (room && edit_model_hit(L, mx, my, mk, mi)) add(mk, mi, std::string());
    for (int z : {page == 4 ? 4 : 3, page == 4 ? 3 : 4}) {
        if (!room || !on(z)) continue;
        std::vector<int> at;
        const std::vector<std::string> keys = dz_under(L, z == 3, mx, my, &at);
        if (at.size() != keys.size()) continue;
        for (size_t q = 0; q < keys.size(); q++) add(z, at[q], keys[q]);
    }
    std::vector<int> all;
    int li = -1;
    if ((room || page == 9) && on(9) && coll_hit(L, true, mx, my, li, &all))
        for (int v : all) add(9, v, std::string());
    if ((room || page == 7) && on(7) && cams_zone_hit(L, mx, my, li, &all))
        for (int v : all) add(7, v, std::string());
    if ((room || page == 8) && on(8) && coll_hit(L, false, mx, my, li, &all))
        for (int v : all) add(8, v, std::string());
    if ((room || page == 10) && on(10) && ccam_hit(L, mx, my, &all) >= 0)   // 08.11.2026 (S22g): the camera collision's parts
        for (int v : all) add(10, L.ed.ccam.fp[v], std::string());
    return out;
}

// the other kinds' marks, their eye on: dim in the colour of their kind, the one under the mouse (or under the Room tab's row) yellow
void App::room_lines_others(Loaded& L, int active, std::vector<float>& lines) {
    layer_cam_ = view_cam_;   // 08.11.2026 (S22c): the camera looked through (its eye is the view's: not drawn)
    if (!L.c.is_room) return;
    RoomEdit& E = L.ed;
    static const float dim[12][3] = {{0.55f, 0.2f, 0.5f}, {0.6f, 0.36f, 0.14f}, {0.55f, 0.5f, 0.42f}, {0.2f, 0.45f, 0.6f}, {0.42f, 0.42f, 0.42f},
                                     {0.45f, 0.6f, 0.25f}, {0.2f, 0.58f, 0.55f}, {0.38f, 0.4f, 0.72f}, {0.2f, 0.5f, 0.26f}, {0.5f, 0.42f, 0.2f},
                                     {0.15f, 0.5f, 0.62f}, {0.62f, 0.55f, 0.25f}};
    static const float hot[3] = {1.0f, 0.86f, 0.27f};
    for (int k = 0; k < 12; k++) {
        if (k == active || !room_layer_[k]) continue;
        const int hi = room_hov_k_ == k ? room_hov_i_ : -1;
        if (k == 2) {   // a piece: a cross and a post at its place (as its page draws it)
            pieces_fresh(L);
            for (int i = 0; i < (int)E.pieces.size(); i++) {
                if (!room_row_live(L, 2, i)) continue;
                const json& p = E.pieces[i];
                const float* c = i == hi ? hot : dim[2];
                const float x = (float)p.value("x", 0), y = (float)p.value("y", 0), z = (float)p.value("z", 0), s = 250;
                const float m[36] = {x - s, y, z, c[0], c[1], c[2], x + s, y, z, c[0], c[1], c[2], x, y, z - s, c[0], c[1], c[2],
                                     x, y, z + s, c[0], c[1], c[2], x, y, z, c[0], c[1], c[2], x, y - 900, z, c[0], c[1], c[2]};
                lines.insert(lines.end(), m, m + 36);
            }
        } else if (k < 2) {   // actors, items (the removed ones have no mark)
            const json& arr = k == 1 ? E.items : E.enemies;
            json a = json::array(), h = json::array();
            for (int i = 0; i < (int)arr.size(); i++)
                if (!arr[i].value("removed", false)) (i == hi ? h : a).push_back(arr[i]);
            placement_overlay(a, k, lines, dim[k]);
            placement_overlay(h, k, lines, hot);
        } else if (k < 5) dz_lines(L, k == 3, lines, dim[k], hi, hot);
        else if (k == 7) cams_marks(L, hi, dim[7], hot, lines);   // 08.11.2026 (S22c): the cameras, the event shots
        else if (k == 10) ccam_marks(L, hi, dim[10], hot, lines);   // 08.11.2026 (S22g): the camera collision (hi: a part)
        else if (k == 11) lights_marks(L, hi, dim[11], hot, lines);   // 09.11.2026 (S32): the light sources (their bulbs - 2D, lights_bulbs)
        else if (k >= 8) coll_marks(L, k == 9, hi, dim[8], hot, lines);   // the collision, the footsteps
        else {   // 08.11.2026 (S22b): a light - a jack at its place; an effect or a sound - a cross and a post (as the Script's marks)
            std::vector<int> rows;
            if (!sl_rows(L, k, rows)) continue;
            for (int i : rows) {
                float x, y, z;
                if (!sl_point(E.scn_atoms[i], x, y, z)) continue;
                const float* c = i == hi ? hot : dim[k];
                const float s = 250, t = k == 5 ? y + s : y, u = k == 5 ? y - s : y - 600;   // the post: through a light, up from the others
                const float m[36] = {x - s, y, z, c[0], c[1], c[2], x + s, y, z, c[0], c[1], c[2], x, y, z - s, c[0], c[1], c[2],
                                     x, y, z + s, c[0], c[1], c[2], x, t, z, c[0], c[1], c[2], x, u, z, c[0], c[1], c[2]};
                lines.insert(lines.end(), m, m + 36);
            }
        }
    }
}

// ---------------------------------------------------------------- the cameras, the collision, the footsteps (S22c)
// 08.11.2026 (S22c, D8, PLAN_43 S7): rows of the Room tab and marks in the view of the room's other pages, as the lights and the
// effects (S22b); a click on one - its page with it picked (an event shot: Script with its line); their own pages as they were
bool App::layer_rows(Loaded& L, int kind, std::vector<DzRow>& out) {
    out.clear();
    if (!L.c.is_room || kind < 7 || kind > 11) return false;
    ensure_edit(L);
    if (kind == 11) {   // 09.11.2026 (S32): the light sources - a row a light
        lights_rows(L, out);
        return true;
    }
    if (kind == 10) {   // 08.11.2026 (S22g): the camera collision - a row a part (its groups after its name; off in this state - dim)
        const CamMesh& m = L.ed.ccam;
        std::vector<int> nf(m.parts.size(), 0);
        for (int p : m.fp) nf[p]++;
        for (int p = 0; p < (int)m.parts.size(); p++) {
            DzRow r;
            r.atom = p;
            r.title = cc_title(m, p);
            const std::vector<uint32_t> tg = cc_tags(m.parts[p]);
            for (size_t t = 0; t < tg.size(); t++) r.title += strfmt(t ? ", %06X" : "  (groups %06X", tg[t]);
            if (!tg.empty()) r.title += ")";
            r.n = nf[p];
            r.dim = !ccam_part_on(L, p);
            out.push_back(r);
        }
        return true;
    }
    LayerCache& C = layer_cache_[kind - 7];
    const Bytes& b = kind == 7 ? L.ed.cams : kind == 8 ? L.ed.coll : L.ed.steps;
    if (C.f != L.c.file || C.key != b || C.lang != g_lang) {
        C.f = L.c.file;
        C.key = b;
        C.lang = g_lang;
        tcache_builds_++;   // 08.11.2026 (S22e): counted (--polish-probe)
        if (kind == 7) cams_rows(L, C.rows);
        else coll_rows(L, kind == 9, C.rows);
    }
    out = C.rows;   // (S22f) the cameras' views only: the event shots are the keys of a scene (scene_rows, its Timeline)
    return true;
}

void App::layer_pick(Loaded& L, int kind, int idx, bool look) {
    const DiscFile* f = L.c.file;
    room_open_kind_ = kind;   // its group of the Room tab open
    if (kind == 7) {
        cams_sel_ = idx;
        cams_room_f_ = f;
    } else if (kind == 10) {   // 08.11.2026 (S22g): a part of the camera collision - all its faces picked
        ccam_pick_ = ccam_mark_faces(L, idx);
        ccam_pick_f_ = f;
        ccam_drag_ = 0;
        if (manip_.busy()) manip_.reset();
    } else if (kind == 11) {   // 09.11.2026 (S32): a light source
        lights_sel_ = idx;
        lights_grp_.clear();   // (S37c) it alone
        lights_room_f_ = f;
        if (manip_.busy()) manip_.reset();
    } else {
        if (kind == 9) {
            coll_pick_[0] = 2;
            coll_pick_[1] = 0;
            coll_pick_[2] = idx;
        } else {
            coll_pick_[0] = idx >> 20;
            coll_pick_[1] = (idx >> 12) & 255;
            coll_pick_[2] = idx & 4095;
        }
        coll_pick_f_ = f;
        coll_drag_ = 0;
        if (manip_.busy()) manip_.reset();
    }
    // 03.12.2026 (S99, the player: "merge Cameras with Edit Mesh"): a camera of a room with mesh groups - its Edit Mesh, Cameras
    // unfolded, the view on the left through it and the studio's view where it was (its eye and target in sight to drag: the look
    // asked or not); through it once Edit Mesh knows its two views (ui_view.cpp, disp_look_req_)
    if (kind == 7 && cams_merged(f)) {
        if (!(sel_.f == f && sel_.k == K_DISPLAY)) {
            if (sel_.f == f) keep_view_next_ = true;   // the same room: the studio's view stays where it looks
            select(Sel{f, K_DISPLAY, -1, -1});
        }
        disp_look_req_ = idx;
        disp_look_req_f_ = f;
        disp_cams_open_ = true;
        return;
    }
    const Kind k = kind == 7 ? K_CAMS : kind == 8 ? K_COLL : kind == 10 ? K_CCOLL : kind == 11 ? K_LIGHTS : K_TRIGS;
    bool fresh = false;
    if (!(sel_.f == f && sel_.k == k)) {
        if (sel_.f == f) keep_view_next_ = true;   // the same room: the camera stays where it looks
        else fresh = true;                         // another file or page: the view is built anew (fitted to the floor)
        select(Sel{f, k, -1, -1});
    }
    // 08.11.2026 (S22f, the player: "I pick other cameras, nothing changes in the viewport"): a camera picked - the view through it
    // (from another file or page - again once the view is built: the build fitted it and dropped the camera; the crawl's find)
    if (kind == 7 && sel_.f == f && look) {
        cams_look(L, idx);
        if (fresh) cams_look_req_ = idx;
    }
}

bool App::layer_sel(Loaded& L, int kind, int idx) {
    if (kind == 7)   // (S99) on Edit Mesh: the camera its Original looks through
        return sel_.k == K_DISPLAY && sel_.f == L.c.file ? disp_cam_first(L) == idx : cams_sel_ == idx;
    if (kind == 11) return lights_room_f_ == L.c.file && lights_is_picked(idx);   // 09.11.2026 (S32; S37c: one of several)
    if (kind == 10) {   // (S22g) the part whose faces are all picked
        if (ccam_pick_f_ != L.c.file || ccam_pick_.empty()) return false;
        for (int fc : ccam_pick_)
            if (fc < 0 || fc >= (int)L.ed.ccam.fp.size() || L.ed.ccam.fp[fc] != idx) return false;
        return true;
    }
    if (coll_pick_f_ != L.c.file || coll_pick_[0] < 0 || (coll_pick_[0] == 2) != (kind == 9)) return false;
    return (coll_pick_[0] == 2 ? coll_pick_[2] : (coll_pick_[0] << 20) | (coll_pick_[1] << 12) | coll_pick_[2]) == idx;
}

const FileContent* App::side_content(const std::string& name) {
    auto it = side_c_.find(name);
    if (it != side_c_.end()) return it->second.get();
    const DiscFile* f = disc_.find(name);
    auto c = std::make_unique<FileContent>();
    if (!f || !analyze(disc_, *f, *c)) c.reset();
    return (side_c_[name] = std::move(c)).get();
}

const Vram& App::room_vram(Loaded& L) {
    if (!L.view_vram_ok) {
        L.view_vram_ok = true;
        L.view_vram = L.c.vram;
        if (const FileContent* core = side_content("CORE.DAT"))
            for (const Upload& u : core->uploads)
                for (int y = std::max(0, u.y); y < u.y + u.h && y < 512; y++)
                    for (int x = std::max(0, u.x); x < u.x + u.w && x < 1024; x++)
                        L.view_vram.px[(size_t)y * 1024 + x] = core->vram.px[(size_t)y * 1024 + x];
    }
    return L.view_vram;
}

// a model in its rest pose at a place (turn about the vertical, as the game turns an actor); flat - no picture (a kind
// from another room whose pictures could not be put into the view's video memory), a grey shape; remap - page and palette
// (tpage << 16 | clut) -> where foreign_view_tex put them
using TexRemap = std::map<uint32_t, std::pair<uint16_t, uint16_t>>;
static void actor_place(const Model& m, int x, int y, int z, int ry, bool flat, std::vector<MTri>& out, const TexRemap* remap = nullptr) {
    std::vector<std::array<float, 3>> rest(m.bones.size());
    for (size_t b = 0; b < m.bones.size(); b++) {
        const Bone& bo = m.bones[b];
        const bool par = bo.parent >= 0 && bo.parent < (int)b;
        rest[b] = {(par ? rest[bo.parent][0] : 0.f) + bo.ox, (par ? rest[bo.parent][1] : 0.f) + bo.oy, (par ? rest[bo.parent][2] : 0.f) + bo.oz};
    }
    float R[9];
    piece_rot(0, ry, 0, R);
    auto c16 = [](float f) { return (int16_t)std::max(-32768.0f, std::min(32767.0f, roundf(f))); };
    for (const APrim& p : m.prims) {
        MTri t;
        bool ok = true;
        for (int k = 0; k < 3 && ok; k++) {
            const int vi = p.vi[k];
            if (vi < 0 || vi >= (int)m.verts.size()) { ok = false; break; }
            const int b = vi < (int)m.vbone.size() && m.vbone[vi] < (int)rest.size() ? m.vbone[vi] : 0;
            const float vx = m.verts[vi][0] + (rest.empty() ? 0.f : rest[b][0]), vy = m.verts[vi][1] + (rest.empty() ? 0.f : rest[b][1]),
                        vz = m.verts[vi][2] + (rest.empty() ? 0.f : rest[b][2]);
            t.v[k].x = c16(x + R[0] * vx + R[1] * vy + R[2] * vz);
            t.v[k].y = c16(y + R[3] * vx + R[4] * vy + R[5] * vz);
            t.v[k].z = c16(z + R[6] * vx + R[7] * vy + R[8] * vz);
            t.v[k].u = (uint8_t)(p.uv[k] & 0xFF);
            t.v[k].v = (uint8_t)(p.uv[k] >> 8);
        }
        if (!ok) continue;
        bool grey = flat;
        t.tpage = p.tpage;
        t.clut = p.clut;
        if (remap) {
            auto it = remap->find(((uint32_t)p.tpage << 16) | p.clut);
            if (it != remap->end()) { t.tpage = it->second.first; t.clut = it->second.second; grey = false; }
            else grey = true;
        }
        if (grey) { t.tpage = 0xFFFF; t.clut = 0; }
        t.code = 0x34;
        t.group = 0xFFFF;
        if (grey) t.rgb[0] = t.rgb[1] = t.rgb[2] = 0x8C8C8C;
        out.push_back(t);
    }
}

// 06.10.2026 (player: "in the Studio their textures are not shown - they are just white"): a kind from another room has its
// pictures in that room's video memory. For the view (the game draws it from mods\rooms\<ROOM>\kinds): its texture pages and
// palettes are copied from there into places of the view's video memory no upload of the room or CORE takes (the frame
// buffer columns are free here); `used` marks what is taken, the triangles get the new page and palette (UV the same).
static void vram_mark(std::vector<uint8_t>& used, int x, int y, int w, int h) {
    for (int yy = std::max(0, y); yy < std::min(512, y + h); yy++)
        for (int xx = std::max(0, x); xx < std::min(1024, x + w); xx++) used[(size_t)yy * 1024 + xx] = 1;
}
static bool vram_free(const std::vector<uint8_t>& used, int x, int y, int w, int h) {
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 1024 || y + h > 512) return false;
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            if (used[(size_t)yy * 1024 + xx]) return false;
    return true;
}
static void foreign_view_tex(const Model& m, const Vram& src, Vram& dst, std::vector<uint8_t>& used, TexRemap& remap) {
    struct R { int u0 = 255, v0 = 255, u1 = 0, v1 = 0; };
    std::map<uint16_t, R> pages;
    std::map<uint16_t, int> cluts;                      // palette -> its width (16 or 256)
    for (const APrim& p : m.prims) {
        R& r = pages[p.tpage];
        for (int k = 0; k < 3; k++) {
            const int u = p.uv[k] & 0xFF, v = p.uv[k] >> 8;
            r.u0 = std::min(r.u0, u); r.u1 = std::max(r.u1, u); r.v0 = std::min(r.v0, v); r.v1 = std::max(r.v1, v);
        }
        const int depth = (p.tpage >> 7) & 3;
        if (depth < 2) cluts[p.clut] = std::max(cluts[p.clut], depth == 1 ? 256 : 16);
    }
    std::map<uint16_t, uint16_t> new_page, new_clut;
    for (auto& kv : pages) {
        const uint16_t tp = kv.first;
        const int depth = (tp >> 7) & 3, div = depth == 0 ? 4 : depth == 1 ? 2 : 1;
        const int bx = (tp & 0xF) * 64, by = ((tp >> 4) & 1) * 256;
        const int rx = kv.second.u0 / div, ry = kv.second.v0, w = kv.second.u1 / div - rx + 1, h = kv.second.v1 - ry + 1;
        bool done = false;
        for (int py = 0; py < 2 && !done; py++)
            for (int px = 0; px < 16 && !done; px++) {
                const int dx = px * 64 + rx, dy = py * 256 + ry;
                if (!vram_free(used, dx, dy, w, h)) continue;
                for (int yy = 0; yy < h; yy++)
                    for (int xx = 0; xx < w; xx++)
                        if (by + ry + yy < 512 && bx + rx + xx < 1024)
                            dst.px[(size_t)(dy + yy) * 1024 + dx + xx] = src.px[(size_t)(by + ry + yy) * 1024 + bx + rx + xx];
                vram_mark(used, dx, dy, w, h);
                new_page[tp] = (uint16_t)((tp & ~0x1Fu) | (uint16_t)px | (uint16_t)(py << 4));
                done = true;
            }
    }
    for (auto& kv : cluts) {
        const int cx = clut_x(kv.first), cy = clut_y(kv.first), w = kv.second;
        bool done = false;
        for (int y = 511; y >= 0 && !done; y--)
            for (int x = 0; x + w <= 1024 && !done; x += 16) {
                if (!vram_free(used, x, y, w, 1)) continue;
                for (int xx = 0; xx < w && cx + xx < 1024; xx++) dst.px[(size_t)y * 1024 + x + xx] = src.px[(size_t)cy * 1024 + cx + xx];
                vram_mark(used, x, y, w, 1);
                new_clut[kv.first] = (uint16_t)((x / 16) | (y << 6));
                done = true;
            }
    }
    for (const APrim& p : m.prims) {
        auto pg = new_page.find(p.tpage);
        if (pg == new_page.end()) continue;
        uint16_t cl = p.clut;
        if (((p.tpage >> 7) & 3) < 2) {
            auto c = new_clut.find(p.clut);
            if (c == new_clut.end()) continue;
            cl = c->second;
        }
        remap[((uint32_t)p.tpage << 16) | p.clut] = {pg->second, cl};
    }
}

// 01.11.2026 (STUDIO_REVIEW_1101 4.2.14: a grey raptor of ST502 in ST401 was drawn green - the view took this room's raptor):
// the kinds of other rooms of the room's enemies, each as the build gives it (convert.cpp) - this room's model when it wears the
// same pictures (species_own_model); else the kind's model with its pictures placed in the view's video memory where the build
// places them (kind_pics_view, the kinds in the build's order); when they find no place: this room's model of the body if it
// has one, else the kind's pictures in free places of the view only (the game draws it from kinds\ then). Made again only
// when the room or its kinds change: the view's video memory starts over from the room's and CORE's
// 08.11.2026 (STUDIO_REVIEW_1101 item 25): CORE's pictures over a room's video memory (the game has both)
static void with_core_vram(Vram& v, const FileContent* core) {
    if (!core) return;
    for (const Upload& u : core->uploads)
        for (int y = std::max(0, u.y); y < u.y + u.h && y < 512; y++)
            for (int x = std::max(0, u.x); x < u.x + u.w && x < 1024; x++) v.px[(size_t)y * 1024 + x] = core->vram.px[(size_t)y * 1024 + x];
}

void App::fk_prepare(Loaded& L) {
    if (!L.c.file) return;
    pieces_fresh(L);
    std::vector<std::pair<std::string, uint32_t>> kinds;
    std::string sig = L.c.file->stem + ":";
    for (const json& e : L.ed.enemies) {
        if (e.value("removed", false) || !e.count("species") || !e["species"].is_object()) continue;
        const std::string room = upper(e["species"].value("room", std::string()));
        uint32_t mo = 0;
        try { mo = (uint32_t)std::stoul(e["species"].value("model", std::string("0")), nullptr, 16); } catch (...) { continue; }
        if (room.empty() || room == L.c.file->stem || std::find(kinds.begin(), kinds.end(), std::make_pair(room, mo)) != kinds.end()) continue;
        kinds.push_back({room, mo});
        sig += strfmt(" %s %08X", room.c_str(), mo);
    }
    // 08.11.2026 (STUDIO_REVIEW_1101 item 25): the pieces of other rooms - each group once, in the build's order (convert.cpp)
    std::set<std::string> froms;
    for (const json& p : L.ed.pieces)
        if (const std::string f = p.value("from", std::string()); !f.empty()) froms.insert(upper(f));
    for (const std::string& f : froms) sig += " piece " + f;
    // 03.12.2026 (S104): the names of the copies' polygons in the lists of Edit Mesh - by the slots of the pieces made of them
    for (const std::string& f : froms) {
        std::set<int> slots;
        for (const json& p : L.ed.pieces)
            if (upper(p.value("from", std::string())) == f && !p.value("deleted", false)) slots.insert(p.value("slot", -1));
        std::string n;
        for (int s : slots) n += (n.empty() ? "" : ", ") + std::to_string(s);
        piece_copy_name_set(piece_copy_gp(f), (slots.size() > 1 ? T("pieces ", "куски ") : T("piece ", "кусок ")) + n);
    }
    // 11.11.2026 (S38d): a piece of this room's own polygons takes their textures of the mod (polygon_uv.json) - they change it too
    for (const std::string& f : froms)
        if (f.compare(0, L.c.file->stem.size() + 1, upper(L.c.file->stem) + " ") == 0) {
            uint64_t hs = 1469598103934665603ull;
            for (const PolyUV& u : L.ed.polys) {
                const uint32_t w[6] = {u.rec, ((uint32_t)u.tpage << 16) | u.clut, (uint32_t)(int)u.raw, le32(u.uv), le32(u.uv + 4),
                                       u.opq};   // 12.11.2026 (S47): Opaque - the copies take it too (piece_from_build)
                for (uint32_t x : w) hs = (hs ^ x) * 1099511628211ull;
            }
            sig += strfmt(" uv %zu %016llX", L.ed.polys.size(), (unsigned long long)hs);
            break;
        }
    if (L.fk_sig == sig) return;
    if (!L.fk_draw.empty() || !kinds.empty() || !L.fp_tris.empty() || !froms.empty()) L.view_vram_ok = false;   // the pictures before go
    L.fk_sig = sig;
    L.fk_draw.clear();
    L.fp_tris.clear();
    L.fp_where.clear();
    room_vram(L);
    if (kinds.empty() && froms.empty()) return;
    const FileContent* core = side_content("CORE.DAT");
    std::vector<uint8_t> known((size_t)1024 * 512, 0);
    for (const Upload& u : L.c.uploads) vram_mark(known, u.x, u.y, u.w, u.h);
    if (core) for (const Upload& u : core->uploads) vram_mark(known, u.x, u.y, u.w, u.h);
    std::vector<uint8_t> taken = known;
    auto part_of = [](const FileContent* c, uint32_t mo) -> const ActorPart* {
        if (c)
            for (const ActorPart& a : c->actors)
                if (a.block >= 0 && a.block < (int)c->blocks.size() && ((c->blocks[a.block].dest + a.model.hdr) & 0x1FFFFFu) == (mo & 0x1FFFFFu)) return &a;
        return nullptr;
    };
    std::vector<std::pair<std::string, uint32_t>> rest;   // no place where the build puts them, no body here
    for (auto& k : kinds) {
        FkDraw& d = L.fk_draw[k];
        const FileContent* src = side_content(k.first + ".DAT");
        const ActorPart* sa = part_of(src, k.second);
        if (!sa) continue;                                 // how 4
        bool body = false;
        if (const uint32_t own = species_own_model(*src, k.second, L.c, &body)) { d.src = &L.c; d.model = own; d.how = 0; continue; }
        Vram sv = src->vram;                               // with CORE's over it, as the build has it
        if (core)
            for (const Upload& u : core->uploads)
                for (int y = std::max(0, u.y); y < u.y + u.h && y < 512; y++)
                    for (int x = std::max(0, u.x); x < u.x + u.w && x < 1024; x++) sv.px[(size_t)y * 1024 + x] = core->vram.px[(size_t)y * 1024 + x];
        const KindPicsAt kp = kind_pics_view(sa->model, sv, L.view_vram, known, taken);
        if (kp.ok) {   // the copy of its model gets these pages and palettes (kind_pics_patch)
            d.src = src; d.model = k.second; d.how = 1;
            d.where = kp.where.empty() ? "all there already" : kp.where;
            for (const APrim& p : sa->model.prims) {
                const auto pg = kp.page.find(p.tpage);
                const uint16_t tp = pg != kp.page.end() ? pg->second : p.tpage;
                const auto cl = kp.clut.find(p.clut);
                d.remap[((uint32_t)p.tpage << 16) | p.clut] = {tp, cl != kp.clut.end() && ((tp >> 7) & 3) < 2 ? cl->second : p.clut};
            }
        } else if (body) {                                 // this room's model of the body, the first as species_put takes it
            const RamBlock& sb = src->blocks[sa->block];
            const uint64_t key = actor_key_blk(sb.data, sb.dest, sa->model.hdr);
            for (const ActorPart& a : L.c.actors)
                if (a.block >= 0 && a.block < (int)L.c.blocks.size() && a.model.bones.size() == sa->model.bones.size() &&
                    actor_key_blk(L.c.blocks[a.block].data, L.c.blocks[a.block].dest, a.model.hdr) == key) {
                    d.src = &L.c; d.model = L.c.blocks[a.block].dest + a.model.hdr; d.how = 2;
                    break;
                }
        } else rest.push_back(k);
    }
    // 08.11.2026 (item 25): the pieces' pictures after the kinds' where the build puts them (kind_pics_here, the same places):
    // its triangles get those pages and palettes; no place - the pages it had (the game shows it in wrong colors)
    for (const std::string& f : froms) {
        char room[16] = {};
        unsigned g = 0;
        if (sscanf(f.c_str(), "%15s %x", room, &g) != 2) continue;
        const FileContent* src = side_content(std::string(room) + ".DAT");
        std::vector<MTri> tris;
        std::vector<BakeGroup> kg;   // (S104) the groups its triangles' records are of: the copy's own, else its room's
        PieceFrom pf;   // 11.11.2026 (S38d): a piece of picked polygons - they, about their middle, as the build copies them
        if (src && piece_from_parse(f, pf) && pf.polys) {
            const bool here = L.c.file && upper(std::string(room)) == upper(L.c.file->stem);
            Bytes grp;
            if (!piece_from_build(*src, pf, &grp, &tris, nullptr, nullptr, here ? &L.ed.polys : nullptr) || grp.size() < 12) continue;
            BakeGroup b;
            b.nt = le16(&grp[8]);
            b.nq = le16(&grp[10]);
            b.tri_off = 12;
            b.quad_off = 12 + b.nt * 40u;
            kg.push_back(b);
        } else if (!src || !piece_group(*src, g, nullptr, &tris)) continue;   // the build stops: no such group there
        else kg = bake_groups(*src);
        // 03.12.2026 (S104): its polygons' keys - one copy of the build for each "from" text, a polygon by its record there (the
        // copy of a whole group has the group's records as they are)
        const uint32_t cgp = piece_copy_gp(f);
        for (MTri& t : tris) {
            PolyKey k;
            if (poly_of(kg, t, k) && k.i >= 0 && k.i <= 0xFFFF) {
                t.cgp = cgp;
                t.ci = (uint16_t)k.i;
            }
        }
        Model fm;
        for (const MTri& t : tris) {
            APrim p{};
            p.tpage = t.tpage;
            p.clut = t.clut;
            for (int k = 0; k < 3; k++) p.uv[k] = (uint16_t)(t.v[k].u | (t.v[k].v << 8));
            fm.prims.push_back(p);
        }
        Vram sv = src->vram;
        with_core_vram(sv, core);
        const KindPicsAt kp = kind_pics_view(fm, sv, L.view_vram, known, taken);
        if (kp.ok) {
            for (MTri& t : tris) {
                const auto pg = kp.page.find(t.tpage);
                const uint16_t tp = pg != kp.page.end() ? pg->second : t.tpage;
                const auto cl = kp.clut.find(t.clut);
                if (cl != kp.clut.end() && ((tp >> 7) & 3) < 2) t.clut = cl->second;
                t.tpage = tp;
            }
            L.fp_where[f] = kp.where.empty() ? "all there already" : kp.where;
        } else L.fp_where[f] = "";
        L.fp_tris[f] = std::move(tris);
    }
    for (auto& k : rest) {   // drawn from kinds\ in the game (its own pictures): in places the build's ones leave free
        FkDraw& d = L.fk_draw[k];
        const FileContent* src = side_content(k.first + ".DAT");
        if (const ActorPart* sa = part_of(src, k.second)) {
            d.src = src; d.model = k.second; d.how = 3;
            foreign_view_tex(sa->model, src->vram, L.view_vram, taken, d.remap);
        }
    }
}

const FkDraw* App::fk_of(Loaded& L, const json& e) {
    if (!L.c.file || !e.count("species") || !e["species"].is_object()) return nullptr;
    const std::string room = upper(e["species"].value("room", std::string()));
    uint32_t mo = 0;
    try { mo = (uint32_t)std::stoul(e["species"].value("model", std::string("0")), nullptr, 16); } catch (...) { return nullptr; }
    if (room.empty() || room == L.c.file->stem) return nullptr;
    fk_prepare(L);
    const auto it = L.fk_draw.find({room, mo});
    return it == L.fk_draw.end() ? nullptr : &it->second;
}

// 01.11.2026 (STUDIO_REVIEW_1101 4.2.14) checks without a person (--shot, near the end of the run): --foreign-probe
// ROOM[:actor],... - for each, the look of the game whose home is ROOM (that actor of it) added as Add here (Any enemy) adds
// it, side by side on the room's biggest floor; how the view draws each (fk_prepare: whose model, the pages and palettes, the
// mean colour of its texels as drawn, in its room and of this room's model of the body); undone and redone; saved and built
// into <ROOM>.DAT next to the shot (the build's words on its pictures, the places compared, the mean colour of each model the
// built file's records name, from the built file's video memory). Report: <shot>.foreign.txt
void App::foreign_probe(Loaded& L) {
    if (foreign_probe_.empty()) return;
    static int base = -1;
    static std::vector<int> added;
    static float at[3] = {0, 0, 0};
    if (base < 0) {
        if (frame_no < std::max(30, shot_after - 100) || ((!lib_.ready.load() || !flags_ready_.load()) && frame_no < shot_after - 60)) return;
        base = frame_no;
    }
    const int frame = frame_no - base + 1;
    RoomEdit& E = L.ed;
    const std::string rep_path = shot_path + ".foreign.txt";
    auto out = [&](const std::string& s) {
        Bytes was;
        read_file(u8path(rep_path), was);
        write_text(u8path(rep_path), std::string(was.begin(), was.end()) + s);
    };
    using Remap = std::map<uint32_t, std::pair<uint16_t, uint16_t>>;
    // the mean colour of a model's texels (one per corner, as model_look) in a video memory, its pages and palettes moved by rm
    auto mean = [](const Vram& v, const Model& m, const Remap* rm) {
        double r = 0, g = 0, b = 0;
        int n = 0;
        std::vector<uint32_t> px;
        for (const APrim& p : m.prims) {
            if (p.part == 0) continue;
            uint16_t tp = p.tpage, cl = p.clut;
            if (rm) {
                const auto it = rm->find(((uint32_t)p.tpage << 16) | p.clut);
                if (it == rm->end()) continue;
                tp = it->second.first;
                cl = it->second.second;
            }
            for (int k = 0; k < 3; k++) {
                v.decode_rect(tp, clut_x(cl), clut_y(cl), p.uv[k] & 0xFF, p.uv[k] >> 8, 1, 1, px);
                const uint32_t c = px.empty() ? 0u : px[0];
                if (!(c >> 24)) continue;
                r += c & 255; g += (c >> 8) & 255; b += (c >> 16) & 255; n++;
            }
        }
        return n ? strfmt("%.0f %.0f %.0f", r / n, g / n, b / n) : std::string("-");
    };
    auto part_in = [](const FileContent* c, uint32_t mo) -> const ActorPart* {
        if (c)
            for (const ActorPart& a : c->actors)
                if (a.block >= 0 && a.block < (int)c->blocks.size() && ((c->blocks[a.block].dest + a.model.hdr) & 0x1FFFFFu) == (mo & 0x1FFFFFu)) return &a;
        return nullptr;
    };
    auto page_s = [](uint16_t tp) {
        static const int bits[4] = {4, 8, 15, 15};
        return strfmt("page %d,%d %d-bit", (tp & 0xF) * 64, ((tp >> 4) & 1) * 256, bits[(tp >> 7) & 3]);
    };
    auto kinds_now = [&]() {
        int n = 0;
        for (auto& kv : L.fk_draw) n += kv.second.how == 1 || kv.second.how == 3;
        return strfmt("enemies %d, kinds of other rooms %d (own pictures drawn %d)", (int)E.enemies.size(), (int)L.fk_draw.size(), n);
    };
    if (frame == 1) {
        write_text(u8path(rep_path), "");
        added.clear();
        const std::vector<EnemyLook> looks = enemy_looks();
        out(strfmt("%s: looks of the game %d (library %s)\n", L.c.file->stem.c_str(), (int)looks.size(), lib_.ready.load() ? "ready" : "NOT ready"));
        for (auto& l : looks)
            if (l.kind == 2) out(strfmt("  raptor look: %s, home %s, colour %s, look %016llx\n", l.name.c_str(), l.full->f ? l.full->f->stem.c_str() : "-",
                                        l.full->color.c_str(), (unsigned long long)l.look));
        const FloorRec* big = nullptr;   // the middle of the room's biggest floor, the kinds side by side along its longer side
        for (const auto& row : L.c.room.coll.floors)
            for (const FloorRec& f : row)
                if (!big || (int64_t)f.sx * f.sz > (int64_t)big->sx * big->sz) big = &f;
        if (big) { at[0] = big->x + big->sx * 0.5f; at[1] = (big->h[0] + big->h[3]) * 0.5f; at[2] = big->z + big->sz * 0.5f; }
        std::vector<std::string> want;
        std::stringstream ss(foreign_probe_);
        for (std::string w; std::getline(ss, w, ',');) if (!w.empty()) want.push_back(w);
        const bool along_x = !big || big->sx >= big->sz;
        for (size_t k = 0; k < want.size(); k++) {
            const size_t colon = want[k].find(':');
            const std::string room = upper(want[k].substr(0, colon)), actor = colon == std::string::npos ? std::string() : want[k].substr(colon + 1);
            const EnemyLook* pick = nullptr;
            for (auto& l : looks)
                if (l.full->f && l.full->f->stem == room && (actor.empty() || l.full->actor == actor) && (!pick || l.full->nmot > pick->full->nmot)) pick = &l;
            if (!pick) { out(want[k] + ": no look of the game has its home there\n"); continue; }
            const float off = ((float)k - (float)(want.size() - 1) * 0.5f) * 1200.0f;
            const int i = add_any_enemy(L, *pick, at[0] + (along_x ? off : 0.0f), at[1], at[2] + (along_x ? 0.0f : off));
            added.push_back(i);
            out(strfmt("added %s (kind %d, %s, colour %s, home %s, model %08X) -> entry %d\n", pick->name.c_str(), pick->kind, pick->full->actor.c_str(),
                       pick->full->color.c_str(), room.c_str(), pick->full->model, i));
        }
        E.hist_next = T("Kinds of other rooms added", "Добавление: виды других комнат");
        if (!added.empty()) { edit_sel_ = added.back(); edit_scroll_ = true; }
        placement_refresh(L, 0);
        out(kinds_now() + "\n");
    }
    if (frame == 5) {   // how the view draws each
        static const char* hows[5] = {"this room's model (it wears the same pictures)", "its own model, its pictures where the build puts them",
                                      "this room's model of the body (no place here for its own pictures)",
                                      "its own model, its pictures in free places of the view (the game draws it from kinds)", "no model"};
        for (int i : added) {
            if (i < 0 || i >= (int)E.enemies.size()) continue;
            const json& e = E.enemies[i];
            if (!e.count("species")) { out(strfmt("entry %d: this room's own record of that look (model %s)\n", i, e.value("model", std::string()).c_str())); continue; }
            const std::string home = e["species"].value("room", std::string());
            uint32_t mo = 0;
            try { mo = (uint32_t)std::stoul(e["species"].value("model", std::string("0")), nullptr, 16); } catch (...) {}
            const FkDraw* d = fk_of(L, e);
            const FileContent* hc = side_content(home + ".DAT");
            const ActorPart* ha = part_in(hc, mo);
            if (home == L.c.file->stem) { out(strfmt("entry %d: %s %08X - this room's own model, drawn as the room's own\n", i, home.c_str(), mo)); continue; }
            if (!d || !ha) { out(strfmt("entry %d: %s %08X - not drawn\n", i, home.c_str(), mo)); continue; }
            out(strfmt("entry %d: kind %d from %s, model %08X: %s\n", i, jint(e, "kind"), home.c_str(), mo, hows[std::clamp(d->how, 0, 4)]));
            if (d->how == 0 || d->how == 2) out(strfmt("  drawn: %s model %08X\n", L.c.file->stem.c_str(), d->model));
            if (d->how == 1) out("  the build's places: " + d->where + "\n");
            std::set<std::string> lines;
            for (auto& kv : d->remap) {
                const uint16_t tp = (uint16_t)(kv.first >> 16), cl = (uint16_t)kv.first;
                lines.insert(strfmt("  %s palette %d,%d -> %s palette %d,%d%s", page_s(tp).c_str(), clut_x(cl), clut_y(cl), page_s(kv.second.first).c_str(),
                                    clut_x(kv.second.second), clut_y(kv.second.second), kv.second.first == tp && kv.second.second == cl ? " (stays)" : ""));
            }
            for (auto& s : lines) out(s + "\n");
            const ActorPart* da = part_in(d->src, d->model);
            std::string here_body = "-";
            bool body = false;
            species_own_model(*hc, mo, L.c, &body);
            if (body)
                for (const ActorPart& a : L.c.actors)
                    if (a.block >= 0 && a.block < (int)L.c.blocks.size() && a.model.bones.size() == ha->model.bones.size() &&
                        actor_key_blk(L.c.blocks[a.block].data, L.c.blocks[a.block].dest, a.model.hdr) ==
                            actor_key_blk(hc->blocks[ha->block].data, hc->blocks[ha->block].dest, ha->model.hdr)) {
                        uint64_t lk = 0;
                        std::string col;
                        model_look(L.c.vram, a.model, lk, col);
                        here_body = mean(L.c.vram, a.model, nullptr) + " (" + col + ")";
                        break;
                    }
            uint64_t hl = 0;
            std::string hcol;
            model_look(hc->vram, ha->model, hl, hcol);
            out(strfmt("  mean colour drawn %s; in %s %s (%s); this room's model of the body %s\n",
                       da ? mean(L.view_vram, da->model, d->how == 1 || d->how == 3 ? &d->remap : nullptr).c_str() : "-", home.c_str(),
                       mean(hc->vram, ha->model, nullptr).c_str(), hcol.c_str(), here_body.c_str()));
        }
    }
    if (frame == 9 || frame == 13) {   // the history: the adds go and come back, the view with them
        if (frame == 9) edit_undo(L);
        else edit_redo(L);
        fk_prepare(L);
        out(strfmt("%s -> %s; %s\n", frame == 9 ? "undo" : "redo", E.msg.c_str(), kinds_now().c_str()));
    }
    if (frame == 17) {   // saved and built: the build's words, the places compared, the built file read back
        const bool saved = save_edit(L, 1, false);
        const fs::path md = room_mods_dir(*L.c.file);
        const fs::path dat = u8path(shot_path).parent_path() / u8path(L.c.file->stem + ".DAT");
        ConvertReport rep;
        const bool built = convert_room(disc_, *L.c.file, md, dat, rep);
        out(strfmt("save: %s; build: %s, errors %d\n", saved ? "ok" : E.msg.c_str(), built ? "ok" : "failed", rep.errors));
        std::string all;
        for (const std::string& s : rep.lines) {
            all += s + "\n";
            if (s.find("kind") != std::string::npos || s.find("pictures") != std::string::npos) out("  build: " + s + "\n");
        }
        for (auto& kv : L.fk_draw)
            if (kv.second.how == 1)
                out(strfmt("%s %08X: the view's places %s the build's\n", kv.first.first.c_str(), kv.first.second,
                           all.find(kv.second.where) != std::string::npos ? "are" : "are NOT"));
        Bytes raw;
        FileContent fc;
        if (built && read_file(dat, raw) && analyze_raw(disc_, *L.c.file, raw, fc) && fc.is_room) {
            const json en = room_enemies_json(fc);
            std::set<uint32_t> seen;
            if (en.is_object() && en.count("enemies"))
                for (auto& r : en["enemies"]) {
                    uint32_t mo = 0;
                    try { mo = (uint32_t)std::stoul(r.value("model", std::string("0")), nullptr, 16); } catch (...) { continue; }
                    if (!seen.insert(mo).second) continue;
                    const ActorPart* a = part_in(&fc, mo);
                    out(strfmt("built file: model %08X (%s): %s\n", mo, part_in(&L.c, mo) ? "this room's" : "a copy",
                               a ? ("mean colour " + mean(fc.vram, a->model, nullptr)).c_str() : "not in the room block (memory for mods)"));
                }
        } else out("built file: not read back\n");
    }
    if (frame == 21) {   // the shot: the added ones in the middle
        v3d_.focus(at[0], at[1] - 900.0f, at[2], 3600.0f);
        foreign_probe_.clear();
    }
}

static int pieces_to_every_entry(std::string& script);

int App::states_fresh(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!L.c.is_room || !L.c.room.script_size) return 0;
    ensure_edit(L);
    std::string err;
    if (!(E.states_ok && E.states_from == E.script)) {
        E.states_ok = true;
        E.states_from = E.script;
        E.states = RoomStates();
        if (!E.scn_im_ok && script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, E.scn_im, err)) E.scn_im_ok = true;
        std::vector<ScriptAtom> atoms;
        if (E.scn_im_ok && script_from_text(E.scn_im, E.script, atoms, err)) E.states = room_states(L.c.room, E.scn_im, atoms);
        if (E.state_view >= (int)E.states.list.size()) E.state_view = -1;
        std::string s = E.script;   // (S50) the player's new pieces in a branch of the start (the bar offers to move them)
        E.new_in_branch = pieces_to_every_entry(s);
    }
    return (int)E.states.list.size();
}

// 13.11.2026 (S50): ui.h
void App::pieces_view_off(Loaded& L, json& all) {
    states_fresh(L);
    const std::set<int64_t>* sh = L.ed.shown_now();
    for (auto& p : all) {
        const bool item = p.value("item", false);   // an item model: no CREATE of a state (as before S50), the game takes it
        if ((!item && sh && !sh->count(p.value("at", (int64_t)-1))) || (!view_dyn_ && kind_dynamic(piece_kind(L, p)))) p["off"] = true;
        // 13.11.2026 (S56, the player in ST204: "where are the safe's pieces, why can I not show them?"): a piece only a scene
        // shows (the 3D safe 102BD0 and its door 1028EC) is in All states as any dynamic piece - Dynamic on: drawn at its place,
        // off: out (S53 kept it out with Dynamic on too); the layers still leave it out (groups_here)
    }
}

// 06.11.2026 (ui_rooms.cpp): the room's own triangles as room_view_tris places them - the script's pieces at their places, the
// item models, the state of the room picked - without the item boxes and the enemies (they are no polygons of the room mesh)
// 13.11.2026 (S50): the scene's step picked; Dynamic off - none of the pieces the game changes; dyn - which triangles are of them
// 13.11.2026 (S52): whole - every piece at each of its places (the bake, the layers: not of what the view shows)
std::vector<MTri> App::room_body_tris(Loaded& L, bool foreign, std::vector<uint8_t>* dyn, bool whole) {
    ensure_edit(L);
    pieces_fresh(L);
    json all = L.ed.pieces;
    for (auto& m : room_item_models(L.c, L.ed.script, L.ed.items)) all.push_back(m);
    if (!whole) pieces_view_off(L, all);
    if (foreign) fk_prepare(L);   // 11.11.2026 (S38d): the pieces of other rooms and of picked polygons - after the room's own
    std::vector<int> src;
    std::vector<MTri> out = room_tris_placed(L.c, all, dyn ? &src : nullptr, foreign ? &L.fp_tris : nullptr, nullptr, !whole);   // (S53)
    polys_apply(L.ed.polys, out, out.size());   // 10.11.2026 (S37): the polygons' textures
    if (dyn) {
        dyn->assign(out.size(), 0);
        std::vector<int8_t> kd(all.size(), -1);
        for (size_t t = 0; t < out.size() && t < src.size(); t++) {
            const int e = src[t];
            if (e < 0 || e >= (int)all.size()) continue;
            if (kd[(size_t)e] < 0) kd[(size_t)e] = kind_dynamic(piece_kind(L, all[(size_t)e])) ? 1 : 0;
            (*dyn)[t] = (uint8_t)kd[(size_t)e];
        }
    }
    return out;
}

std::vector<MTri> App::room_view_tris(Loaded& L) {
    ensure_edit(L);
    pieces_fresh(L);
    // 06.10.2026: item models where the game puts them (pieces.cpp room_item_models), with the pieces of the script
    json all = L.ed.pieces;
    // 01.11.2026: a state of the room - the commands it does not leave shown draw nothing (13.11.2026, S50: the scene's step,
    // Dynamic off - the pieces the game changes and the item models)
    json items = room_item_models(L.c, L.ed.script, L.ed.items);
    for (auto& m : items) all.push_back(m);
    pieces_view_off(L, all);
    std::vector<int> src;   // 01.11.2026 (4.2.10): whose each triangle is (pick_fill)
    fk_prepare(L);          // 08.11.2026 (item 25): the pieces of other rooms with their pictures, before they are placed
    std::vector<MTri> out = room_tris_placed(L.c, all, &src, &L.fp_tris, nullptr, true);   // (S53) the animated as they rest
    polys_apply(L.ed.polys, out, out.size());   // 10.11.2026 (S37): the polygons' textures
    // 10.11.2026 (S37h, player: "in the other modes the room shows as I changed it in Display"): what Display's Modern leaves out
    // goes, its moves for real, the marks' Two-sided (ui_rooms.cpp disp_view_compose)
    std::vector<uint8_t> two;
    std::vector<std::array<float, 3>> tmv;   // 13.11.2026 (S52): each triangle's move - the game's depth step of it
    if (view_bake_) disp_view_compose(L, out, src, two, &tmv);
    const size_t n_room = out.size();
    // 06.10.2026 (player: "what I add is not seen in the view - make it seen"): the common item box (CORE) at each item that
    // has it, and every enemy of the room - the game's and the added ones - in its rest pose at its place
    if (const FileContent* core = side_content("CORE.DAT")) {
        std::vector<MTri> box;
        for (const MeshPart& mp : core->meshes)
            for (size_t k = 0; k < mp.hdrs.size(); k++)
                if (((mp.block_dest + mp.hdrs[k]) & 0x1FFFFFu) == 0x180000u)
                    for (const MTri& t : mp.tris) if (t.group == (uint16_t)k) box.push_back(t);
        for (auto& m : items) {
            if (!m.value("core_box", false)) continue;
            float R[9];
            piece_rot(m.value("rx", 0), m.value("ry", 0), m.value("rz", 0), R);
            const float px = (float)m.value("x", 0), py = (float)m.value("y", 0), pz = (float)m.value("z", 0);
            for (MTri t : box) {
                for (int k = 0; k < 3; k++) {
                    const float x = t.v[k].x, y = t.v[k].y, z = t.v[k].z;
                    t.v[k].x = (int16_t)lroundf(px + R[0] * x + R[1] * y + R[2] * z);
                    t.v[k].y = (int16_t)lroundf(py + R[3] * x + R[4] * y + R[5] * z);
                    t.v[k].z = (int16_t)lroundf(pz + R[6] * x + R[7] * y + R[8] * z);
                }
                t.group = 0xFFFF;
                out.push_back(t);
            }
        }
    }
    const size_t n_box = out.size();   // 01.11.2026 (4.2.10): the enemies from here on
    // 06.10.2026: kinds of other rooms - their pictures copied into free places of the view's video memory (foreign_view_tex).
    // 01.11.2026 (4.2.14): as the build gives them - this room's model only when it wears the same pictures, else the kind's own
    // pictures where the build puts them (fk_prepare: once per room and kinds, not per drag)
    fk_prepare(L);
    std::vector<MvActorAt> mv_at;   // 01.11.2026 (item 20): each enemy's triangles, its model and place (models of mods, mods_room)
    std::vector<int> enemy_of;      // 08.11.2026 (item 23): whose each enemy triangle is (a click on it picks that enemy)
    // 11.11.2026 (S38e, the player: "when the script plays, hide by default the dummies placed in the room"): none while the
    // Timeline shows the run's actors at the playhead (Placed actors: these too)
    const bool dummies_off = stl_actors_on(L) && !placed_actors();
    for (size_t ei = 0; ei < L.ed.enemies.size() && !dummies_off; ei++) {
        const json& e = L.ed.enemies[ei];
        if (e.value("removed", false) || !e.count("x") || !e.count("z")) continue;
        uint32_t addr = 0;
        try { addr = (uint32_t)std::stoul(e.value("model", std::string("0")), nullptr, 16); } catch (...) { continue; }
        const FileContent* src = &L.c;
        const TexRemap* rm = nullptr;
        if (const FkDraw* d = fk_of(L, e)) {      // a kind from another room
            src = d->src;
            addr = d->model;
            if (d->how == 1 || d->how == 3) rm = &d->remap;
        }
        if (!src) continue;
        for (const ActorPart& a : src->actors)
            if (((a.block_dest + a.model.hdr) & 0x1FFFFFu) == (addr & 0x1FFFFFu)) {
                const size_t from = out.size();
                actor_place(a.model, e.value("x", 0), e.value("y", 0), e.value("z", 0), e.value("rotation", 0), false, out, rm);
                enemy_of.resize(out.size() - n_box, (int)ei);
                if (a.block >= 0 && a.block < (int)src->blocks.size()) {
                    MvActorAt at;
                    at.from = from;
                    at.to = out.size();
                    at.key = actor_key_blk(src->blocks[(size_t)a.block].data, src->blocks[(size_t)a.block].dest, a.model.hdr);
                    piece_rot(0, e.value("rotation", 0), 0, at.m);
                    at.m[9] = (float)e.value("x", 0); at.m[10] = (float)e.value("y", 0); at.m[11] = (float)e.value("z", 0);
                    at.how = strfmt("enemy at %d,%d,%d facing %d (rest pose)", e.value("x", 0), e.value("y", 0), e.value("z", 0), e.value("rotation", 0));
                    mv_at.push_back(at);
                }
                break;
            }
    }
    // the view keeps decoded pages by page and palette: when what stands at the copied places changed, they go
    if (L.fk_sig != view_fk_sig_) { view_fk_sig_ = L.fk_sig; v3d_.forget_pages(); }
    // (S37h: the marks' Two-sided in the click list - mods_room keeps it in step with out, room_mesh draws the back by it)
    std::vector<View3D::TriFx> fx2(out.size());
    for (size_t i = 0; i < two.size() && i < fx2.size(); i++) {
        fx2[i].two_sided = (two[i] & 1) != 0;
        fx2[i].zback = (two[i] & 4) != 0;   // 12.11.2026 (S45): a twin that loses - in place, behind by depth (disp_view_compose)
        fx2[i].one = (two[i] & 8) != 0;     // 20.11.2026 (S77): One-sided - only its front (disp_view_compose)
    }
    for (size_t i = 0; i < tmv.size() && i < fx2.size(); i++) memcpy(fx2[i].mv, tmv[i].data(), sizeof fx2[i].mv);   // (S52)
    pick_fill(L, out, src, n_room, n_box, all, &fx2, &enemy_of);   // 01.11.2026 (4.2.10): a click on them (mesh_pick)
    mods_room(L, out, src, n_room, n_box, all, mv_at);   // 01.11.2026 (item 20): models of mods in place of the game's
    return out;
}

// 09.11.2026 (S36): the game's own view keeps the back of a see-through polygon, of one whose texture window has a transparent
// texel or the black-and-yellow marking, of one in the player's list (twosided.h) - the room's polygons and its pieces, not the
// enemies (pick_tris_ of room_view_tris says whose each one is: one per triangle while mods_room keeps them in step)
void App::room_mesh(Loaded& L, bool keep_view) {
    view_dummies_off_ = stl_actors_on(L) && !placed_actors();   // 11.11.2026 (S38e): without the placed actors (scenario_viewport)
    std::vector<MTri> tris = room_view_tris(L);
    const Vram& vr = room_vram(L);
    view_ts_ = two_sided_rule(tris, vr, two_sided_room_code(L.c.file->stem), &ts_cache_);
    view_fx_.assign(tris.size(), View3D::TriFx());
    const bool whose = pick_f_ == L.c.file && pick_tris_.size() >= tris.size();
    for (size_t i = 0; i < tris.size(); i++) {
        if (whose && pick_tris_[i].kind == 4) view_ts_[i] = 0;   // an enemy: a model of the game, not the room's
        view_fx_[i].two_sided = whose && pick_tris_[i].two == 1;   // 10.11.2026 (S37h): Display's Two-sided (disp_view_compose)
        view_fx_[i].zback = whose && pick_tris_[i].zb;   // 12.11.2026 (S45): Display's twins that lose - behind by depth, in place
        if (whose) memcpy(view_fx_[i].mv, pick_tris_[i].mv, sizeof view_fx_[i].mv);   // 13.11.2026 (S52): the game's depth step
        view_fx_[i].one = whose && pick_tris_[i].one;   // 20.11.2026 (S77): Display's One-sided - only its front
        view_fx_[i].tex_two = !view_fx_[i].one && two_sided_back(view_ts_[i]);
        if (whose && view_fx_[i].tex_two && !pick_tris_[i].two) pick_tris_[i].two = 2;
    }
    // 09.12.2026 (S113): the bake's smoothing as the game draws it - the room's polygons and its pieces (smooth_fx), with Display's
    // state in the view (view_bake_); view_tris_ keeps the room's own colours (Lit "As in the game" bakes the relight map from them,
    // as the game from the colours in memory)
    std::vector<MTri> sm_tris;
    smooth_n_ = 0;
    if (view_bake_ && whose) {
        std::vector<uint8_t> use(tris.size(), 0);
        for (size_t i = 0; i < tris.size(); i++) use[i] = pick_tris_[i].kind <= 1;
        smooth_n_ = smooth_fx(L, tris, &use, sm_tris, view_fx_);
    }
    v3d_.set_mesh(sm_tris.empty() ? tris : sm_tris, vr, keep_view, &view_fx_);
    view_tris_ = std::move(tris);   // 10.11.2026 (S37j): Lit "As in the game" bakes these (lights_game) and sets its light again
    view_gen_ = v3d_.mesh_gen();    // while the view shows them
}

// 21.12.2026 (S176, the game session from his slot 8: in ST206 the box he pushed left a dark baked patch where it had stood):
// the game draws the receiver of each of its pairs DC_ROOM_SUBST "receiver=source" with the source's model and the source's
// map (DC_ROOM_SUBST_WHOLE, DC_ROOM_SUBST_STUDIO_MAP), so the source's map is the receiver's too. Here - the geometry (bake_sig)
// of the groups that move in the receivers of room st: their story file calls them "moves", their display bake's "groups" holds
// their geometry. The pairs as the game has them: RoomBake\game\dc_env.txt holds the dev's keys (none there - the game's own
// "ST206=ST107", pt_renderer.c rsub_env; "0" - none); none while DC_ROOM_SUBST_WHOLE or DC_ROOM_SUBST_STUDIO_MAP is 0 there (the
// receivers draw their own static with their own maps then). rooms: the receivers some group moves in ("ST206")
static std::set<uint32_t> shared_map_moving_sigs(const fs::path& bd, const std::string& st, std::string& rooms) {
    std::set<uint32_t> out;
    rooms.clear();
    if (bd.empty() || st.empty()) return out;
    std::map<std::string, std::string> keys;
    Bytes eb;
    if (read_file(bd / "game" / "dc_env.txt", eb)) {
        std::string line;
        auto take = [&]() {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            if (!line.empty() && line[0] != '#' && eq != std::string::npos && eq > 0) keys[line.substr(0, eq)] = line.substr(eq + 1);
            line.clear();
        };
        for (uint8_t c : eb) {
            if (c == '\n') take();
            else line += (char)c;
        }
        take();
    }
    auto off = [&](const char* k) {
        const auto it = keys.find(k);
        return it != keys.end() && !it->second.empty() && it->second[0] == '0';
    };
    if (off("DC_ROOM_SUBST_WHOLE") || off("DC_ROOM_SUBST_STUDIO_MAP")) return out;
    const auto ek = keys.find("DC_ROOM_SUBST");
    const std::string e = ek != keys.end() ? ek->second : std::string("ST206=ST107");
    if (e == "0") return out;
    auto up = [](std::string s) {
        for (char& c : s) c = (char)toupper((unsigned char)c);
        return s;
    };
    const std::string src = up("ST" + st);
    std::vector<std::string> recv;
    size_t p = 0;
    for (int pairs = 0; p < e.size() && pairs < 16;) {   // as rsub_env reads them: "a=b" pairs by , or ; (spaces between)
        while (p < e.size() && (e[p] == ' ' || e[p] == ',' || e[p] == ';')) p++;
        size_t q = p;
        while (q < e.size() && e[q] != '=' && e[q] != ',' && e[q] != ';') q++;
        if (q >= e.size() || e[q] != '=') {
            p = q;
            continue;
        }
        const std::string d = up(e.substr(p, q - p));
        size_t r = ++q;
        while (r < e.size() && e[r] != ',' && e[r] != ';' && e[r] != ' ') r++;
        const std::string s = up(e.substr(q, r - q));
        while (r < e.size() && e[r] != ',' && e[r] != ';') r++;
        p = r;
        if (d.empty() || s.empty()) continue;
        pairs++;
        if (s == src && d != src && std::find(recv.begin(), recv.end(), d) == recv.end()) recv.push_back(d);
    }
    auto str_of = [](const json& o, const char* k) {
        return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
    };
    for (const std::string& d : recv) {
        json sj, dj;
        if (!read_json_file(bd / "story" / u8path(d + ".json"), sj) || !read_json_file(bd / "display" / u8path(d + ".json"), dj) ||
            !sj.contains("groups") || !sj["groups"].is_object() || !dj.contains("groups") || !dj["groups"].is_object()) {
            std::fprintf(stderr, "lights: %s is drawn with the map of %s, but its story file or display bake is not there - its moving "
                                 "groups are not known%c", d.c_str(), src.c_str(), 10);
            continue;
        }
        const json& dg = dj["groups"];
        int n = 0;
        for (auto it = sj["groups"].begin(); it != sj["groups"].end(); ++it) {
            uint32_t sig = 0;
            if (str_of(it.value(), "kind") != "moves" || !dg.contains(it.key()) || !hex_parse(str_of(dg[it.key()], "sig"), sig)) continue;
            out.insert(sig);
            n++;
        }
        if (n) rooms += (rooms.empty() ? "" : ", ") + d;
    }
    return out;
}

// 01.11.2026 (STUDIO_REVIEW_1101 4.2.10): the view's triangles ready for a ray - corner and edges in mm, the picture, whose:
// the room mesh's first (src: the entry of all that put it - a piece, an item's model; -1 the room as it is), then the item
// boxes (one box per item that has it, in the items' order), then the enemies
void App::pick_fill(Loaded& L, const std::vector<MTri>& tris, const std::vector<int>& src, size_t n_room, size_t n_box, const json& all,
                    const std::vector<View3D::TriFx>* fx, const std::vector<int>* enemy_of) {
    pick_tris_.clear();
    pick_tris_.reserve(tris.size());
    pick_f_ = L.c.file;
    pick_gen_++;   // 02.11.2026 (4.2 rest, F11): the pieces' outlines are made again from these
    pick_mesh_ = -1;
    for (size_t i = 0; i < L.c.meshes.size() && pick_mesh_ < 0; i++)   // the room mesh (pieces.cpp room_part)
        if (L.c.meshes[i].kind == "room" && L.c.meshes[i].block >= 0) pick_mesh_ = (int)i;
    if (pick_mesh_ < 0 && !L.c.meshes.empty()) pick_mesh_ = 0;
    const int np = (int)L.ed.pieces.size();
    std::vector<int> boxes;
    for (size_t k = (size_t)np; k < all.size(); k++)
        if (all[k].value("core_box", false)) boxes.push_back(all[k].value("index", -1));
    const size_t per_box = boxes.empty() ? 0 : (n_box - n_room) / boxes.size();
    // 20.12.2026 (S174, the player, ST100 and ST201: "the studio shows several versions of the same things at once ... the wrecked
    // table is baked and the whole one too; I walk in, the table is still whole, and I see the shadows of the wrecked one ... these
    // are dynamic polygons: either you do not bake them, or you bake only their first version"): with every state of the room in
    // the view at once (All states), a piece the room's first state (room_states.h: the room as first met) does not show is a later
    // version - what pieces_view_off hides with that state picked. The light's bake keeps it out (lights_game). The same piece at
    // the same place put by several commands (pieces.cpp "lead": the view draws that place once, room_tris_placed) is of the first
    // state if any one of those commands is
    std::vector<uint8_t> late_of((size_t)np, 0);
    if (states_fresh(L) > 1 && !L.ed.shown_now()) {
        const std::set<int64_t>& first = L.ed.states.list[0].shown;
        std::vector<uint8_t> lead_first((size_t)np, 0);
        for (int s = 0; s < np; s++) {
            const json& p = L.ed.pieces[(size_t)s];
            const int ld = p.value("lead", s);
            if (ld >= 0 && ld < np && first.count(p.value("at", (int64_t)-1))) lead_first[(size_t)ld] = 1;
        }
        for (int s = 0; s < np; s++) {
            const json& p = L.ed.pieces[(size_t)s];
            const int ld = p.value("lead", s);
            if (!p.value("item", false) && !(ld >= 0 && ld < np && lead_first[(size_t)ld])) late_of[(size_t)s] = 1;
        }
    }
    // 21.12.2026 (S181): the room's body (its groups a piece puts at the room's origin: room_tris_placed draws them as the room
    // itself, src -1) that no command of the first state creates - a later version too (late_body_groups); its triangles of the room
    // as it is (kind 0) are kept out of the bake as the later pieces' are
    const std::map<int, uint32_t> late_body = L.ed.shown_now() ? std::map<int, uint32_t>() : late_body_groups(L);
    // 21.12.2026 (S176): a piece of this room whose group moves in a room the game draws with this room's map
    // (shared_map_moving_sigs) - a piece of the room's own groups (not a copy, not another room's) whose geometry, as the disc has
    // it (this room's display bake's "groups") or as the studio has the block now (bake_groups), is one of the moving ones there.
    // The light's bake keeps it out as it keeps the later versions (lights_game)
    std::vector<uint8_t> shmv_of((size_t)np, 0);
    pick_shmv_.clear();
    if (L.c.file && np > 0) {
        const fs::path bd = bake_dir();
        const std::string st = room_st(L.c.file->stem);
        std::string rooms;
        const std::set<uint32_t> mv = shared_map_moving_sigs(bd, st, rooms);
        if (!mv.empty()) {
            std::map<uint32_t, std::set<uint32_t>> sig_of;   // a group -> its geometry
            std::set<uint32_t> copies;                       // the groups the build put the piece copies into (roombake.h)
            json dj;
            if (read_json_file(bd / "display" / u8path("ST" + st + ".json"), dj) && dj.is_object()) {
                if (dj.contains("piece_copies") && dj["piece_copies"].is_object())
                    for (auto it = dj["piece_copies"].begin(); it != dj["piece_copies"].end(); ++it) {
                        uint32_t gp = 0;
                        if (hex_parse(it.key(), gp)) copies.insert(gp & 0x1FFFFFu);
                    }
                if (dj.contains("groups") && dj["groups"].is_object())
                    for (auto it = dj["groups"].begin(); it != dj["groups"].end(); ++it) {
                        uint32_t gp = 0, sig = 0;
                        const json& g = it.value();
                        if (hex_parse(it.key(), gp) && g.is_object() && g.contains("sig") && g["sig"].is_string() &&
                            hex_parse(g["sig"].get<std::string>(), sig))
                            sig_of[gp & 0x1FFFFFu].insert(sig);
                    }
            }
            for (const BakeGroup& g : bake_groups(L.c)) sig_of[g.gp & 0x1FFFFFu].insert(g.sig);
            int nm = 0;
            for (int s = 0; s < np; s++) {
                const json& p = L.ed.pieces[(size_t)s];
                uint32_t gp = 0;
                if (p.value("item", false) || p.contains("from") || !p.contains("group") || !p["group"].is_string() ||
                    !hex_parse(p["group"].get<std::string>(), gp) || copies.count(gp & 0x1FFFFFu))
                    continue;
                const auto it = sig_of.find(gp & 0x1FFFFFu);
                if (it == sig_of.end()) continue;
                for (uint32_t sg : it->second)
                    if (mv.count(sg)) {
                        shmv_of[(size_t)s] = 1;
                        nm++;
                        break;
                    }
            }
            if (nm) pick_shmv_ = rooms;
        }
    }
    // 22.12.2026 (S182, the player of the light maps: "without the dynamic parts, that is how a light map is to be baked: they are
    // dynamic, that is why they come and go"): a piece the game moves, shows or takes away while Regina is in the room - every command
    // that puts it at that place is of such a kind (kind_in_play); a group at the room's origin (the room's body, src -1) - every
    // piece of it there. None of its shadow and bounce on the room in the bake, its own light stays (bake_out_flags)
    std::vector<uint8_t> comes_of((size_t)np, 0);
    std::map<int, bool> comes_body;
    {
        std::vector<int8_t> by_lead((size_t)np, -1);
        for (int s = 0; s < np; s++) {
            const json& p = L.ed.pieces[(size_t)s];
            if (p.value("item", false)) continue;
            const bool d = kind_in_play(piece_kind(L, p));
            const int ld = p.value("lead", s), gi = p.value("gi", -1);
            if (ld >= 0 && ld < np) by_lead[(size_t)ld] = by_lead[(size_t)ld] < 0 ? (d ? 1 : 0) : (by_lead[(size_t)ld] && d) ? 1 : 0;
            if (gi < 0 || p.contains("from") || p.value("placed", false) || p.value("anim", 0) != 0) continue;
            const auto it = comes_body.emplace(gi, d).first;
            it->second = it->second && d;
        }
        for (int s = 0; s < np; s++) {
            const int ld = L.ed.pieces[(size_t)s].value("lead", s);
            comes_of[(size_t)s] = ld >= 0 && ld < np && by_lead[(size_t)ld] == 1;
        }
    }
    for (size_t i = 0; i < tris.size(); i++) {
        const MTri& t = tris[i];
        PickTri q{};
        float v[3][3];
        for (int k = 0; k < 3; k++) {
            v[k][0] = t.v[k].x; v[k][1] = t.v[k].y; v[k][2] = t.v[k].z;
            q.uv[k * 2] = t.v[k].u;
            q.uv[k * 2 + 1] = t.v[k].v;
        }
        for (int k = 0; k < 3; k++) { q.a[k] = v[0][k]; q.e1[k] = v[1][k] - v[0][k]; q.e2[k] = v[2][k] - v[0][k]; }
        q.tpage = t.tpage;
        q.clut = t.clut;
        q.group = t.group;
        q.rec = t.rec;
        q.part = t.part;   // 02.11.2026 (4.2 rest, F12): a quad's other half found by it
        q.semi = (t.code & 2) != 0;
        q.opq = t.opq;   // (S47) Opaque: its 0000 texels black - a click stops on them
        q.owner = -1;
        if (fx && i < fx->size()) q.one = (*fx)[i].one ? 1 : 0;   // 20.11.2026 (S77): One-sided - no back at all
        if (fx && i < fx->size()) q.two = q.one ? 0 : (*fx)[i].two_sided ? 1 : (*fx)[i].tex_two ? 2 : 0;   // 06.11.2026: its back drawn, as the view draws it
        if (fx && i < fx->size()) q.zb = (*fx)[i].zback ? 1 : 0;   // 12.11.2026 (S45): behind by depth
        if (fx && i < fx->size()) memcpy(q.mv, (*fx)[i].mv, sizeof q.mv);   // 13.11.2026 (S52): the game's depth step of its move
        if (i < n_room) {
            const int s = i < src.size() ? src[i] : -1;
            if (s >= 0 && s < np) { q.kind = 1; q.owner = L.ed.pieces[s].value("lead", s); q.late = late_of[(size_t)s]; q.shmv = shmv_of[(size_t)s]; q.comes = comes_of[(size_t)s]; }
            else if (s >= np && s < (int)all.size()) { q.kind = 2; q.owner = all[s].value("index", -1); }
            else if (s < 0) {
                if (!late_body.empty() && late_body.count((int)t.group)) q.late = 1;   // (S181) a later version of the body
                const auto cb = comes_body.find((int)t.group);
                q.comes = cb != comes_body.end() && cb->second;
            }
        } else if (i < n_box) {
            q.kind = 3;
            if (per_box) q.owner = boxes[std::min((i - n_room) / per_box, boxes.size() - 1)];
        } else {
            q.kind = 4;
            if (enemy_of && i - n_box < enemy_of->size()) q.owner = (*enemy_of)[i - n_box];
        }
        pick_tris_.push_back(q);
    }
}

// 21.12.2026 (S181): --late-body-list <dir> (checks): every room of the RoomBake's display - its states and the groups of its body
// no command of its first state creates (late_body_groups: out of the light's bake now), each with its triangles and the commands
// that put it up; into <dir>\late_body.txt. Nothing is written anywhere else
void App::late_body_list_all(Loaded& L) {
    const fs::path dir = u8path(lbody_list_);
    static double t0 = 0;
    const double now = ImGui::GetTime();
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (t0 == 0) t0 = now;
    if (!(disp_.f == L.c.file && L.ed.disp_on && !job_ && now - t0 > 2.0)) {
        if (now - t0 > 120) {
            write_text(dir / "late_body.txt", "FAIL no Edit Mesh within 120 s\n");
            lbody_n_ = -1000;
        }
        return;
    }
    std::string log = "late body (S181): RoomBake " + path_u8(bake_dir()) + "; mods " + path_u8(mods_root()) + "\n";
    std::vector<std::string> rooms;
    const fs::path bd = bake_dir() / "display";
    for (fs::directory_iterator it(bd, ec), e; !ec && it != e; it.increment(ec)) {
        const std::string nm = path_u8(it->path().filename());
        if (nm.size() == 10 && nm.compare(0, 2, "ST") == 0 && nm.compare(5, 5, ".json") == 0) rooms.push_back(nm.substr(2, 3));
    }
    std::sort(rooms.begin(), rooms.end());
    int nr = 0, with = 0, ngr = 0, ntri = 0;
    for (const std::string& st : rooms) {
        const DiscFile* df = disc_.find("ST" + st + ".DAT");
        Loaded* R = df ? load(df) : nullptr;
        if (!R || !R->c.is_room) {
            log += "ST" + st + ": no such room on the disc\n";
            continue;
        }
        ensure_edit(*R);
        pieces_fresh(*R);
        nr++;
        const int ns = states_fresh(*R);
        const std::map<int, uint32_t> lb = late_body_groups(*R);
        std::string s = strfmt("ST%s: %d states", st.c_str(), ns);
        if (!lb.empty()) {   // the states: phase, flags, and which of these groups each creates
            for (size_t k = 0; k < R->ed.states.list.size(); k++) {
                const RoomState& rs = R->ed.states.list[k];
                std::string gs;
                for (const RoomPiece& rp : rs.pieces)
                    for (const auto& [gi, gp] : lb)
                        if (rp.gp == gp) gs += strfmt(" %06X%s", gp, rp.vis ? "" : "(hidden)");
                s += strfmt("\n    state %d: phase %d, flags [%s], %d shown, shots %d;%s", (int)k, rs.phase, room_state_flags(rs).c_str(),
                            (int)rs.shown.size(), (int)rs.shots.size(), gs.c_str());
            }
            s += "\n   ";
            with++;
            const MeshPart* mp = nullptr;   // the room mesh (as pick_fill finds it)
            for (const MeshPart& m : R->c.meshes)
                if (!mp && m.kind == "room" && m.block >= 0) mp = &m;
            for (const auto& [gi, gp] : lb) {
                int nt = 0;
                if (mp)
                    for (const MTri& t : mp->tris) nt += t.group == (uint16_t)gi ? 1 : 0;
                std::string by;
                for (const json& p : R->ed.pieces)
                    if (p.value("gi", -1) == gi) by += strfmt("%s%d:%d", by.empty() ? "" : ",", p.value("sub", -1), p.value("slot", -1));
                s += strfmt("; %06X %d tris (sub:slot %s)", gp, nt, by.c_str());
                ngr++;
                ntri += nt;
            }
        }
        // 22.12.2026 (S182, the player: "without the dynamic parts, that is how the light map is to be baked: they are dynamic, they
        // come and go"): what the map's bake has of the pieces the game changes (piece_kind), as the view of every state gives it -
        // triangles and square metres by kind, those kept out already (bake_out_flags) apart
        if (std::getenv("DCME_DYN_LIST")) {
            const std::vector<MTri> VT = room_view_tris(*R);
            std::vector<uint8_t> why;
            bake_out_flags(*R, VT, why);
            std::map<int, std::string> body;   // a group at the room's origin: static when any piece of it there is, else its kind
            for (const json& p : R->ed.pieces) {
                const int gi = p.value("gi", -1);
                if (gi < 0 || p.value("item", false) || p.contains("from") || p.value("placed", false) || p.value("anim", 0) != 0) continue;
                const std::string k = piece_kind(*R, p);
                auto it = body.find(gi);
                if (it == body.end()) body[gi] = kind_dynamic(k) ? k : std::string();
                else if (!kind_dynamic(k)) it->second.clear();
            }
            struct Sum { int t = 0; double a = 0; std::set<int> g; };
            std::map<std::string, Sum> in, out;
            Sum all, st_;
            for (size_t i = 0; i < VT.size() && i < pick_tris_.size(); i++) {
                const PickTri& q = pick_tris_[i];
                if (q.kind > 1) continue;
                const double c0 = (double)q.e1[1] * q.e2[2] - (double)q.e1[2] * q.e2[1], c1 = (double)q.e1[2] * q.e2[0] - (double)q.e1[0] * q.e2[2],
                             c2 = (double)q.e1[0] * q.e2[1] - (double)q.e1[1] * q.e2[0];
                const double a = 0.5 * std::sqrt(c0 * c0 + c1 * c1 + c2 * c2) / 1e6;
                std::string k;
                if (q.kind == 0) {
                    auto it = body.find((int)VT[i].group);
                    if (it != body.end()) k = it->second;
                } else if (q.owner >= 0 && q.owner < (int)R->ed.pieces.size()) {
                    k = piece_kind(*R, R->ed.pieces[(size_t)q.owner]);
                    if (!kind_dynamic(k)) k.clear();
                }
                all.t++;
                all.a += a;
                Sum& z = k.empty() ? (why[i] ? out["static"] : st_) : why[i] ? out[k] : in[k];
                z.t++;
                z.a += a;
                z.g.insert((int)VT[i].group);
            }
            s += strfmt("\n  DYN ST%s all %d t %.1f m2; static baked %d t %.1f m2", st.c_str(), all.t, all.a, st_.t, st_.a);
            for (int o = 0; o < 2; o++)
                for (const auto& [k, z] : o ? out : in) {
                    s += strfmt("; %s %s %d t %.1f m2 (%d groups)", o ? "OUT" : "BAKED", k.c_str(), z.t, z.a, (int)z.g.size());
                }
            // 26.12.2026 (S200): =2 - each piece and each group of the room's body besides: slot, group, the kind the story file tells and
            // the kind it has, why its triangles are out of the bake (bake_out_flags), how many
            if (std::string(std::getenv("DCME_DYN_LIST")) == "2") {
                std::map<std::pair<int, int>, std::map<int, int>> by;   // (0 body: gi, 1 piece: its index) -> why -> triangles
                for (size_t i = 0; i < VT.size() && i < pick_tris_.size(); i++) {
                    const PickTri& q = pick_tris_[i];
                    if (q.kind == 0) by[{0, (int)VT[i].group}][why[i]]++;
                    else if (q.kind == 1) by[{1, q.owner}][why[i]]++;
                }
                const std::vector<BakeGroup> bg = bake_groups(R->c);
                for (const auto& [key, w] : by) {
                    std::string t;
                    for (const auto& [x, n] : w) t += strfmt(" %d:%d", x, n);
                    if (key.first == 0) {
                        std::string of;
                        for (const json& p : R->ed.pieces)
                            if (p.value("gi", -1) == key.second && !p.value("placed", false) && p.value("anim", 0) == 0 && !p.contains("from"))
                                of += strfmt(" k%d/%s/%s", p.value("slot", -1), piece_told(*R, p).c_str(), piece_kind(*R, p).c_str());
                        s += strfmt("\n  G %06X%s |%s", key.second < (int)bg.size() ? bg[(size_t)key.second].gp : 0, of.c_str(), t.c_str());
                    } else if (key.second >= 0 && key.second < (int)R->ed.pieces.size()) {
                        const json& p = R->ed.pieces[(size_t)key.second];
                        const int64_t at = p.value("at", (int64_t)-1);
                        const RoomStates& rs = R->ed.states;
                        s += strfmt("\n  P k%d %s @%lld%s sub %d %s/%s |%s%s", p.value("slot", -1), p.value("group", std::string()).c_str(), (long long)at,
                                    p.contains("from") ? " his" : "", p.value("sub", -1), piece_told(*R, p).c_str(), piece_kind(*R, p).c_str(), t.c_str(),
                                    rs.any.count(at) ? "" : " (no state shows it)");
                    }
                }
            }
        }
        log += s + "\n";
        write_text(dir / "late_body.txt", log);
    }
    log += strfmt("\n%d rooms read: %d with a body of a later state (%d groups, %d triangles)\n", nr, with, ngr, ntri);
    write_text(dir / "late_body.txt", log);
    lbody_n_ = -1000;
}

// what the view shows under a pixel of it (view px): the triangles the ray from the eye meets, nearest first - a face the
// view culls (its back, culling on) and a transparent texel (the shader's alpha test) let it through; a see-through one
// (semi) is taken only when nothing solid is on the ray. tex - the texture of the room mesh there (h.crop)
bool App::mesh_pick(Loaded& L, float sx, float sy, MeshHit& h, bool tex, const View3D* view) {
    h = MeshHit();
    const uint64_t t0 = SDL_GetPerformanceCounter();
    const View3D& V = view ? *view : v3d_;   // 06.11.2026 (R6): the scene camera's view picks the same triangles
    float o[3], d[3];
    if (pick_f_ != L.c.file || pick_tris_.empty() || !V.ray(sx, sy, o, d)) return false;
    struct Cand { float t, b1, b2; int i; float at; };   // at (S45): t, kZBack times farther for one behind by depth
    std::vector<Cand> hits;
    for (size_t i = 0; i < pick_tris_.size(); i++) {   // Moller-Trumbore
        const PickTri& q = pick_tris_[i];
        const float p0 = d[1] * q.e2[2] - d[2] * q.e2[1], p1 = d[2] * q.e2[0] - d[0] * q.e2[2], p2 = d[0] * q.e2[1] - d[1] * q.e2[0];
        const float det = q.e1[0] * p0 + q.e1[1] * p1 + q.e1[2] * p2;
        if (det == 0.0f) continue;
        const float inv = 1.0f / det, s0 = o[0] - q.a[0], s1 = o[1] - q.a[1], s2 = o[2] - q.a[2];
        const float b1 = (s0 * p0 + s1 * p1 + s2 * p2) * inv;
        if (b1 < 0.0f || b1 > 1.0f) continue;
        const float c0 = s1 * q.e1[2] - s2 * q.e1[1], c1 = s2 * q.e1[0] - s0 * q.e1[2], c2 = s0 * q.e1[1] - s1 * q.e1[0];
        const float b2 = (d[0] * c0 + d[1] * c1 + d[2] * c2) * inv;
        if (b2 < 0.0f || b1 + b2 > 1.0f) continue;
        const float t = (q.e2[0] * c0 + q.e2[1] * c1 + q.e2[2] * c2) * inv;
        if (t <= 0.0f) continue;
        // det = -d.(e1 x e2): the view (front_cw) draws a face whose e1 x e2 looks along the ray, the back it culls
        if (V.culls() && det > 0.0f && !(V.backs_on() && (q.two == 1 || (q.two == 2 && !V.gamecam_cull)))) { h.back++; continue; }   // (06.11.2026: a two-sided one's back is drawn)
        h.front++;
        hits.push_back({t, b1, b2, (int)i, q.zb ? t * View3D::kZBack : t});
    }
    std::sort(hits.begin(), hits.end(), [](const Cand& a, const Cand& b) { return a.at < b.at; });   // (S45) as the view's depth
    const Vram& vr = room_vram(L);
    std::vector<uint32_t> px;
    int got = -1, see = -1, gu = 0, gv = 0, su = 0, sv = 0;
    for (size_t n = 0; n < hits.size() && got < 0; n++) {
        const Cand& c = hits[n];
        const PickTri& q = pick_tris_[c.i];
        const float b0 = 1.0f - c.b1 - c.b2;   // the texel as the view samples it (nearest, texel centres at the corners)
        const int u = std::clamp((int)floorf(b0 * q.uv[0] + c.b1 * q.uv[2] + c.b2 * q.uv[4] + 0.5f), 0, 255);
        const int v = std::clamp((int)floorf(b0 * q.uv[1] + c.b1 * q.uv[3] + c.b2 * q.uv[5] + 0.5f), 0, 255);
        if (q.tpage != 0xFFFF) {   // 0xFFFF - no picture, the shape's colour (solid)
            vr.decode_rect(q.tpage, clut_x(q.clut), clut_y(q.clut), u, v, 1, 1, px);
            if (!q.opq && (px.empty() || (px[0] >> 24) < 128)) { h.clear++; continue; }   // (S47) an Opaque one's 0000: black
        }
        if (q.semi) {
            if (see < 0) { see = (int)n; su = u; sv = v; }
            h.semi_before++;
            continue;
        }
        got = (int)n; gu = u; gv = v;
    }
    if (got < 0 && see >= 0) { got = see; gu = su; gv = sv; h.semi_before = 0; }
    h.ms = (float)((double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency());
    if (got < 0) return false;
    const Cand& c = hits[got];
    const PickTri& q = pick_tris_[c.i];
    h.ok = true;
    h.f = L.c.file;
    h.tri = c.i;
    h.kind = q.kind;
    h.owner = q.owner;
    h.tpage = q.tpage;
    h.clut = q.clut;
    h.group = q.group;
    h.rec = q.rec;
    h.u = gu;
    h.v = gv;
    h.dist = c.t;
    for (int k = 0; k < 3; k++) h.p[k] = o[k] + d[k] * c.t;
    // 02.11.2026 (4.2 rest, F12): the face on its page - a triangle's 3 corners; a quad's 4 around (0 1 3 2), its other half
    // found near (the same record and picture, its two shared corners in place; the places of copies interleave them)
    h.fn = 3;
    memcpy(h.fuv, q.uv, 6);
    auto at = [](const PickTri& t, int k, float p[3]) {
        for (int r = 0; r < 3; r++) p[r] = t.a[r] + (k == 1 ? t.e1[r] : k == 2 ? t.e2[r] : 0.0f);
    };
    // 02.11.2026 (4.2 rest, b2b fixes): the face's triangles in the view too (Texture here outlines them there as on its page)
    h.fntri = 1;
    for (int k = 0; k < 3; k++) at(q, k, h.ftri + k * 3);
    if (q.part == 1 || q.part == 2) {
        auto near3 = [](const float a[3], const float b[3]) { return fabsf(a[0] - b[0]) < 0.5f && fabsf(a[1] - b[1]) < 0.5f && fabsf(a[2] - b[2]) < 0.5f; };
        const int lo = std::max(0, c.i - 64), hi = std::min((int)pick_tris_.size() - 1, c.i + 64);
        for (int j = lo; j <= hi; j++) {
            const PickTri& s = pick_tris_[j];
            if (j == c.i || s.rec != q.rec || s.part != 3 - q.part || s.tpage != q.tpage || s.clut != q.clut || s.kind != q.kind) continue;
            // part 1 = corners 0 1 2, part 2 = corners 1 3 2: the shared ones are 1 and 2
            float a1[3], a2[3], b1[3], b2[3];
            const PickTri& t1 = q.part == 1 ? q : s;
            const PickTri& t2 = q.part == 1 ? s : q;
            at(t1, 1, a1); at(t1, 2, a2); at(t2, 0, b1); at(t2, 2, b2);
            if (!near3(a1, b1) || !near3(a2, b2)) continue;
            const uint8_t quv[8] = {t1.uv[0], t1.uv[1], t1.uv[2], t1.uv[3], t2.uv[2], t2.uv[3], t1.uv[4], t1.uv[5]};   // 0 1 3 2
            h.fn = 4;
            memcpy(h.fuv, quv, 8);
            h.fntri = 2;
            for (int k = 0; k < 3; k++) at(s, k, h.ftri + 9 + k * 3);
            break;
        }
    }
    if (q.kind <= 2 && pick_mesh_ >= 0 && pick_mesh_ < (int)L.c.meshes.size()) {   // the room mesh's: its texture there
        h.mesh = pick_mesh_;
        if (tex) {
            const auto& cr = part_crops(L, 10000 + pick_mesh_);
            for (size_t k = 0; k < cr.size() && h.crop < 0; k++)
                if (cr[k].tpage == q.tpage && cr[k].clut == q.clut) h.crop = (int)k;
        }
    }
    return true;
}

int App::geo_piece(Loaded& L, float sx, float sy) {
    MeshHit h;
    if (!mesh_pick(L, sx, sy, h, false) || h.kind != 1) return -1;
    const int i = h.owner;
    if (i < 0 || i >= (int)L.ed.pieces.size()) return -1;
    const json& e = L.ed.pieces[i];
    return e.value("placed", false) && e.value("lead", i) == i && piece_in_state(L.ed, i) ? i : -1;
}

// 02.11.2026 (4.2 rest, F11): the piece under the mouse (the names' yellow, fainter) and the picked ones (white, the active one
// widest) outlined in the 3D view - their triangles of pick_tris_, given to the view only when what decides them changes
void App::piece_outlines(Loaded& L, int hov) {
    outline_seen_ = true;
    const bool mine = pick_f_ == L.c.file;
    std::vector<int> key = {mine ? hov : -1, edit_sel_, (int)pick_gen_, (int)v3d_.gen(), mine ? 1 : 0};
    key.insert(key.end(), edit_group_.begin(), edit_group_.end());
    if (key == outline_key_) return;
    outline_key_ = key;
    std::vector<View3D::Outline> o;
    auto add = [&](int i, float r, float g, float b, float a, int px) {
        if (!mine || i < 0) return;
        View3D::Outline s;
        for (const PickTri& q : pick_tris_) {
            if (q.kind != 1 || q.owner != i) continue;
            s.tris.insert(s.tris.end(), {q.a[0], q.a[1], q.a[2], q.a[0] + q.e1[0], q.a[1] + q.e1[1], q.a[2] + q.e1[2],
                                         q.a[0] + q.e2[0], q.a[1] + q.e2[1], q.a[2] + q.e2[2]});
        }
        if (s.tris.empty()) return;
        s.col[0] = r; s.col[1] = g; s.col[2] = b; s.col[3] = a;
        s.px = px;
        o.push_back(std::move(s));
    };
    if (hov >= 0 && !picked(hov)) add(hov, 1.0f, 0.86f, 0.27f, 0.8f, 2);
    // 02.11.2026 (4.2 rest, b2b fixes): the other picks light orange, the active one white and wider (as Blender, Unity)
    for (int i : edit_group_) if (i != edit_sel_) add(i, 1.0f, 0.68f, 0.38f, 0.95f, 2);
    add(edit_sel_, 1, 1, 1, 1, 3);
    if (!o.empty() || v3d_.outlines()) v3d_.set_outlines(o);
}

// 02.11.2026 (4.2 rest, b2b fixes): the face Texture here was asked on, outlined in the view beside its page (the triangles of
// pick_tris_ it was picked on: the same place); given to the view only when it changes
void App::tex_face_outline() {
    outline_seen_ = true;
    std::vector<int> key = {-2, (int)v3d_.gen(), tex_face_.ntri};
    for (int k = 0; k < tex_face_.ntri * 9; k++) key.push_back((int)tex_face_.tri[k]);
    if (key == outline_key_) return;
    outline_key_ = key;
    View3D::Outline s;
    s.tris.assign(tex_face_.tri, tex_face_.tri + tex_face_.ntri * 9);
    s.col[0] = 1.0f; s.col[1] = 0.86f; s.col[2] = 0.27f; s.col[3] = 1.0f;
    s.px = 2;
    v3d_.set_outlines({s});
}

// --outline-probe N (checks): once the view is ready, N pieces it shows picked (2 and more - a group), the mouse put over the
// largest face of another one (no mark near it); 30 frames later the outlines and the name at the mouse into <shot>.outline.txt.
// The mouse stays there for the shot
void App::outline_probe_view(Loaded& L, float img_x, float img_y, float w, float h) {
    if (outline_probe_ < 0 || outline_probe_step_ >= 100) return;
    if (outline_probe_step_ == 0) {
        if (frame_no < 60 || pick_f_ != L.c.file || pick_tris_.empty() || (!lib_.ready.load() && frame_no < shot_after - 300)) return;
        const json& arr = L.ed.pieces;
        auto shown = [&](int i) {
            const json& e = arr[i];
            return !e.value("removed", false) && e.value("placed", false) && e.value("lead", i) == i && piece_in_state(L.ed, i);
        };
        float eye[3];
        v3d_.eye_mm(eye);
        std::map<int, std::pair<float, int>> big;   // lead -> its largest face the view draws (area, triangle)
        for (size_t i = 0; i < pick_tris_.size(); i++) {
            const PickTri& q = pick_tris_[i];
            if (q.kind != 1 || q.owner < 0 || q.owner >= (int)arr.size() || !shown(q.owner)) continue;
            const float n[3] = {q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0]};
            const float c[3] = {q.a[0] + (q.e1[0] + q.e2[0]) / 3, q.a[1] + (q.e1[1] + q.e2[1]) / 3, q.a[2] + (q.e1[2] + q.e2[2]) / 3};
            if (v3d_.cull && n[0] * (c[0] - eye[0]) + n[1] * (c[1] - eye[1]) + n[2] * (c[2] - eye[2]) <= 0) continue;
            const float area = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            auto it = big.find(q.owner);
            if (it == big.end() || area > it->second.first) big[q.owner] = {area, (int)i};
        }
        struct Cand { float area, sx, sy; int i; bool free; };   // area: of its box on the screen (the largest one hovered)
        std::map<int, std::array<float, 4>> sbox;                 // lead -> its triangles' box on the screen
        for (const PickTri& q : pick_tris_) {
            if (q.kind != 1 || !big.count(q.owner)) continue;
            auto it = sbox.emplace(q.owner, std::array<float, 4>{1e9f, 1e9f, -1e9f, -1e9f}).first;
            for (int k = 0; k < 3; k++) {
                float sx, sy;
                if (!v3d_.project(q.a[0] + (k == 1 ? q.e1[0] : k == 2 ? q.e2[0] : 0), q.a[1] + (k == 1 ? q.e1[1] : k == 2 ? q.e2[1] : 0),
                                  q.a[2] + (k == 1 ? q.e1[2] : k == 2 ? q.e2[2] : 0), sx, sy)) continue;
                auto& b = it->second;
                b[0] = std::min(b[0], std::clamp(sx, 0.0f, w)); b[1] = std::min(b[1], std::clamp(sy, 0.0f, h));
                b[2] = std::max(b[2], std::clamp(sx, 0.0f, w)); b[3] = std::max(b[3], std::clamp(sy, 0.0f, h));
            }
        }
        std::vector<Cand> cands;
        for (auto& kv : big) {
            // a whole pixel of its faces (ImGui floors the mouse) the piece holds with the pixels 2 px around it, its largest faces first
            std::vector<std::pair<float, int>> faces;
            for (size_t i = 0; i < pick_tris_.size(); i++) {
                const PickTri& q = pick_tris_[i];
                if (q.kind != 1 || q.owner != kv.first) continue;
                const float n[3] = {q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0]};
                faces.push_back({-sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), (int)i});
            }
            std::sort(faces.begin(), faces.end());
            float sx = -1, sy = -1;
            static const float kBary[4][2] = {{1 / 3.0f, 1 / 3.0f}, {0.2f, 0.2f}, {0.6f, 0.2f}, {0.2f, 0.6f}};
            for (size_t f = 0; f < faces.size() && f < 12 && sx < 0; f++)
                for (int k = 0; k < 4 && sx < 0; k++) {
                    const PickTri& q = pick_tris_[faces[f].second];
                    float px, py;
                    const float u = kBary[k][0], v = kBary[k][1];
                    if (!v3d_.project(q.a[0] + q.e1[0] * u + q.e2[0] * v, q.a[1] + q.e1[1] * u + q.e2[1] * v, q.a[2] + q.e1[2] * u + q.e2[2] * v, px, py))
                        continue;
                    px = floorf(px); py = floorf(py);
                    if (px < 8 || py < 8 || px >= w - 8 || py >= h - 8) continue;
                    bool hold = true;
                    for (int d = 0; d < 5 && hold; d++)
                        hold = geo_piece(L, px + (d == 1 ? 2 : d == 2 ? -2 : 0), py + (d == 3 ? 2 : d == 4 ? -2 : 0)) == kv.first;
                    if (hold) { sx = px; sy = py; }
                }
            if (sx < 0) continue;
            bool free = true;   // no mark within 24 px (a mark there is hovered before the geometry)
            for (int i = 0; i < (int)arr.size() && free; i++) {
                float x, y, z;
                if (!shown(i) || !placement_point(arr[i], false, x, y, z)) continue;
                for (float up : {0.0f, 900.0f}) {
                    float px, py;
                    if (v3d_.project(x, y - up, z, px, py) && (px - sx) * (px - sx) + (py - sy) * (py - sy) < 24.0f * 24.0f) free = false;
                }
            }
            const auto& b = sbox[kv.first];
            cands.push_back({std::max(0.0f, b[2] - b[0]) * std::max(0.0f, b[3] - b[1]), sx, sy, kv.first, free});
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.free != b.free ? a.free : a.area > b.area; });
        const std::vector<std::string> titles = entry_titles(L, arr, 2);
        std::string rep = strfmt("room %s, pieces a click picks on their face %d\n", L.c.file->stem.c_str(), (int)cands.size());
        if (cands.empty()) {
            rep += "nothing to hover\n";
            write_text(u8path(shot_path + ".outline.txt"), rep);
            outline_probe_step_ = 100;
            return;
        }
        std::vector<int> g;
        for (size_t k = 1; k < cands.size() && (int)g.size() < outline_probe_; k++) g.push_back(cands[k].i);
        pick_set(g, g.empty() ? -1 : g[0]);
        placement_refresh(L, 2);
        outline_probe_xy_[0] = img_x + cands[0].sx;
        outline_probe_xy_[1] = img_y + cands[0].sy;
        float hx = 0, hy = 0, hz = 0;
        placement_point(arr[cands[0].i], false, hx, hy, hz);
        rep += strfmt("hover: piece %d %s at view px %.0f %.0f (its box on the screen %.0f px2, its mark at %.0f %.0f %.0f mm)%s\n", cands[0].i,
                      titles[cands[0].i].c_str(), cands[0].sx, cands[0].sy, cands[0].area, hx, hy, hz, cands[0].free ? "" : " (a mark near it)");
        rep += "picked:";
        for (int i : g) rep += strfmt(" %d %s%s", i, titles[i].c_str(), i == edit_sel_ ? " (active)" : "");
        rep += g.empty() ? " none\n" : "\n";
        write_text(u8path(shot_path + ".outline.txt"), rep);
        outline_probe_log_ = rep;
        outline_probe_step_ = 1;
        outline_probe_at_ = frame_no;
        return;
    }
    if (frame_no - outline_probe_at_ < 30) return;
    std::string rep = outline_probe_log_;
    const float mx = ImGui::GetIO().MousePos.x - img_x, my = ImGui::GetIO().MousePos.y - img_y;
    const int gp = geo_piece(L, mx, my);
    rep += strfmt("after 30 frames: mouse at view px %.0f %.0f, the piece there %d, hovered %d, picked %d, group %d\n", mx, my, gp, edit_hov_,
                  edit_sel_, (int)edit_group_.size());
    rep += v3d_.outline_info();
    write_text(u8path(shot_path + ".outline.txt"), rep);
    outline_probe_step_ = 100;
}

void App::outline_probe_feed() {
    if (outline_probe_ >= 0 && outline_probe_step_ >= 1 && outline_probe_xy_[0] >= 0)
        ImGui::GetIO().AddMousePosEvent(outline_probe_xy_[0], outline_probe_xy_[1]);
}

// Texture here: the room mesh's textures (the grid, as the tree's Textures of the room), the one under the click marked and
// scrolled to; one the grid shows under an earlier owner of the tree - alone. The view keeps its camera
void App::tex_here_open() {
    const MeshHit h = tex_hit_;
    Loaded* L = h.ok ? load(h.f) : nullptr;
    if (!L || h.mesh < 0 || h.crop < 0) return;
    const int part = 10000 + h.mesh;
    const auto& cr = part_crops(*L, part);
    if (h.crop >= (int)cr.size()) return;
    const std::vector<int> own = owned_crops(*L, h.f, part);
    const std::string dir = tex_dir(h.f, part);
    const bool in_grid = std::find(own.begin(), own.end(), h.crop) != own.end();
    const Sel s{h.f, K_PTEX, part, in_grid ? -1 : h.crop};
    if (s != sel_) keep_view_next_ = sel_.f == h.f;
    // 01.11.2026 (batch1, review: a one-way jump): the editor of this room it came from, for Back on the texture page
    if (s != sel_ && sel_.f == h.f && sel_.k != K_PTEX) tex_back_ = TexBack{sel_, part, script_sel_};
    tex_mark_f_ = h.f;
    tex_mark_part_ = part;
    tex_mark_ = h.crop;
    tex_mark_scroll_ = in_grid;
    tex_face_ = TexFace{h.f, part, h.crop, h.fn, {}};   // 02.11.2026 (4.2 rest, F12): the clicked face outlined on the page
    memcpy(tex_face_.uv, h.fuv, sizeof tex_face_.uv);
    tex_face_.ntri = h.fntri;   // 02.11.2026 (b2b fixes): and in the view
    memcpy(tex_face_.tri, h.ftri, sizeof tex_face_.tri);
    outline_key_.clear();
    select(s);
    ExportReq r;
    if (in_grid) {
        r.label = T("Textures", "Текстуры");
        for (int k : own) r.textures.push_back({dir, cr[k]});
    } else {
        r.label = cr[h.crop].file_name();
        r.textures.push_back({dir, cr[h.crop]});
    }
    pick_req_ = r;
}

// --pick-at x,y / --pick-menu x,y (checks, --shot): the pick at that pixel of the view into <shot>.pick.txt, then what the
// mouse does there - in Pieces a click (the piece picked, or none), in the other room views the right button's Texture here;
// --pick-menu: the right button's menu open there (true - view_3d opens it), nothing chosen. In Pieces also every piece shown:
// a click at the middle of its largest face the view draws (w, h - the view's size)
bool App::pick_probe_run(Loaded& L, float w, float h_px) {
    const float x = pick_probe_xy_[0], y = pick_probe_xy_[1];
    MeshHit h;
    const bool ok = mesh_pick(L, x, y, h);
    static const char* kinds[] = {"room", "piece", "item model", "item box", "enemy"};
    const char* view = sel_.k == K_PIECES ? "pieces" : sel_.k == K_ENEMIES ? "enemies" : sel_.k == K_ITEMS ? "items" : sel_.k == K_SCRIPT ? "script"
                     : sel_.k == K_PTEX ? "textures" : sel_.k == K_MESH ? "mesh" : "other";
    std::string rep = strfmt("room %s, view %s, triangles ready %d (view %d), culling %s, catalog %s, state %d\n", L.c.file->stem.c_str(),
                             view, (int)pick_tris_.size(), v3d_.tris(), v3d_.cull ? "on" : "off", lib_.ready.load() ? "ready" : "not ready",
                             L.ed.state_view);
    rep += strfmt("pixel %.0f %.0f: hits drawn %d, culled %d, transparent texel nearer %d, see-through nearer %d, %.3f ms\n", x, y, h.front,
                  h.back, h.clear, h.semi_before, h.ms);
    if (!ok) rep += "hit: none\n";
    else {
        std::string who;
        if (h.kind == 1 && h.owner >= 0 && h.owner < (int)L.ed.pieces.size()) who = " " + entry_titles(L, L.ed.pieces, 2)[h.owner];
        if ((h.kind == 2 || h.kind == 3) && h.owner >= 0 && h.owner < (int)L.ed.items.size()) who = " " + entry_titles(L, L.ed.items, 1)[h.owner];
        float rx = 0, ry = 0;
        const bool back = v3d_.project(h.p[0], h.p[1], h.p[2], rx, ry);
        rep += strfmt("hit: triangle %d (record +%X, group %d) of %s %d%s\n", h.tri, h.rec, (int)h.group, kinds[h.kind], h.owner, who.c_str());
        rep += strfmt("at %.0f %.0f %.0f mm, distance %.0f mm, back on screen %s %.1f %.1f\n", h.p[0], h.p[1], h.p[2], h.dist,
                      back ? "yes" : "no", rx, ry);
        rep += strfmt("texture: page %04X clut %04X texel %d %d", h.tpage, h.clut, h.u, h.v);
        if (h.crop >= 0) {
            const auto& cr = part_crops(L, 10000 + h.mesh);
            const std::vector<int> own = owned_crops(L, L.c.file, 10000 + h.mesh);
            const int at = (int)(std::find(own.begin(), own.end(), h.crop) - own.begin());
            rep += strfmt(", mesh %d (%s) texture %d of %d, %dx%d %s, grid #%02d of %d%s", h.mesh, L.c.meshes[h.mesh].name.c_str(), h.crop,
                          (int)cr.size(), cr[h.crop].w(), cr[h.crop].h(), cr[h.crop].file_name().c_str(), at, (int)own.size(),
                          at < (int)own.size() ? "" : " (not in the grid: alone)");
        }
        rep += "\n";
        rep += strfmt("face: %d corners on its page:", h.fn);   // 02.11.2026 (4.2 rest, F12): what the texture page outlines
        for (int k = 0; k < h.fn; k++) rep += strfmt(" %d,%d", h.fuv[k * 2], h.fuv[k * 2 + 1]);
        rep += "\n";
        // 10.11.2026 (S37k): what the view draws it with, and the room's video memory under its face
        rep += v3d_.tri_debug(h.tri);
        // 13.12.2026 (S125c): the game's light of its polygon in the view (Lit as in the game) - its place in the map, the side the
        // map was baked for and the side the eye sees (its back: the map's ambient)
        if (v3d_.game_on && h.tri >= 0 && (size_t)h.tri < gb_light_.poly.size()) {
            const int p = gb_light_.poly[(size_t)h.tri], f = (size_t)h.tri < gb_light_.flag.size() ? (gb_light_.flag[(size_t)h.tri] & 15) : 0;
            const size_t o = p > 0 ? ((size_t)(p >> 8) * 1024 + (size_t)(p & 255) * 4) * 4 : 0;
            if (p > 0 && f == 0 && o + 16 <= gb_light_.T.size() && gb_light_.T[o + 3] > 0.5f) {
                const float* t3 = &gb_light_.T[o + 12];
                float eye[3];
                v3d_.eye_mm(eye);
                const float s = t3[0] * (eye[0] - h.p[0]) + t3[1] * (eye[1] - h.p[1]) + t3[2] * (eye[2] - h.p[2]);
                rep += strfmt("light map: polygon %d, %s, the eye on %s; the back's light (the ambient) %.3f %.3f %.3f\n", p,
                              t3[3] < 0 ? "two-sided (both sides lit)" : "one-sided", t3[3] < 0 ? "a side of it" : s > 0 ? "its face" : "its back",
                              gb_light_.amb[0], gb_light_.amb[1], gb_light_.amb[2]);
            } else
                rep += strfmt("light map: none (polygon %d, flags %d) - its painted light\n", p, f);
        }
        if (h.tpage != 0xFFFF && h.fn >= 3) {
            int lo[2] = {255, 255}, hi[2] = {0, 0};
            for (int k = 0; k < h.fn; k++)
                for (int a = 0; a < 2; a++) { lo[a] = std::min(lo[a], (int)h.fuv[k * 2 + a]); hi[a] = std::max(hi[a], (int)h.fuv[k * 2 + a]); }
            std::vector<uint32_t> px;
            room_vram(L).decode_rect(h.tpage, clut_x(h.clut), clut_y(h.clut), lo[0], lo[1], hi[0] - lo[0] + 1, hi[1] - lo[1] + 1, px);
            double sum[4] = {0, 0, 0, 0};
            for (uint32_t c : px)
                for (int k = 0; k < 4; k++) sum[k] += (c >> (8 * k)) & 0xFF;
            const double n = std::max<size_t>(1, px.size());
            rep += strfmt("the room's video memory under its face: %d texels, mean %.0f %.0f %.0f alpha %.0f\n", (int)px.size(), sum[0] / n, sum[1] / n,
                          sum[2] / n, sum[3] / n);
        }
    }
    if (sel_.k == K_PIECES) {
        float eye[3];
        v3d_.eye_mm(eye);
        std::map<int, std::pair<float, int>> big;   // lead -> its largest face the view draws (area, triangle)
        auto mid = [&](const PickTri& q, float c[3]) { for (int k = 0; k < 3; k++) c[k] = q.a[k] + (q.e1[k] + q.e2[k]) / 3.0f; };
        for (size_t i = 0; i < pick_tris_.size(); i++) {
            const PickTri& q = pick_tris_[i];
            if (q.kind != 1) continue;
            const float n[3] = {q.e1[1] * q.e2[2] - q.e1[2] * q.e2[1], q.e1[2] * q.e2[0] - q.e1[0] * q.e2[2], q.e1[0] * q.e2[1] - q.e1[1] * q.e2[0]};
            float c[3];
            mid(q, c);
            if (v3d_.cull && n[0] * (c[0] - eye[0]) + n[1] * (c[1] - eye[1]) + n[2] * (c[2] - eye[2]) <= 0) continue;
            const float area = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            auto it = big.find(q.owner);
            if (it == big.end() || area > it->second.first) big[q.owner] = {area, (int)i};
        }
        const std::vector<std::string> titles = entry_titles(L, L.ed.pieces, 2);
        int self = 0, other = 0;
        for (auto& kv : big) {
            float c[3], sx, sy;
            mid(pick_tris_[kv.second.second], c);
            const std::string t = kv.first >= 0 && kv.first < (int)titles.size() ? titles[kv.first] : std::string("?");
            if (!v3d_.project(c[0], c[1], c[2], sx, sy) || sx < 0 || sy < 0 || sx >= w || sy >= h_px) {
                rep += strfmt("piece %d %s: off the view\n", kv.first, t.c_str());
                continue;
            }
            MeshHit g;
            const bool hit = mesh_pick(L, sx, sy, g, false);
            const int gp = geo_piece(L, sx, sy);
            rep += strfmt("piece %d %s: its face at px %.0f %.0f -> %s %d%s%s\n", kv.first, t.c_str(), sx, sy, hit ? kinds[g.kind] : "nothing",
                          g.owner, g.clear ? strfmt(" (through %d transparent texels)", g.clear).c_str() : "",
                          gp == kv.first ? " (a click picks it)" : "");
            (gp == kv.first ? self : other)++;
        }
        rep += strfmt("pieces: %d picked by a click on their face, %d covered there (nearer or see-through)\n", self, other);
    }
    tex_hit_ = h;
    bool menu = false;
    if (pick_menu_) {
        menu = true;
        rep += "action: the right button's menu open there\n";
    } else if (sel_.k == K_PIECES) {   // as a click let go where it was pressed (viewport_edit)
        const int i = geo_piece(L, x, y);
        if (i != edit_sel_) { edit_sel_ = i; edit_scroll_ = i >= 0; manip_.reset(); placement_refresh(L, 2); }
        rep += i >= 0 ? strfmt("action: click - picked piece %d %s\n", i, entry_titles(L, L.ed.pieces, 2)[i].c_str()) : std::string("action: click - picked none\n");
    } else if (ok && h.crop >= 0) {
        if (pick_probe_xy_[2] != 0) {   // the view moved first: the grid's view keeps that camera (keep_view_next_)
            v3d_.zoom(pick_probe_xy_[2]);
            rep += strfmt("view zoomed %g steps\n", pick_probe_xy_[2]);
        }
        tex_here_open();
        rep += strfmt("action: Texture here - %s, texture %d marked\n", sel_.b < 0 ? "the grid" : "the texture alone", h.crop);
        if (pick_alone_ && sel_.k == K_PTEX && sel_.b < 0) {   // 02.11.2026 (4.2 rest, F12): as a click on its cell
            select(Sel{sel_.f, K_PTEX, sel_.a, h.crop});
            rep += "then the texture alone\n";
        }
    } else rep += "action: Texture here not offered\n";
    write_text(u8path(shot_path + ".pick.txt"), rep);
    return menu;
}

// ---------------------------------------------------------------- placed pieces (CREATE with its own place / turn)
void App::pieces_panel(Loaded& L) {
    RoomEdit& E = L.ed;
    pieces_fresh(L);
    const StoryNow& SNow = story_of(L);   // 13.11.2026 (S49): what the story does to the pieces' slots
    {   // 08.11.2026 (S17, D3): Save, Undo, Redo and Revert to game... are the header's (the pieces are commands of the room's
        // script: Save saves it with its other changes); here what that Revert takes back - only the pieces' places and turns
        bool moved = false;   // 01.11.2026: only the pieces go back (the script's other changes stay)
        std::map<int, const json*> by;
        for (auto& p : E.pieces_orig) by[p.value("at", -1)] = &p;
        for (auto& p : E.pieces) {
            // 10.11.2026 (S36): a game's piece deleted or of another mesh - back too
            moved = moved || p.value("deleted", false) || (p.count("was") && p.value("at", (int64_t)0) < (int64_t)kNewPieceAt);
            auto it = by.find(p.value("at", -1));
            if (it != by.end())
                for (const char* k : {"x", "y", "z", "rx", "ry", "rz"}) moved = moved || p.value(k, 0) != it->second->value(k, 0);
        }
        revert_decl("pieces", moved && !E.script_newer,
                    T("Every piece of the game as in the game: its place, turn and mesh, the deleted ones back; saved (the script's other changes and "
                      "the pieces put here stay).",
                      "Все куски игры как в игре: места, повороты и меши, удалённые - обратно; с сохранением (другие правки скрипта и куски, "
                      "поставленные здесь, остаются)."),
                    [this, &L] {   // 10.11.2026 (S36): the deleted ones and the meshes back too (pieces_revert_all names the step)
                        if (pieces_revert_all(L) && save_edit(L, 3))
                            L.ed.msg = T("The pieces as in the game (saved), building...", "Куски как в игре (сохранено), сборка...");
                    });
        // 16.11.2026 (S70, the audit's B13): To last save - the pieces are lines of the script: the script as saved
        revert_saved_decl(E.dirty_script || E.dirty_pieces, "The changes of the pieces and of the script since the last save go.",
                          [this, &L] { edit_to_saved(L, 3); });
    }
    script_newer_line(E);
    hint_line(T(move_hint(true, true, nullptr, "add here").c_str(), "Стрелка: вдоль неё. Квадрат: на своей высоте. Кольцо: поворот."), edit_help(true));
    bool changed = false;
    // 01.11.2026 (review): the rows as the enemies' and items' - the title as the view names it, tags on the right, the pick's
    // record the one open, the row and its mark yellow together
    const std::vector<std::string> titles = entry_titles(L, E.pieces, 2);
    // 02.11.2026 (4.2.15): a group as in the enemies' list
    const bool mine = edit_file_ == L.c.file && edit_items_ == 2;
    if (mine) group_check((int)E.pieces.size());
    const int pick = mine && edit_group_.empty() ? edit_sel_ : -1;
    open_pick_ = pick;
    open_list_ = &E.pieces;
    if (mine && !edit_group_.empty()) group_panel(L, 2, edit_group_);
    std::map<int, std::string> sub_names;   // 02.11.2026 (4.2 rest, F16): the subroutines' names, read for an open record
    ImGui::BeginChild("list");
    // 08.11.2026 (S22a, D8 "one list of pieces"): every placed piece is a row of the Room tab (the Outliner, on the left) and a model in
    // the view; here only the pick - its record open - or the group's rows (a click picks one alone)
    bool any = false;
    for (int i = 0; i < (int)E.pieces.size() && !any; i++) any = E.pieces[i].value("placed", false) && E.pieces[i].value("lead", i) == i;
    if (!any) ImGui::TextDisabled("%s", "No placed pieces. Right click in the view: a piece of another room here.");
    else if ((pick < 0 || pick >= (int)E.pieces.size()) && !(mine && !edit_group_.empty()))
        ImGui::TextDisabled("%s", "Pick a piece: click it in the view, or in Room.");
    for (int i = 0; i < (int)E.pieces.size(); i++) {
        json& p = E.pieces[i];
        if (!p.value("placed", false) || p.value("lead", i) != i) continue;
        if (i != pick && !(mine && !edit_group_.empty() && picked(i))) continue;
        ImGui::PushID(i);
        std::string subs;
        for (auto& q : E.pieces)
            if (q.value("lead", -1) == i) subs += (subs.empty() ? "" : ", ") + std::to_string(q.value("sub", -1));
        const bool is_sel = pick == i;
        const bool in_pick = is_sel || (mine && !edit_group_.empty() && picked(i));   // 02.11.2026 (4.2.15)
        const bool other = !piece_in_state(E, i);   // 01.11.2026: not in the state the view shows
        std::vector<RowTag> tags;
        if (p.value("anim", 0)) tags.push_back({T("Animated", "Анимация"), T("A scene of the game animates this piece", "Этот кусок анимирует сцена игры"), 0});
        if (other)
            tags.push_back({T("Other state", "Другое состояние"), T("Not in the state of the room the view shows", "Не в том состоянии комнаты, что в виде"), 0});
        // 13.11.2026 (S49, the main session's rule of 13.11): what the story does to its slot (English only, the player's 13.11)
        const int pslot = p.value("slot", -1);
        const std::string slab = room_dyn_slot_label(SNow.dyn, pslot);
        const std::string stag = slab == "never" ? std::string("Never seen") : "Story: " + slab;
        const std::string stip = room_dyn_slot_words(SNow.dyn, pslot);
        if (!slab.empty()) tags.push_back({stag.c_str(), stip.c_str(), story_tag_color(slab)});
        const bool in_grp = !is_sel && in_pick;   // 08.11.2026 (S22a): a row of the group - its title only (a click picks it alone)
        const bool hot_row = edit_hov_ == i && edit_file_ == L.c.file && edit_items_ == 2;
        const bool lead = in_pick && mine && !edit_group_.empty() && i == edit_sel_;   // 02.11.2026 (b2 fixes): the active one brighter
        if (in_pick) ImGui::PushStyleColor(ImGuiCol_Header, lead ? ImVec4(0.93f, 0.56f, 0.22f, 1) : ImVec4(0.56f, 0.32f, 0.14f, 1));   // (b2b fixes) the others darker
        else push_grey_header();   // 08.11.2026 (S18, D4): a row not picked grey (every row was orange)
        if (other || hot_row) ImGui::PushStyleColor(ImGuiCol_Text, hot_row ? ImVec4(1.0f, 0.86f, 0.27f, 1) : ImGui::GetStyle().Colors[ImGuiCol_TextDisabled]);
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        const bool open = ImGui::CollapsingHeader((titles[i] + "###h").c_str(), ImGuiTreeNodeFlags_Leaf) && !in_grp;
        if (other || hot_row) ImGui::PopStyleColor();
        if (in_grp && ImGui::IsItemClicked()) {
            pick_set({i}, i);
            placement_refresh(L, 2);
        }
        row_marks(c0, -1, tags, in_pick);
        ImGui::PopStyleColor();   // the row's colour (picked or grey)
        if (mine && i == edit_sel_ && in_pick && edit_scroll_) { ImGui::SetScrollHereY(0.2f); edit_scroll_ = false; }
        if (open) {
            ImGui::Indent(8);
            mods_mark(mods_of_group(L, p.value("gi", -1)));   // 01.11.2026 (item 20): the game draws a model of mods
            ImGui::BeginDisabled(E.script_newer);   // 01.11.2026 (review): a newer Studio's script.txt - read only
            int pos[3] = {p.value("x", 0), p.value("y", 0), p.value("z", 0)};   // 02.11.2026 (4.2.22): the one position field
            ImGui::SetNextItemWidth(240);
            if (pos_field(T("X, height, Z", "X, высота, Z"), pos, "xyz")) {
                p["x"] = pos[0];
                p["y"] = pos[1];
                p["z"] = pos[2];
                pieces_sync(E.pieces, i);
                changed = true;
            }
            auto deg = [](int v) { float d = fmodf(v * 360.0f / 4096.0f, 360.0f); return d < 0 ? d + 360.0f : d; };
            float rot[3] = {deg(p.value("rx", 0)), deg(p.value("ry", 0)), deg(p.value("rz", 0))};
            ImGui::SetNextItemWidth(240);
            if (ImGui::InputFloat3(T("turn X, Y, Z (°)", "поворот X, Y, Z (°)"), rot, "%.1f")) {
                p["rx"] = (int)lroundf(rot[0] * 4096.0f / 360.0f) & 4095;
                p["ry"] = (int)lroundf(rot[1] * 4096.0f / 360.0f) & 4095;
                p["rz"] = (int)lroundf(rot[2] * 4096.0f / 360.0f) & 4095;
                pieces_sync(E.pieces, i);
                changed = true;
            }
            ImGui::EndDisabled();
            // 02.11.2026 (4.2 rest, F16): by names - its mesh group as the Script view's line says it, the subroutines that set it as
            // its list names them; the numbers (slot, the command's place, the mesh group's address, the subroutines) in the tooltip
            if (sub_names.empty()) sub_names = sub_titles(L, true);
            std::string by;
            for (auto& q : E.pieces)
                if (q.value("lead", -1) == i) {
                    auto st = sub_names.find(q.value("sub", -1));
                    by += (by.empty() ? "" : ", ") + (st != sub_names.end() ? st->second : strfmt("Event %d", q.value("sub", -1)));   // (S117) English
                }
            if (const std::string fr = p.value("from", std::string()); !fr.empty()) {   // 08.11.2026 (item 25): a piece of another room
                const std::string room = fr.substr(0, fr.find(' '));
                piece_line_ = strfmt(T("Mesh of %s, set in %s", "Меш из %s, ставится в: %s"), room.c_str(), by.c_str());
                piece_tip_ = strfmt(T("Slot %d, new command #%u, the mesh group %s of %s: the build copies it here, its pictures too where they fit",
                                      "Слот %d, новая команда #%u, группа мешей %s из %s: сборка копирует её сюда, картинки тоже, если есть место"),
                                    p.value("slot", 0), (unsigned)(p.value("at", (int64_t)0) - (int64_t)kNewPieceAt), fr.substr(fr.find(' ') + 1).c_str(),
                                    room.c_str());
                if (const int np = p.value("polys", 0); np > 0) {   // 11.11.2026 (S38d): of picked polygons
                    piece_line_ = strfmt(T("%d polygons of %s, set in %s", "%d полигонов из %s, ставится в: %s"), np, room.c_str(), by.c_str());
                    piece_tip_ = strfmt(T("Slot %d, new command #%u: the build copies these polygons of %s here as a piece (%s), the middle of "
                                          "their box at its place",
                                          "Слот %d, новая команда #%u: сборка копирует эти полигоны %s сюда куском (%s), середина их коробки - в "
                                          "его месте"),
                                        p.value("slot", 0), (unsigned)(p.value("at", (int64_t)0) - (int64_t)kNewPieceAt), room.c_str(),
                                        fr.substr(fr.find(' ') + 1).c_str());
                }
            } else {
                piece_line_ = strfmt(T("Mesh group %d, set in %s", "Группа мешей %d, ставится в: %s"), p.value("gi", -1), by.c_str());
                piece_tip_ = strfmt(T("Slot %d, command @%04X, mesh at %s, subroutines %s", "Слот %d, команда @%04X, меш по адресу %s, подпрограммы %s"),
                                    p.value("slot", 0), p.value("at", 0), p.value("group", std::string()).c_str(), subs.c_str());
            }
            ImGui::TextDisabled("%s", piece_line_.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", piece_tip_.c_str());
            piece_actions_row(L, {i});   // 10.11.2026 (S36): Duplicate, Replace with, Delete
            // 05.12.2026 (S104, the player: "or in a piece too some function, to pick all the polygons of this piece and edit
            // them"): Edit Mesh with the polygons of its copy picked - their marks go to the game by the bake
            if (const std::string fr = p.value("from", std::string()); !fr.empty() && !p.value("deleted", false)) {
                if (ImGui::SmallButton(T("Pick its polygons###ppolys", "Выбрать его полигоны###ppolys"))) piece_pick_polys(L, upper(fr));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", T("Edit Mesh with this piece's polygons picked: their Hide, Two-sided / One-sided, In camera N\n"
                                              "go to the game by the bake (Save). Pieces of the same polygons share them (one copy in the room)",
                                              "Edit Mesh с выбранными полигонами куска: их Hide, Two-sided / One-sided, In camera N\n"
                                              "идут в игру через бейк (Save). У кусков из тех же полигонов они общие (одна копия в комнате)"));
            }
            ImGui::Unindent(8);
        }
        ImGui::PopID();
    }
    {   // 10.11.2026 (S36): the game's pieces deleted - Restore brings one back
        int nd = 0;
        for (int i = 0; i < (int)E.pieces.size(); i++) nd += E.pieces[i].value("deleted", false) && E.pieces[i].value("lead", i) == i;
        if (nd && ImGui::TreeNode("##pdel", "Deleted (%d)", nd)) {
            int back = -1;
            for (int i = 0; i < (int)E.pieces.size(); i++) {
                if (!E.pieces[i].value("deleted", false) || E.pieces[i].value("lead", i) != i) continue;
                ImGui::PushID(i);
                ImGui::BeginDisabled(E.script_newer);
                if (ImGui::SmallButton("Restore")) back = i;
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::TextUnformatted(i < (int)titles.size() ? titles[i].c_str() : "?");
                ImGui::PopID();
            }
            ImGui::TreePop();
            if (back >= 0) piece_restore(L, back);
        }
    }
    ImGui::EndChild();
    if (changed) {
        pieces_write(E);
        room_mesh(L, true);
        placement_refresh(L, 2);
    }
}

// ---------------------------------------------------------------- правка мышью во вьюпорте
// новая запись по образцу src (копия команды игры: свободный слот / зона / флаг «взят» — converter, placement.cpp) в точке x, z
static bool push_at(json& arr, json c, bool items, float x, float z);
// 01.11.2026: also a record of the clipboard (clip_paste: one of this room, copied before)
static bool add_copy_rec(json& arr, json c, bool items, float x, float z) {
    if (!c.is_object()) return false;
    const int from = c.count("copy_of") ? jint(c, "copy_of", -1) : jint(c, "offset", -1);
    if (from < 0 && !c.count("copy_of")) return false;   // 01.11.2026: an enemy or item made from nothing copies as one
    for (const char* k : {"offset", "removed", "subroutine", "slot", "zone_index", "taken_flag", "model_section"}) c.erase(k);
    c["copy_of"] = from;
    if (!items) enemy_as_actor(c);
    return push_at(arr, c, items, x, z);
}
static bool add_copy(json& arr, int src, bool items, float x, float z) {
    return src >= 0 && src < (int)arr.size() && add_copy_rec(arr, arr[src], items, x, z);
}

// the entry moved so that its point is at x, z (01.11.2026: also a record of the game the paste of a cut brings back)
static bool shift_to(json& c, bool items, float x, float z) {
    float px, py, pz;
    if (!placement_point(c, items, px, py, pz)) return false;
    const int dx = (int)lroundf(x - px), dz = (int)lroundf(z - pz);
    if (items) for (auto& v : c["zone"]) { v[0] = v[0].get<int>() + dx; v[1] = v[1].get<int>() + dz; }
    else { c["x"] = c["x"].get<int>() + dx; c["z"] = c["z"].get<int>() + dz; }
    return true;
}

// ... and added (01.11.2026: also one that is not of the room, add_any_item)
static bool push_at(json& arr, json c, bool items, float x, float z) {
    if (!shift_to(c, items, x, z)) return false;
    arr.push_back(c);
    return true;
}

// место записи → (x, y, z) мм (01.11.2026: the step is the caller's - the view's corner, snap_corner); у предмета высота — этаж
// (по 425 мм), зона сдвигается целиком
static bool move_entry(json& e, bool items, float x, float y, float z) {
    float ox, oy, oz;
    if (!placement_point(e, items, ox, oy, oz)) return false;
    const int dx = (int)lroundf(x) - (int)lroundf(ox), dz = (int)lroundf(z) - (int)lroundf(oz);
    bool ch = false;
    if (items) {
        if (dx || dz) { for (auto& v : e["zone"]) { v[0] = v[0].get<int>() + dx; v[1] = v[1].get<int>() + dz; } ch = true; }
        const int fl = std::clamp((int)lroundf(-y / 425.0f), 0, 7);
        if (e.count("floor") && fl != e.value("floor", 0)) { e["floor"] = fl; ch = true; }
        return ch;
    }
    if (dx || dz) {
        e["x"] = std::clamp(e["x"].get<int>() + dx, -32768, 32767);
        e["z"] = std::clamp(e["z"].get<int>() + dz, -32768, 32767);
        ch = true;
    }
    const int ny = std::clamp((int)lroundf(y), -32768, 32767);
    if (e.count("y") && ny != e.value("y", 0)) { e["y"] = ny; ch = true; }
    return ch;
}

// 01.11.2026: v to the step's grid (mm)
static float snap_to(float v, int step) { return step > 1 ? roundf(v / step) * step : roundf(v); }

// 01.11.2026: the menu Add here - the search (letters of any case), an item's name as the menu shows it (the game's codes
// of the font: {#70} a space, {#76} &; 02.11.2026 b2b_wording: as their signs, font_signs - {#70} is +)
static bool find_ci(const std::string& s, const std::string& q) {
    return std::search(s.begin(), s.end(), q.begin(), q.end(),
                       [](char a, char b) { return tolower((unsigned char)a) == tolower((unsigned char)b); }) != s.end();
}

// 02.11.2026 (4.2 rest, b2b_wording, finding 24): the codes as the font's image draws them (font_signs: {#70} is +, not a space)
std::string item_title(int id) { return font_signs(item_name(id)); }

const char* item_group_title(int g) {
    switch (g) {
    case kItemWeapon: return T("Weapons", "Оружие");
    case kItemPart: return T("Weapon parts", "Части оружия");
    case kItemAmmo: return T("Ammo", "Патроны");
    case kItemHeal: return T("Healing", "Лечение");
    case kItemKey: return T("Keys and cards", "Ключи и карты");
    case kItemDisc: return T("Discs", "Диски");
    default: return T("Key items", "Ключевые предметы");
    }
}

static float seg_dist(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy;
    float t = l2 > 0 ? ((px - ax) * vx + (py - ay) * vy) / l2 : 0;
    t = std::clamp(t, 0.0f, 1.0f);
    const float dx = ax + vx * t - px, dy = ay + vy * t - py;
    return sqrtf(dx * dx + dy * dy);
}

// 01.11.2026: the game's walkable floor (the room's collision: rectangles with a height at each corner, as the collision view
// draws them) under x, z - the one nearest to the height near_y (mm, Y down); false - no floor there
bool floor_at(const RoomInfo& r, float x, float z, float near_y, float& y) {
    if (!r.coll.ok) return false;
    bool any = false;
    float best = 1e9f;
    for (const auto& row : r.coll.floors)
        for (const FloorRec& f : row) {
            if (!f.sx || !f.sz) continue;
            const float u = (x - f.x) / f.sx, v = (z - f.z) / f.sz;
            if (u < 0 || u > 1 || v < 0 || v > 1) continue;
            const float h = (1 - v) * ((1 - u) * f.h[0] + u * f.h[1]) + v * ((1 - u) * f.h[2] + u * f.h[3]);
            if (fabsf(h - near_y) < best) { best = fabsf(h - near_y); y = h; any = true; }
        }
    return any;
}

// the first floor of the game the ray o + t d (game coordinates) meets, each rectangle as two triangles; p - the point
bool floor_hit(const RoomInfo& r, const float o[3], const float d[3], float p[3]) {
    if (!r.coll.ok) return false;
    float best = 1e30f;
    auto tri = [&](const float* a, const float* b, const float* c) {
        const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        const float pv[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
        const float det = e1[0] * pv[0] + e1[1] * pv[1] + e1[2] * pv[2];
        if (fabsf(det) < 1e-9f) return;
        const float tv[3] = {o[0] - a[0], o[1] - a[1], o[2] - a[2]};
        const float u = (tv[0] * pv[0] + tv[1] * pv[1] + tv[2] * pv[2]) / det;
        if (u < 0 || u > 1) return;
        const float qv[3] = {tv[1] * e1[2] - tv[2] * e1[1], tv[2] * e1[0] - tv[0] * e1[2], tv[0] * e1[1] - tv[1] * e1[0]};
        const float v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) / det;
        if (v < 0 || u + v > 1) return;
        const float t = (e2[0] * qv[0] + e2[1] * qv[1] + e2[2] * qv[2]) / det;
        if (t > 0 && t < best) best = t;
    };
    for (const auto& row : r.coll.floors)
        for (const FloorRec& f : row) {
            if (!f.sx || !f.sz) continue;
            const float a[3] = {(float)f.x, (float)f.h[0], (float)f.z}, b[3] = {(float)(f.x + f.sx), (float)f.h[1], (float)f.z},
                        c[3] = {(float)(f.x + f.sx), (float)f.h[3], (float)(f.z + f.sz)}, d4[3] = {(float)f.x, (float)f.h[2], (float)(f.z + f.sz)};
            tri(a, b, c);
            tri(a, c, d4);
        }
    if (best >= 1e30f) return false;
    for (int k = 0; k < 3; k++) p[k] = o[k] + d[k] * best;
    return true;
}

// a record's height (mm, Y down): an enemy's feet, an item's floor level (425 mm each)
static bool set_height(json& e, bool items, float y) {
    if (items) {
        const int fl = std::clamp((int)lroundf(-y / 425.0f), 0, 7);
        if (!e.count("floor") || fl == e.value("floor", 0)) return false;
        e["floor"] = fl;
        return true;
    }
    const int ny = std::clamp((int)lroundf(y), -32768, 32767);
    if (e.count("y") && ny == e.value("y", 0)) return false;
    e["y"] = ny;
    return true;
}

// the item record a new item copies: one in the common item box of CORE (any item looks right in it), else any item record
// (01.11.2026: core_only - none then; the disc's common box item serves, add_any_item)
static int item_template(const json& items, int sel, bool core_only = false) {
    auto core_box = [](const json& e) {
        uint32_t g = 0;
        try { g = (uint32_t)std::stoul(e.value("model_group", std::string("0")), nullptr, 16); } catch (...) { return false; }
        return (g & 0x1FFFFFu) == 0x180000u;
    };
    auto usable = [&](const json& e) { return e.count("zone") && e["zone"].size() == 4 && (e.count("offset") || e.value("copy_of", -1) >= 0); };
    if (sel >= 0 && sel < (int)items.size() && usable(items[sel]) && !items[sel].value("removed", false) && core_box(items[sel])) return sel;
    int any = -1;
    for (int pass = 0; pass < 2; pass++)   // the shown ones first; a removed one is copied as it was (placement.cpp)
        for (int i = 0; i < (int)items.size(); i++) {
            if (!usable(items[i]) || items[i].value("removed", false) != (pass == 1)) continue;
            if (core_box(items[i])) return i;
            if (any < 0) any = i;
        }
    return core_only ? -1 : any;
}

// 01.11.2026: a new ACTOR record from nothing (placement.cpp: copy_of -1) - no record of the room it depends on; the look gives
// kind, model and motions; a dinosaur comes to fight (a raptor of the normal temper), people as the game has them.
// 14.12.2026 (S132): a dinosaur unaware at first (ai 0), as the game's own; the raptor's Start in its record
int App::add_any_enemy(Loaded& L, const EnemyLook& l, float x, float y, float z) {
    json n = {{"op", "20"}, {"copy_of", -1}, {"x", std::clamp((int)lroundf(x / 10.0f) * 10, -32768, 32767)},
              {"y", std::clamp((int)lroundf(y), -32768, 32767)}, {"z", std::clamp((int)lroundf(z / 10.0f) * 10, -32768, 32767)},
              {"rotation", 0}, {"ai", 0}, {"hp", 0}, {"death_flag", 0}};
    enemy_apply_look(L, n, l, l.kind != 1, l.kind == 2 ? 4 : l.full->variant);
    make_new(n, false);
    L.ed.enemies.push_back(n);
    L.ed.dirty_enemies = true;
    return (int)L.ed.enemies.size() - 1;
}

int App::add_any_item(Loaded& L, int src, int id, float x, float y, float z) {
    json& arr = L.ed.items;
    if (src >= 0) {
        if (!add_copy(arr, src, true, x, z)) return -1;
    } else {
        // 01.11.2026 (STUDIO_REVIEW_1101 4.1): no item of the common box in the room - the disc's one (placement.cpp copy_of -1:
        // the build takes its bytes); its count belongs to its own item
        if (!flags_ready_.load() || !core_item_.is_object()) return -1;
        json n = core_item_;
        for (const char* k : {"zone_index", "taken_flag", "model_section"}) n.erase(k);
        n["copy_of"] = -1;
        n["count"] = 1;
        if (!push_at(arr, n, true, x, z)) return -1;
    }
    json& c = arr.back();
    c["item"] = id;
    if (jint(c, "count", 1) <= 0) c["count"] = 1;
    set_height(c, true, y);
    make_new(c, true);   // the label item_name too
    L.ed.dirty_items = true;
    return (int)arr.size() - 1;
}

// ---- 08.11.2026 (S22d, PLAN_43 S8, ux 5.3): one right-click menu in every view of a room. A kind of another page is asked of
// that page (room_add_: the page opened, it does it once it is up, as its own menu does - one step, one Ctrl+Z)
bool App::room_add_due(const Loaded& L, Kind k) {
    if (!room_add_.f) return false;
    if (frame_no - room_add_.frame > 120) {   // its page never came up (another room, another file picked): dropped
        room_add_ = RoomAdd();
        scn_page_back_ = K_NONE;   // (S187, the review)
        return false;
    }
    return room_add_.f == L.c.file && room_add_.k == k;
}

void App::room_add_ask(Loaded& L, const RoomAdd& a) {
    room_add_ = a;
    room_add_.f = L.c.file;
    room_add_.frame = frame_no;
    if (ra_plus_) {   // the "+" of a group: at the view's middle; an enemy or an item then follows the mouse
        room_add_.mid = true;
        room_add_.follow = a.k == K_ENEMIES || a.k == K_ITEMS;
    }
    // (S187) a door or a zone asked for on its own page: once its line is in, back to that page with it picked
    scn_page_back_ = a.k == K_SCRIPT && a.what == 3 && sel_.f == L.c.file && (sel_.k == K_DOORS || sel_.k == K_ZONES) ? sel_.k : K_NONE;
    if (!(sel_.f == L.c.file && sel_.k == a.k)) {
        if (sel_.f == L.c.file) keep_view_next_ = true;   // the same room: the camera stays where it looks
        select(Sel{L.c.file, a.k, -1, -1});
    }
    ImGui::CloseCurrentPopup();
}

// 22.12.2026 (S187): the list of a kind's "+" - one at the floor the view's middle looks at once its page is up (an enemy or an item
// then follows the mouse until a click)
void App::room_plus_items(Loaded& L, int kind) {
    float at[3];
    v3d_.target_mm(at);
    ra_plus_ = true;
    room_add_items(L, kind, at, false);
    ra_plus_ = false;
}

// 22.12.2026 (S187, the audit 4.7, the player: "I agree with all your proposals": one row Add on every page, one rule): what the page
// adds, a row under its hint line, as Light sources and Camera collision have it
void App::room_add_row(Loaded& L, int kind) {
    if (!L.c.is_room) return;
    if (kind == 8 || kind == 9) {
        coll_add_row(L, kind == 9);
        return;
    }
    const char* what = kind == 0 ? "Enemy or person..." : kind == 1 ? "Item..." : kind == 3 ? "Door..." : "Zone...";
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Add");
    ImGui::SameLine();
    if (ImGui::Button(strfmt("%s###addrow%d", what, kind).c_str())) ImGui::OpenPopup("##addrowl");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", kind <= 1 ? "It follows the mouse in the view until a click puts it (right click in the view: there)"
                                          : "At the floor the view looks at (right click in the view: there)");
    if (ImGui::BeginPopup("##addrowl")) {
        room_plus_items(L, kind);
        ImGui::EndPopup();
    }
}

// the point of the "+": the floor the middle of the view looks at (none there: the ground under it)
void App::room_add_mid(const Loaded& L, RoomAdd& a) {
    if (!a.mid) return;
    const float cx = v3d_.view_w() * 0.5f, cy = v3d_.view_h() * 0.5f;
    float o[3], d[3], p[3];
    a.floor = v3d_.ray(cx, cy, o, d) && floor_hit(L.c.room, o, d, p);
    if (a.floor) {
        for (int k = 0; k < 3; k++) a.at[k] = p[k];
        return;
    }
    v3d_.target_mm(a.at);
    a.at[1] = 0;
    v3d_.ground(cx, cy, 0, a.at[0], a.at[2]);
}

// Ctrl+click on an eye of the Room tab (or Show only this): that layer alone; again - the eyes as they were
void App::room_solo(int kind) {
    if (room_solo_k_ == kind) {
        for (int k = 0; k < 12; k++) room_layer_[k] = room_solo_back_[k];
        room_solo_k_ = -1;
        return;
    }
    if (room_solo_k_ < 0)
        for (int k = 0; k < 12; k++) room_solo_back_[k] = room_layer_[k];
    for (int k = 0; k < 12; k++) room_layer_[k] = k == kind;
    room_solo_k_ = kind;
}

// the list of one kind of the Room tab at the point at: 0 enemies and people, 1 items by groups, 3-7 the Script's lines of that
// group, 8 a floor and a wall, 9 a footstep zone; what the room has no place for is off, with the reason
void App::room_add_items(Loaded& L, int kind, const float at[3], bool on_floor) {
    ensure_edit(L);
    auto ask = [&](RoomAdd a) {
        for (int k = 0; k < 3; k++) a.at[k] = at[k];
        a.floor = on_floor;
        room_add_ask(L, a);
    };
    if (kind == 0) {
        std::string brief, brief_q;
        const std::string why = add_why(L, 0, false, &brief);
        const std::string why_q = add_why(L, 0, false, &brief_q, true);   // 14.12.2026 (S133): a dinosaur may wait in the creature queue
        std::vector<EnemyLook> looks = enemy_looks();
        std::stable_sort(looks.begin(), looks.end(), [](const EnemyLook& a, const EnemyLook& b) {
            if ((a.kind == 1) != (b.kind == 1)) return a.kind != 1;   // dinosaurs first, then people
            return a.name < b.name;
        });
        if (looks.empty()) ImGui::TextDisabled("%s", "The kinds of the game are still being collected...");
        bool people = false;
        for (const EnemyLook& l : looks) {
            if (l.kind == 1 && !people) {
                ImGui::SeparatorText("People");
                people = true;
            }
            const bool other = l.full && l.full->f && l.full->f->stem != L.c.file->stem;
            const std::string tag = other ? "from " + room_label(*l.full->f) : std::string();
            if (ImGui::MenuItem(strfmt("%s###e%d:%llx:%llx", l.name.c_str(), l.kind, (unsigned long long)l.key, (unsigned long long)l.look).c_str(),
                                tag.empty() ? nullptr : tag.c_str(), false, (l.kind >= 2 ? why_q : why).empty())) {
                RoomAdd a;
                a.k = K_ENEMIES;
                a.what = 0;
                a.look = l;
                ask(a);
            }
            const std::string& lw = l.kind >= 2 ? why_q : why;
            if (!lw.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", lw.c_str());
        }
        if (!why.empty() || !why_q.empty())
            ImGui::TextDisabled("%s", why_q.empty() ? (std::string(T("People: ", "Люди: ")) + brief).c_str() : brief_q.c_str());
        return;
    }
    if (kind == 1) {
        std::string brief;
        const std::string why = add_why(L, 1, false, &brief);
        const bool disc_box = flags_ready_.load() && core_item_.is_object();
        const bool item_ok = item_template(L.ed.items, -1, disc_box) >= 0 || disc_box;
        const std::string off = !why.empty() ? why
                              : item_ok ? std::string()
                              : !flags_ready_.load() ? std::string("The items of the game are still being collected...")
                                                     : std::string("No item record to copy");
        for (int g = 0; g < kItemGroups; g++)
            if (ImGui::BeginMenu(item_group_title(g))) {
                for (int id = 1; id < 0x70; id++) {
                    if (item_group(id) != g || item_name(id).empty()) continue;
                    if (ImGui::MenuItem(strfmt("%s###i%d", item_title(id).c_str(), id).c_str(), strfmt("#%d", id).c_str(), false, off.empty())) {
                        RoomAdd a;
                        a.k = K_ITEMS;
                        a.what = 1;
                        a.id = id;
                        ask(a);
                    }
                    if (!off.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", off.c_str());
                }
                ImGui::EndMenu();
            }
        if (!why.empty()) ImGui::TextDisabled("%s", brief.c_str());
        return;
    }
    if (kind >= 3 && kind <= 7) scn_add_items(L, kind, at, on_floor, false);
    else if (kind == 8 || kind == 9) coll_add_items(L, kind, at, true);
    else if (kind == 10) ccam_add_items(L, at);   // 08.11.2026 (S22g): a box, a wall of the camera collision
    else if (kind == 11) lights_add_items(L, at);   // 09.11.2026 (S32): a point, an ambient, a directional light
}

// the end of a room view's menu, before the game from here: what the page's own items do not add - enemies, items, the Script's
// lines with a place (to the top of Room start), a floor, a wall, a footstep zone - and the paste of another page's copy
void App::room_add_menu(Loaded& L, int head, const float at[3], bool on_floor) {
    if (!L.c.is_room) return;
    ensure_edit(L);
    const Kind own = sel_.k;
    if (head == 2) ImGui::SeparatorText("Add here");
    else if (head == 1) ImGui::Separator();
    if (own != K_ENEMIES && ImGui::BeginMenu("Enemy")) {
        room_add_items(L, 0, at, on_floor);
        ImGui::EndMenu();
    }
    if (own != K_ITEMS && ImGui::BeginMenu("Item")) {
        room_add_items(L, 1, at, on_floor);
        ImGui::EndMenu();
    }
    if (own != K_SCRIPT && !L.c.room.script_dir.empty() && ImGui::BeginMenu("Script line")) {
        scn_add_items(L, -1, at, on_floor, false);
        ImGui::EndMenu();
    }
    coll_add_items(L, own == K_COLL ? 9 : own == K_TRIGS ? 8 : -1, at, false);
    if (own != K_CCOLL && ImGui::BeginMenu("Camera collision")) {   // 08.11.2026 (S22g): a box, a wall there (its page adds it)
        ccam_add_items(L, at);
        ImGui::EndMenu();
    }
    if (own != K_LIGHTS && ImGui::BeginMenu("Light source")) {   // 09.11.2026 (S32): a point, an ambient, a directional light there
        lights_add_items(L, at);
        ImGui::EndMenu();
    }
    room_paste_item(L, at, on_floor);
}

// 01.11.2026 (player: "Ctrl+C, Ctrl+V ... the standard commands of any editor"): a copy goes onto the system's clipboard as
// JSON {"dcme_clipboard": 1, "what", "title", "room", "disc", ...} - another window of the Studio pastes it too; any other text
// there is not the Studio's (null)
const std::string& App::clip_app() {
    if (clip_app_.empty()) {
        std::random_device rd;
        clip_app_ = strfmt("%08X%08X", (unsigned)rd(), (unsigned)rd());
    }
    return clip_app_;
}

std::string App::clip_put(json j, const std::string& title) {
    std::string t = title;
    if (t.size() > 48) {
        size_t n = 45;
        while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) n--;   // not inside a letter
        t = t.substr(0, n) + "...";
    }
    j["dcme_clipboard"] = 1;
    j["title"] = t;
    j["disc"] = path_u8(disc_.image_path.filename());
    j["app"] = clip_app();
    clip_raw_ = j.dump(-1, ' ', false, json::error_handler_t::replace);
    if (!edit_probe_ && !multi_probe_ && !coll_clip_probe_ && ra_probe_.empty()) ImGui::SetClipboardText(clip_raw_.c_str());   // the checks leave the person's clipboard alone
    clip_ = j;
    clip_frame_ = frame_no;
    return t;
}

const json& App::clip_get() {
    if (edit_probe_ || multi_probe_ || coll_clip_probe_ || !ra_probe_.empty() || clip_frame_ == frame_no) return clip_;   // 02.11.2026: --multi-probe, --coll-clip-probe too; (S22d) --room-add-probe
    clip_frame_ = frame_no;
    const char* p = ImGui::GetClipboardText();
    const std::string s = p ? p : "";   // the backend frees its text on the next call
    if (s == clip_raw_) return clip_;
    clip_raw_ = s;
    clip_ = nullptr;
    if (s.find("\"dcme_clipboard\"") == std::string::npos) return clip_;
    try {
        json j = json::parse(s);
        // (review) the Studio's mark itself, as it writes it (a text that only mentions the word is not a copy)
        bool ok = j.is_object() && j.count("dcme_clipboard") && j["dcme_clipboard"].is_number_integer() && j["dcme_clipboard"].get<int>() == 1;
        for (const char* k : {"what", "title", "room", "disc"}) ok = ok && j.count(k) && j[k].is_string();
        if (ok) clip_ = std::move(j);
    } catch (...) {
    }
    return clip_;
}

std::string App::clip_kind(const json& j) {
    const std::string w = j.value("what", std::string()), t = j.value("title", std::string());
    if (w == "item") return strfmt(T("%s is an item", "%s - предмет"), t.c_str());
    if (w == "enemy") return strfmt(T("%s is an enemy", "%s - враг"), t.c_str());
    if (w == "lines") return strfmt(T("%s is a line of a script", "%s - строка скрипта"), t.c_str());
    if (w == "floor" || w == "wall") return strfmt(T("%s is of Collision", "%s - из вида «Коллизия»"), t.c_str());   // 02.11.2026 (4.2 batch1 F10)
    if (w == "zone") return strfmt(T("%s is of Footsteps", "%s - из вида «Звук шагов»"), t.c_str());
    return t;
}

// 01.11.2026 (review: "a clipboard's text edited by hand could crash the Studio"): a record of the clipboard is taken only when
// each field it shares with the room's records is of a kind they hold it as (a number where they hold a number...), the
// fields only a copy has - of theirs
static bool rec_types_ok(const json& arr, const json& rec) {
    auto cls = [](const json& v) { return v.is_number() ? 1 : v.is_string() ? 2 : v.is_boolean() ? 3 : v.is_array() ? 4 : v.is_object() ? 5 : 0; };
    static const std::map<std::string, int> own = {{"copy_of", 1}, {"rx", 1}, {"ry", 1}, {"rz", 1}, {"hidden", 2}, {"item_name", 2},
                                                   {"taken_flag", 1}, {"death_flag", 1}, {"removed", 3}};
    if (!rec.is_object()) return false;
    for (auto it = rec.begin(); it != rec.end(); ++it) {
        unsigned seen = 0;   // the kinds the room's records hold it as, a bit each
        for (const json& e : arr)
            if (e.is_object() && e.count(it.key())) seen |= 1u << cls(e[it.key()]);
        if (!seen) {
            auto o = own.find(it.key());
            if (o != own.end()) seen = 1u << o->second;
        }
        if (seen && !(seen & (1u << cls(it.value())))) return false;
    }
    return true;
}

// the clipboard's enemy or item into this room at x, y, z (on_floor: y is the game's floor there): a record of this room as its
// copy; one of another room - an item of the room's own record with its item, count and turn, an enemy of its kind and look
// from the game's catalog with its role, temper, turn and health; -1 - why. 01.11.2026 (review: "Cut and Paste is not a
// move"): the first paste of this window's Cut brings the record back - one of the game as it was (it was only removed: its
// flags, its hidden place), a new one with its hidden state and its flag while no other record took it; paste_back_ - what
// it was before (Esc of the copy following the mouse puts it back)
int App::clip_paste(Loaded& L, int what, float x, float y, float z, bool on_floor, std::string& why) {
    const bool items = what == 1;
    json& arr = items ? L.ed.items : L.ed.enemies;
    const size_t n0 = arr.size();
    int back_i = -1;
    paste_back_ = nullptr;
    try {
        const json& j = clip_get();
        if (j.is_null()) { why = T("Nothing copied yet", "Ещё ничего не скопировано"); return -1; }
        if (j.value("what", std::string()) != (items ? "item" : "enemy")) {
            why = T("Not pasted: ", "Не вставлено: ") + clip_kind(j);
            return -1;
        }
        std::string brief;   // (review) the toast says it in a few words
        const bool queue = !items && j.count("rec") && enemy_rec_queueable(j["rec"]);   // 14.12.2026 (S133): a dinosaur may wait in the queue
        if (!add_why(L, what, true, &brief, queue).empty()) { why = T("Not pasted. ", "Не вставлено. ") + brief; return -1; }
        if (!j.count("rec") || !j["rec"].is_object()) { why = T("Not pasted: the clipboard does not read", "Не вставлено: буфер не читается"); return -1; }
        const json& rec = j["rec"];
        const bool here = j.value("room", std::string()) == L.c.file->stem && j.value("disc", std::string()) == path_u8(disc_.image_path.filename());
        if (here && !rec_types_ok(arr, rec)) { why = T("Not pasted: the clipboard does not read", "Не вставлено: буфер не читается"); return -1; }
        const bool first = here && !cut_raw_.empty() && cut_raw_ == clip_raw_;
        int i = -1;
        if (first && rec.count("offset") && !rec.count("copy_of"))
            for (int k = 0; k < (int)arr.size() && i < 0; k++) {
                json& e = arr[k];
                if (!e.is_object() || e.count("copy_of") || !e.value("removed", false) || !e.count("offset") || e["offset"] != rec["offset"]) continue;
                paste_back_ = e;
                back_i = i = k;
                e.erase("removed");
                if (shift_to(e, items, x, z) && on_floor) set_height(e, items, y);   // a roster dinosaur has no place of its own
                (items ? L.ed.dirty_items : L.ed.dirty_enemies) = true;
            }
        const char* fk = items ? "taken_flag" : "death_flag";
        const int f = jint(rec, fk, -1);
        const bool f_free = first && f >= 1 && flags_ready_.load() && !flags_used(!items).count(f);   // before the copy holds it
        if (i < 0 && here && add_copy_rec(arr, rec, items, x, z)) {
            i = (int)arr.size() - 1;
            if (on_floor) set_height(arr[i], items, y);
            if (first && rec.count("copy_of")) {
                const int nf = f_free ? f : new_flag(!items);
                if (nf >= 0) arr[i][fk] = nf;
                else if (items) arr[i].erase(fk);   // the build picks one
                else arr[i][fk] = 0;
                paste_back_ = "cut";
            } else make_new(arr[i], items);
            (items ? L.ed.dirty_items : L.ed.dirty_enemies) = true;
        } else if (i < 0 && items) {
            i = add_any_item(L, item_template(arr, -1, flags_ready_.load() && core_item_.is_object()), jint(rec, "item", 1), x, y, z);
            if (i < 0) { why = T("No item record to copy here", "Здесь нет записи предмета для копии"); return -1; }
            arr[i]["count"] = std::max(1, jint(rec, "count", 1));
            for (const char* k : {"rx", "ry", "rz"})
                if (rec.count(k) && rec[k].is_number()) arr[i][k] = rec[k].get<int>() & 4095;
        } else if (i < 0) {
            if (!lib_.ready.load()) {
                why = T("Wait: the kinds of the game are still being read", "Дождись: виды игры ещё читаются");
                return -1;
            }
            int kind = -1;
            uint64_t key = 0, look = 0;
            if (j.count("look") && j["look"].is_object()) {
                const json& lk = j["look"];
                kind = jint(lk, "kind", -1);
                key = std::stoull(lk.value("key", std::string("0")), nullptr, 16);
                look = std::stoull(lk.value("look", std::string("0")), nullptr, 16);
            }
            const std::vector<EnemyLook> looks = enemy_looks();
            const EnemyLook* l = nullptr;
            for (auto& o : looks)
                if (o.kind == kind && o.key == key && o.look == look) l = &o;
            if (!l) { why = T("No such kind in the game's catalog", "Этого вида нет в каталоге игры"); return -1; }
            i = add_any_enemy(L, *l, x, y, z);
            json& e = arr[i];
            const int role = jint(j, "role", 0);
            if (l->kind != 1) {
                int v = jint(rec, "variant", l->full->variant);
                if (l->kind == 2 && role != 2 && v > 8) v = 4;   // a scene's raptor (9, 10) fights with the normal temper
                enemy_apply_look(L, e, *l, role != 2, v);
                // 14.12.2026 (S132): a fighter brings its start (ai: unaware / knows at once) from the room it was copied in
                if (role != 2 && jint(rec, "kind", -1) == l->kind && rec.count("ai") && rec["ai"].is_number() && !(jint(rec, "ai") & 0x80))
                    e["ai"] = jint(rec, "ai");
            }
            e["rotation"] = jint(rec, "rotation") & 4095;
            if (rec.count("hp") && rec["hp"].is_number()) e["hp"] = std::clamp(rec["hp"].get<int>(), 0, 65535);
        }
        if (i >= 0) {   // (review) what the editor reads of it every frame, read once here: what does not read is not pasted
            float px, py, pz;
            (void)placement_point(arr[i], items, px, py, pz);   // a roster dinosaur has no point of its own: false, not a throw
            (void)entry_title(L, arr[i], what);
            if (items) {
                int r[3];
                item_rot(L, arr, arr[i], r);
            } else (void)enemy_role(L, arr[i]);
            if (first) cut_raw_.clear();
        }
        return i;
    } catch (...) {
        if (arr.size() > n0) arr.erase(arr.begin() + (long)n0, arr.end());   // nothing half added
        if (back_i >= 0 && back_i < (int)arr.size() && paste_back_.is_object()) arr[back_i] = paste_back_;
        paste_back_ = nullptr;
        why = T("Not pasted: the clipboard does not read", "Не вставлено: буфер не читается");
        return -1;
    }
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): two or more picked - the count, Arrange, the fields all of them share (the value when
// it is the same for all, else empty with "mixed"; a value typed goes to every one of them)
void App::group_panel(Loaded& L, int what, const std::vector<int>& g) {
    RoomEdit& E = L.ed;
    const bool items = what == 1;
    json& arr = what == 1 ? E.items : what == 2 ? E.pieces : E.enemies;
    const char* rk = what == 2 ? "ry" : "rotation";
    std::vector<int> v;   // the ones with a place of their own
    for (int i : g) {
        float x, y, z;
        if (i >= 0 && i < (int)arr.size() && placement_point(arr[i], items, x, y, z)) v.push_back(i);
    }
    ImGui::SeparatorText(strfmt(T("%d picked", "Выбрано: %d"), (int)g.size()).c_str());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("Ctrl+click: add or take one. Esc: pick none", "Ctrl+щелчок: добавить или убрать. Esc: снять выбор"));
    ImGui::BeginDisabled(what == 2 && E.script_newer);
    arrange_items(what, false, edit_sel_ >= 0 && edit_sel_ < (int)arr.size() ? entry_title(L, arr[edit_sel_], what) : std::string());
    // 02.11.2026 (b2 fixes, finding 19): Duplicate and Delete of the group as one pick's panel has them (the view does them, as
    // their keys); Duplicate off says how many fit
    if (what != 2) {
        int nlive = 0, nq = 0;
        for (int i : v)
            if (!arr[i].value("removed", false)) { nlive++; nq += what == 0 && enemy_rec_queueable(arr[i]); }   // 14.12.2026 (S133): the queue
        std::string brief;
        const int fit = add_fit(L, what, nlive, &brief, nq);
        ImGui::SameLine();
        ImGui::BeginDisabled(fit < nlive || !nlive);
        if (ImGui::Button(T("Duplicate", "Дублировать"))) act_ask('D');
        ImGui::EndDisabled();
        if (fit < nlive && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", strfmt(T("Only %d of %d fit: %s", "Помещается %d из %d: %s"), fit, nlive, brief.c_str()).c_str());
        ImGui::SameLine();
        if (ImGui::Button(del_word(arr, g))) act_ask('X');
    } else {   // 10.11.2026 (S36): the pieces' Duplicate, Replace with, Delete
        ImGui::SameLine();
        piece_actions_row(L, g);
    }
    bool changed = false;
    // a field: get(i, value) false - not of that one; set(i, value); col - an axis's colour (as the one position field's)
    auto field = [&](const char* id, float w, const char* fmt, auto get, auto set, ImU32 col = 0) {
        bool same = true, any = false;
        float v0 = 0;
        for (int i : v) {
            float x;
            if (!get(i, x)) continue;
            if (!any) { v0 = x; any = true; }
            else if (fabsf(x - v0) > 0.0005f) same = false;
        }
        if (!any) return false;
        char buf[32] = "";
        if (same) snprintf(buf, sizeof buf, fmt, fabsf(v0) < 0.0005f ? 0.0f : v0);   // not "-0.00"
        ImGui::SetNextItemWidth(w);
        if (ImGui::InputTextWithHint(id, T("mixed", "разные"), buf, sizeof buf, ImGuiInputTextFlags_CharsDecimal)) {
            char* end = nullptr;
            const float x = strtof(buf, &end);
            if (end != buf) {
                for (int i : v) set(i, x);
                changed = true;
            }
        }
        if (col) ImGui::RenderColorComponentMarker(ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax()), col, ImGui::GetStyle().FrameRounding);
        if (!same && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("They differ: a value typed here goes to all of them", "Значения разные: введённое здесь получат все"));
        return true;
    };
    // 02.11.2026 (4.2 rest, b2b_wording, finding 13): record i's stored mm on axis k (0 X, 1 Y down, 2 Z) - now, and set to t
    auto axis_mm = [&](int i, int k, int& out) {
        float p[3];
        if (i < 0 || i >= (int)arr.size() || !placement_point(arr[i], items, p[0], p[1], p[2])) return false;
        out = (int)lroundf(p[k]);
        return true;
    };
    auto axis_set = [&](int i, int k, int t) {
        float p[3];
        if (i < 0 || i >= (int)arr.size() || !placement_point(arr[i], items, p[0], p[1], p[2]) || (int)lroundf(p[k]) == t) return false;
        bool ch;
        if (k == 1) ch = set_height(arr[i], items, (float)t);
        else {
            p[k] = (float)t;
            ch = move_entry(arr[i], items, p[0], p[1], p[2]);
        }
        if (ch && what == 2) pieces_sync(E.pieces, i);
        return ch;
    };
    bool placed = false;   // the place changed (typed or dragged): the step is a move
    const float w = 70;    // a field's width
    // 02.11.2026 (4.2 rest, b2b_wording, finding 13): a place field drags as one pick's position field (App::pos_field) - by the
    // view's step (snap_move_) every 4 px; on its grid when they share the value, else each by the same offset from where the
    // press found it (their spacing kept; the field shows the offset while dragged). The history records it once the mouse is up:
    // one drag, one step. A double click or Ctrl+click types a value for all of them
    auto place = [&](const char* id, int k, ImU32 col) {
        const char a = k == 0 ? 'x' : k == 1 ? 'y' : 'z';
        std::vector<std::pair<int, int>> now;   // (record, its stored mm)
        for (int i : v) {
            int s;
            if (axis_mm(i, k, s)) now.push_back({i, s});
        }
        if (now.empty()) return;
        bool same = true;
        for (auto& r : now) same = same && r.second == now[0].second;
        ImGui::PushID(id);
        const ImGuiID iid = ImGui::GetID("##v");
        const bool typing = ImGui::TempInputIsActive(iid);
        const int off = !typing && ImGui::GetActiveID() == iid && grp_drag_id_ == iid && !grp_drag_same_ ? grp_drag_off_ : 0;
        double m = off ? off / 1000.0 : pos_m(now[0].second, a);
        const bool dim = !same && !off && !typing;
        ImGui::SetNextItemColorMarker(col);
        ImGui::SetNextItemWidth(w);
        if (dim) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        const bool typed = ImGui::DragScalar("##v", ImGuiDataType_Double, &m, 0.0f, nullptr, nullptr, same ? "%g" : off ? "%+g" : T("mixed", "разные"),
                                             ImGuiSliderFlags_NoRoundToFormat);
        if (dim) ImGui::PopStyleColor();
        if (typed && !off) {
            const int t = pos_mm(m, a, -32768, 32767);
            for (auto& r : now) placed |= axis_set(r.first, k, t);
        }
        if (ImGui::IsItemActivated()) {
            grp_drag_id_ = iid;
            grp_drag_from_ = now;
            grp_drag_same_ = same;
            grp_drag_off_ = 0;
        }
        if (ImGui::IsItemActive() && grp_drag_id_ == iid && !ImGui::TempInputIsActive(iid) && ImGui::IsMouseDragging(ImGuiMouseButton_Left) &&
            !grp_drag_from_.empty()) {
            const int step = std::max(1, snap_move_);
            const int steps = (int)lroundf(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left).x / 4.0f);   // as pos_field (ui_pos.cpp kPx)
            if (grp_drag_same_) {
                const int d0 = a == 'y' ? -grp_drag_from_[0].second : grp_drag_from_[0].second;   // as shown: up positive
                const int d = steps ? (int)lroundf((float)(d0 + steps * step) / step) * step : d0;
                const int t = std::clamp(a == 'y' ? -d : d, -32768, 32767);
                for (auto& r : grp_drag_from_) placed |= axis_set(r.first, k, t);
            } else {
                grp_drag_off_ = steps * step;
                for (auto& r : grp_drag_from_) placed |= axis_set(r.first, k, std::clamp(a == 'y' ? r.second - grp_drag_off_ : r.second + grp_drag_off_, -32768, 32767));
            }
        }
        if (grp_probe_ > 0 && grp_probe_ < 100 && k < 2) {   // --group-drag-probe: where it was drawn
            const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
            grp_probe_rect_[k][0] = r0.x; grp_probe_rect_[k][1] = r0.y; grp_probe_rect_[k][2] = r1.x; grp_probe_rect_[k][3] = r1.y;
            grp_probe_rect_frame_ = frame_no;
        }
        if (ImGui::IsItemHovered() && !ImGui::IsItemActive()) {
            std::string tip = k == 0 ? "X" : k == 2 ? "Z" : T("Height, up is plus", "Высота, вверх - плюс");
            if (!same) tip += std::string("\n") + T("They differ: a drag moves all by the same, a value typed goes to all",
                                                    "Значения разные: тянуть - все сдвигаются на одно и то же, введённое получат все");
            tip += "\n" + strfmt(T("Drag: steps of %g m (the corner of the view). Double click: type", "Тянуть: шаг %g м (угол вида). Двойной щелчок: ввести"),
                                 std::max(1, snap_move_) / 1000.0);
            ImGui::SetTooltip("%s", tip.c_str());
        }
        ImGui::PopID();
    };
    auto turn_get = [&](int i, float& out) {
        if (!items && !arr[i].count(rk)) return false;
        int r[3] = {0, jint(arr[i], rk) & 4095, 0};
        if (items) item_rot(L, arr, arr[i], r);
        out = r[1] * 360.0f / 4096.0f;
        return true;
    };
    auto turn_set = [&](int i, float deg) {
        const int t = (int)lroundf(deg * 4096.0f / 360.0f) & 4095;
        if (items) {
            int r[3];
            item_rot(L, arr, arr[i], r);
            r[1] = t;
            item_rot_set(arr[i], r);
        } else if (arr[i].count(rk)) arr[i][rk] = t;
        if (what == 2) pieces_sync(E.pieces, i);
    };
    auto num_get = [&](const char* key) {
        return [&arr, key](int i, float& out) {
            if (!arr[i].count(key) || !arr[i][key].is_number()) return false;
            out = (float)arr[i][key].get<int>();
            return true;
        };
    };
    auto num_set = [&](const char* key, int lo, int hi) {
        return [&arr, key, lo, hi](int i, float x) { if (arr[i].count(key)) arr[i][key] = std::clamp((int)lroundf(x), lo, hi); };
    };
    // the place: X, height, Z (an item: X, Z and its floor level); 02.11.2026 (b2 fixes, finding 13): as one pick's position field
    // shows it - exact to the mm ("%g"), the axes' colours
    place("##gx", 0, IM_COL32(235, 70, 70, 255));
    ImGui::SameLine(0, 4);
    if (!items) {
        place("##gy", 1, IM_COL32(95, 215, 95, 255));
        ImGui::SameLine(0, 4);
    }
    place("##gz", 2, IM_COL32(80, 140, 255, 255));
    ImGui::SameLine();
    ImGui::TextUnformatted(items ? T("X, Z (m)", "X, Z (м)") : T("X, height, Z (m)", "X, высота, Z (м)"));
    ImGui::SetNextItemWidth(0);
    if (field("##gturn", w, "%.1f", turn_get, turn_set)) {
        ImGui::SameLine();
        ImGui::TextUnformatted(T("turn (°)", "поворот (°)"));
    }
    if (what == 0 && field("##ghp", w, "%.0f", num_get("hp"), num_set("hp", 0, 65535))) {
        ImGui::SameLine();
        ImGui::TextUnformatted(T("health (0: default)", "здоровье (0: обычное)"));
    }
    if (items) {
        if (field("##gfloor", w, "%.0f", num_get("floor"), num_set("floor", 0, 7))) {
            ImGui::SameLine();
            ImGui::TextUnformatted(T("floor", "этаж"));
        }
        if (field("##gcount", w, "%.0f", num_get("count"), num_set("count", 0, 999))) {
            ImGui::SameLine();
            ImGui::TextUnformatted(T("count", "количество"));
        }
        int id0 = -1;
        bool same = true;
        for (int i : g) {
            const int id = jint(arr[i], "item");
            if (id0 < 0) id0 = id;
            else if (id != id0) same = false;
        }
        ImGui::SetNextItemWidth(220);
        if (ImGui::BeginCombo(T("item", "предмет"), !same ? T("mixed", "разные") : id0 == 0xFF ? T("random", "случайный") : item_name(id0).c_str(), ImGuiComboFlags_HeightLargest)) {
            for (int k = 1; k < 0x70; k++) {
                const std::string n = item_name(k);
                if (n.empty() || n == "?") continue;
                if (ImGui::Selectable(strfmt("%3d  %s", k, n.c_str()).c_str(), same && k == id0)) {
                    for (int i : g) {
                        arr[i]["item"] = k;
                        if (arr[i].count("item_name")) arr[i]["item_name"] = n;
                    }
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        int hid = -1;   // 0 visible, 1 hidden, 2 mixed
        for (int i : g) {
            const int h = arr[i].value("hidden", std::string("00000000")) != "00000000" ? 1 : 0;
            hid = hid < 0 ? h : hid == h ? h : 2;
        }
        ImGui::SetNextItemWidth(120);
        if (ImGui::BeginCombo(T("shown", "видно"), hid == 2 ? T("mixed", "разные") : hid == 1 ? T("hidden", "спрятан") : T("visible", "виден"))) {
            for (int h = 0; h < 2; h++)
                if (ImGui::Selectable(h ? T("hidden", "спрятан") : T("visible", "виден"), hid == h) && hid != h) {
                    for (int i : g) arr[i]["hidden"] = h ? "00000001" : "00000000";
                    changed = true;
                }
            ImGui::EndCombo();
        }
    }
    ImGui::EndDisabled();
    ImGui::Separator();
    if (changed || placed) {
        (what == 2 ? E.dirty_pieces : items ? E.dirty_items : E.dirty_enemies) = true;
        // 02.11.2026 (b2b_wording, finding 13): the place typed or dragged - the step of the view's group move
        E.hist_next = placed ? group_step_name(what, (int)g.size(), "Move %s", "Сдвиг: %s") : group_step_name(what, (int)g.size(), "Change %s", "Правка: %s");
        if (what == 2) {
            pieces_write(E);
            room_mesh(L, true);
        }
        placement_refresh(L, what);
    }
}

// 02.11.2026 (4.2 rest, b2b_wording, finding 13): --group-drag-probe (checks) - the first three placed enemies of the --select room
// picked (--item enemies), the view's step 100 mm. X of the group panel dragged 40 px by ImGui's own mouse (grp_probe_feed; their X
// differ: each moves by the same offset, +1 m), then the height 20 px (one height for all: on the grid, +0.5 m up); after each
// drag the places and the new steps of the history (one each). Undone twice (the start again), redone twice. <shot>.grpdrag.txt
void App::grp_probe_tick() {
    if (grp_probe_ <= 0 || grp_probe_ >= 100) return;
    auto say = [&](const std::string& s) {
        grp_probe_log_ += s;
        write_text(u8path(shot_path + ".grpdrag.txt"), grp_probe_log_);
    };
    auto finish = [&]() { grp_probe_ = 98; grp_probe_at_ = frame_no; };   // the mouse away (grp_probe_feed), then the shot
    if (grp_probe_ == 98) {
        if (frame_no - grp_probe_at_ >= 3) grp_probe_ = 100;
        return;
    }
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    if (!L || !L->c.is_room || sel_.k != K_ENEMIES) {
        if (frame_no > shot_after) { say("not a room's enemies editor (--item enemies)\n"); finish(); }
        return;
    }
    ensure_edit(*L);
    RoomEdit& E = L->ed;
    using Place = std::array<int, 3>;
    static std::vector<int> g;
    static std::vector<Place> start, after1, after2;
    static size_t u0 = 0;
    auto places = [&]() {
        std::vector<Place> p;
        for (int i : g) {
            float x = 0, y = 0, z = 0;
            if (i < (int)E.enemies.size()) placement_point(E.enemies[i], false, x, y, z);
            p.push_back({(int)lroundf(x), (int)lroundf(y), (int)lroundf(z)});
        }
        return p;
    };
    auto show = [&](const char* when, const std::vector<Place>& p) {
        std::string t = strfmt("%s:", when);
        for (size_t k = 0; k < p.size(); k++) t += strfmt("  #%d (%d, %d, %d)", g[k], p[k][0], p[k][1], p[k][2]);
        say(t + strfmt("  [history: %d steps]\n", (int)E.undo.size()));
    };
    auto next = [&](int to) { grp_probe_ = to; grp_probe_at_ = frame_no; };
    const int f = frame_no - grp_probe_at_;
    switch (grp_probe_) {
    case 1: {
        if (frame_no < std::max(60, shot_after - 600)) return;
        g.clear();
        for (int i = 0; i < (int)E.enemies.size() && g.size() < 3; i++) {
            float x, y, z;
            if (!E.enemies[i].value("removed", false) && placement_point(E.enemies[i], false, x, y, z)) g.push_back(i);
        }
        if (g.size() < 3) { say("fewer than 3 placed enemies\n"); finish(); return; }
        edit_file_ = L->c.file;
        edit_items_ = 0;
        pick_set(g, g[0]);
        placement_refresh(*L, 0);
        snap_move_ = 100;
        start = places();
        say(strfmt("%s, enemies: 3 picked, the view's step %d mm; a drag: one step every 4 px\n", L->c.file->stem.c_str(), snap_move_));
        show("start (stored mm: x, y down, z)", start);
        next(2);
        return;
    }
    case 2: case 5:   // the panel drawn: a drag of X (2), of the height (5)
        if (grp_probe_rect_frame_ < frame_no - 2) {
            if (f > 90) { say("the place fields of the group panel were not drawn\n"); finish(); }
            return;
        }
        if (grp_probe_ == 5 && (f < 5 || ImGui::GetTime() - E.hist_t < 0.6)) return;   // not one step with the drag before (0.4 s)
        grp_probe_axis_ = grp_probe_ == 2 ? 0 : 1;
        grp_probe_dx_ = grp_probe_ == 2 ? 40.0f : 20.0f;
        u0 = E.undo.size();
        next(grp_probe_ + 1);
        return;
    case 3: case 6: {   // the drag (grp_probe_feed): pressed at f 2, moved by f 12, let go at f 14
        if (f < 24) return;
        const std::vector<Place> p = places(), was = grp_probe_ == 3 ? start : after1;
        const int k = grp_probe_axis_;
        std::string d;
        bool kept = p.size() == was.size();
        for (size_t j = 0; j < p.size() && j < was.size(); j++) {
            d += strfmt(j ? ", %+d" : "%+d", p[j][k] - was[j][k]);
            for (int c = 0; c < 3; c++)
                if (c != k && p[j][c] != was[j][c]) kept = false;
        }
        say(strfmt("drag of %s by %.0f px (%d steps of %d mm): stored %s changed by %s mm; the other axes kept: %s; new steps of the "
                   "history: %d (\"%s\")\n",
                   k == 0 ? "X" : "the height", grp_probe_dx_, (int)lroundf(grp_probe_dx_ / 4.0f), snap_move_, k == 0 ? "x" : "y (down)", d.c_str(),
                   kept ? "yes" : "NO", (int)(E.undo.size() - u0), E.undo.empty() ? "" : E.undo.back().what.c_str()));
        show("after", p);
        (grp_probe_ == 3 ? after1 : after2) = p;
        next(grp_probe_ == 3 ? 5 : 7);
        return;
    }
    case 7:
        hist_undo();
        next(8);
        return;
    case 8: case 9: case 10: case 11: {
        if (f < 3) return;
        const std::vector<Place> p = places();
        const std::vector<Place>& want = grp_probe_ == 8 ? after1 : grp_probe_ == 9 ? start : grp_probe_ == 10 ? after1 : after2;
        show(grp_probe_ == 8 ? "undone once" : grp_probe_ == 9 ? "undone twice" : grp_probe_ == 10 ? "redone once" : "redone twice", p);
        say(strfmt("  as %s: %s\n", grp_probe_ == 8 || grp_probe_ == 10 ? "after the first drag" : grp_probe_ == 9 ? "at the start" : "after the second drag",
                   p == want ? "yes" : "NO"));
        if (grp_probe_ == 8) hist_undo();
        else if (grp_probe_ == 9 || grp_probe_ == 10) hist_redo();
        if (grp_probe_ == 11) finish();
        else next(grp_probe_ + 1);
        return;
    }
    default: return;
    }
}

void App::grp_probe_feed() {
    if (grp_probe_ == 98) { ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX); return; }   // done: the mouse away, the shot clean
    if (grp_probe_ != 3 && grp_probe_ != 6) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - grp_probe_at_;
    const float* r = grp_probe_rect_[grp_probe_axis_];
    const float x = (r[0] + r[2]) * 0.5f, y = (r[1] + r[3]) * 0.5f;
    if (f == 1 || f == 2) io.AddMousePosEvent(x, y);
    if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (f >= 3 && f <= 12) io.AddMousePosEvent(x + grp_probe_dx_ * (f - 2) / 10.0f, y);
    if (f == 14) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
}

// 02.11.2026 (4.2.15): the items of Arrange (the view does them, arrange_req_); menu: inside a menu already, else its button;
// active - the title of the one picked last (02.11.2026 b2 fixes, finding 14: Face one way names whose turn it copies)
void App::arrange_items(int what, bool menu, const std::string& active) {
    if (!menu) {
        if (ImGui::Button(T("Arrange", "Выровнять"))) ImGui::OpenPopup("arrange");
        if (!ImGui::BeginPopup("arrange")) return;
    }
    auto item = [&](const char* label, const char* key, const char* tip, char c, bool on) {
        if (ImGui::MenuItem(label, key, false, on)) arrange_req_ = c;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tip);
    };
    item(T("Align X", "По X"), nullptr, T("Each at the X of the group's middle", "Каждый на X середины группы"), 'x', true);
    item(T("Align Z", "По Z"), nullptr, T("Each at the Z of the group's middle", "Каждый на Z середины группы"), 'z', true);
    item(T("Align height", "По высоте"), nullptr, T("Each at the height of the group's middle", "Каждый на высоте середины группы"), 'h', true);
    const std::string face = active.empty() ? std::string(T("Face one way", "В одну сторону")) : strfmt(T("Face as %s", "Как %s"), active.c_str());
    item(face.c_str(), nullptr, T("Each turned as the one picked last (its row is brighter)", "Каждый повёрнут как выбранный последним (его строка ярче)"), 'f', true);
    item(T("Spread evenly", "Расставить ровно"), nullptr, T("Evenly on the line between the two farthest apart", "Ровно на линии между двумя самыми дальними"), 's', true);
    item(T("Onto the floor", "На пол"), "End", what == 2 ? T("Not for pieces", "Не для кусков") : T("Each onto the game's floor under it", "Каждый на пол игры под ним"), 'g', what != 2);
    if (!menu) ImGui::EndPopup();
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): --multi-probe, the steps the view takes (the even ones; the odd ones are probe_feed's,
// the mouse and keys of ImGui): 0 three marks the view shows that a box takes alone; 2 what the box picked, a press on one of
// them to drag the group; 4 the places after, a press on the ring; 6 the places and turns after, Ctrl+Z; 8 after it, Ctrl+Z
// again; 10 after that - <shot>.multi.txt
void App::multi_probe_view(Loaded& L, int what, float img_x, float img_y) {
    if (!multi_probe_ || multi_probe_step_ >= 100 || multi_probe_step_ % 2) return;
    const int s = multi_probe_step_, f = frame_no - multi_probe_at_;
    if (s > 0 && f < 3) return;
    const bool items = what == 1;
    RoomEdit& E = L.ed;
    json& arr = what == 1 ? E.items : what == 2 ? E.pieces : E.enemies;
    const char* rk = what == 2 ? "ry" : "rotation";
    const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
    const float vw = r1.x - r0.x, vh = r1.y - r0.y;
    auto shown = [&](int i) {
        const json& e = arr[i];
        return !e.value("removed", false) && (what != 2 || (e.value("placed", false) && e.value("lead", i) == i && piece_in_state(E, i)));
    };
    auto rot = [&](int i) {
        if (!items) return arr[i].count(rk) ? jint(arr[i], rk) & 4095 : -1;
        int r[3];
        item_rot(L, arr, arr[i], r);
        return r[1];
    };
    auto say = [&](const std::string& t) {
        multi_probe_log_ += t;
        write_text(u8path(shot_path + ".multi.txt"), multi_probe_log_);
    };
    auto next = [&](int to) { multi_probe_step_ = to; multi_probe_at_ = frame_no; };
    using Pose = std::array<float, 4>;   // x, y, z, turn
    auto poses = [&]() {
        std::vector<Pose> p;
        for (int i : multi_probe_idx_) {
            Pose q = {0, 0, 0, -1};
            if (i < (int)arr.size()) placement_point(arr[i], items, q[0], q[1], q[2]);
            q[3] = i < (int)arr.size() ? (float)rot(i) : -1.0f;
            p.push_back(q);
        }
        return p;
    };
    auto show = [&](const char* when, const std::vector<Pose>& p) {
        std::string t = strfmt("%s:\n", when);
        for (size_t k = 0; k < p.size(); k++)
            t += strfmt("  #%d  x %.0f  y %.0f  z %.0f  turn %.0f\n", multi_probe_idx_[k], p[k][0], p[k][1], p[k][2], p[k][3]);
        say(t);
    };
    auto same = [](const std::vector<Pose>& a, const std::vector<Pose>& b) {
        if (a.size() != b.size()) return false;
        for (size_t k = 0; k < a.size(); k++)
            for (int c = 0; c < 4; c++)
                if (fabsf(a[k][c] - b[k][c]) > 0.5f) return false;
        return true;
    };
    auto mid = [](const std::vector<Pose>& p, float c[3]) {
        c[0] = c[1] = c[2] = 0;
        for (auto& q : p) for (int k = 0; k < 3; k++) c[k] += q[k] / p.size();
    };
    // the group's manipulator as viewport_edit draws it at c: the middle on the screen, the axes' tips, an axis' length (mm)
    auto gizmo_at = [&](const float c[3], float so[2], float tip[3][2], float& len) {
        if (!v3d_.project(c[0], c[1], c[2], so[0], so[1])) return false;
        len = manip_len_mm(v3d_, c);   // (S36) as manip_geo: across the view, not along X
        const float ax[3][3] = {{len, 0, 0}, {0, -len, 0}, {0, 0, len}};
        for (int k = 0; k < 3; k++)
            if (!v3d_.project(c[0] + ax[k][0], c[1] + ax[k][1], c[2] + ax[k][2], tip[k][0], tip[k][1])) return false;
        return true;
    };
    auto off_handles = [&](float sx, float sy, const float so[2], const float tip[3][2]) {
        if (fabsf(sx - so[0]) <= 14 && fabsf(sy - so[1]) <= 14) return false;
        for (int k = 0; k < 3; k++)
            if (seg_dist(sx, sy, so[0], so[1], tip[k][0], tip[k][1]) < 12) return false;
        return true;
    };
    static std::vector<Pose> before, moved, turned;
    static size_t count0 = 0;   // the records before Ctrl+D
    // a Shift+click (S19; Ctrl before) on record i: a point of its post clear of the manipulator of what is picked now (its square, axes, ring)
    auto click_on = [&](int i, int to) {
        float so[2] = {-1e9f, -1e9f}, tip[3][2] = {{-1e9f, -1e9f}, {-1e9f, -1e9f}, {-1e9f, -1e9f}}, len = 0, c[3] = {0, 0, 0};
        const std::vector<int> g = picks((int)arr.size());
        int n = 0;
        for (int k : g) {
            float x, y, z;
            if (placement_point(arr[k], items, x, y, z)) { c[0] += x; c[1] += y; c[2] += z; n++; }
        }
        if (n) {
            for (float& v : c) v /= n;
            if (!gizmo_at(c, so, tip, len)) len = 0;
        }
        auto off_ring = [&](float sx, float sy) {
            float px0 = 0, py0 = 0;
            bool has = false;
            for (int k = 0; len > 0 && k <= 48; k++) {
                const float a = k * 6.2831853f / 48;
                float px, py;
                if (!v3d_.project(c[0] + 0.8f * len * sinf(a), c[1], c[2] + 0.8f * len * cosf(a), px, py)) { has = false; continue; }
                if (has && seg_dist(sx, sy, px0, py0, px, py) < 10) return false;
                px0 = px; py0 = py; has = true;
            }
            return true;
        };
        for (float up : {0.0f, items ? 300.0f : 900.0f, items ? 600.0f : 1500.0f}) {
            float x, y, z, sx, sy;
            if (!placement_point(arr[i], items, x, y, z) || !v3d_.project(x, y - up, z, sx, sy)) continue;
            if (sx < 20 || sy < 20 || sx > vw - 100 || sy > vh - 50 || !off_handles(sx, sy, so, tip) || !off_ring(sx, sy)) continue;
            multi_probe_pts_[0] = multi_probe_pts_[2] = img_x + sx;
            multi_probe_pts_[1] = multi_probe_pts_[3] = img_y + sy;
            multi_probe_shift_ = true;   // 08.11.2026 (S19): a Shift+click (Display's); it was Ctrl
            multi_probe_ctrl_ = false;
            next(to);
            return;
        }
        say(strfmt("FAIL: no point of #%d clear of the manipulator\n", i));
        next(100);
    };
    if (s == 0) {
        if (frame_no < 60) return;
        struct M { int i; float sx, sy; };
        std::vector<M> all, on;
        for (int i = 0; i < (int)arr.size(); i++) {
            float x, y, z, sx, sy;
            if (!shown(i) || !placement_point(arr[i], items, x, y, z) || !v3d_.project(x, y, z, sx, sy)) continue;
            all.push_back({i, sx, sy});
            if (sx >= 30 && sy >= 30 && sx <= vw - 30 && sy <= vh - 30) on.push_back({i, sx, sy});
        }
        std::sort(on.begin(), on.end(), [](const M& a, const M& b) { return a.sx < b.sx; });
        for (size_t k = 0; k + 2 < on.size(); k++) {
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            for (size_t u = k; u < k + 3; u++) {
                x0 = std::min(x0, on[u].sx); x1 = std::max(x1, on[u].sx);
                y0 = std::min(y0, on[u].sy); y1 = std::max(y1, on[u].sy);
            }
            x0 = std::max(2.0f, x0 - 12); y0 = std::max(2.0f, y0 - 12);
            x1 = std::min(vw - 2, x1 + 12); y1 = std::min(vh - 2, y1 + 12);
            bool alone = true;
            for (const M& m : all)
                if (m.i != on[k].i && m.i != on[k + 1].i && m.i != on[k + 2].i && m.sx >= x0 && m.sx <= x1 && m.sy >= y0 && m.sy <= y1) alone = false;
            if (!alone) continue;
            multi_probe_idx_ = {on[k].i, on[k + 1].i, on[k + 2].i};
            std::sort(multi_probe_idx_.begin(), multi_probe_idx_.end());
            multi_probe_pts_[0] = img_x + x0; multi_probe_pts_[1] = img_y + y0;
            multi_probe_pts_[2] = img_x + x1; multi_probe_pts_[3] = img_y + y1;
            multi_probe_shift_ = false;
            multi_probe_ctrl_ = true;   // 08.11.2026 (S19): the box is Ctrl+drag (Display's); it was Shift
            say(strfmt("room %s, list %s, %d marks on screen\nbox (Ctrl+drag) from %.0f,%.0f to %.0f,%.0f (view px) around #%d #%d #%d\n",
                       L.c.file->stem.c_str(), what == 1 ? "items" : what == 2 ? "pieces" : "enemies", (int)all.size(), x0, y0, x1, y1,
                       multi_probe_idx_[0], multi_probe_idx_[1], multi_probe_idx_[2]));
            before = poses();
            show("before", before);
            next(1);
            return;
        }
        if (frame_no > 400) {
            say(strfmt("FAIL: no 3 marks a box takes alone (%d on screen)\n", (int)on.size()));
            next(100);
        }
        return;
    }
    if (s == 2) {
        std::vector<int> got = edit_group_;
        std::sort(got.begin(), got.end());
        std::string a, b;
        for (int i : got) a += strfmt(" #%d", i);
        for (int i : multi_probe_idx_) b += strfmt(" #%d", i);
        say(strfmt("box picked:%s (expected%s): %s; the panel: \"%s\"\n", a.c_str(), b.c_str(), got == multi_probe_idx_ ? "ok" : "MISMATCH",
                   strfmt(T("%d picked", "Выбрано: %d"), (int)got.size()).c_str()));
        if (got != multi_probe_idx_) { next(100); return; }
        float c[3], so[2], tip[3][2], len;
        mid(poses(), c);
        if (!gizmo_at(c, so, tip, len)) { say("FAIL: the manipulator is off the screen\n"); next(100); return; }
        for (int i : multi_probe_idx_)
            for (float up : {0.0f, items ? 300.0f : 900.0f, items ? 600.0f : what == 2 ? 900.0f : 1800.0f}) {
                float x, y, z, sx, sy;
                if (!placement_point(arr[i], items, x, y, z) || !v3d_.project(x, y - up, z, sx, sy)) continue;
                if (sx < 20 || sy < 20 || sx > vw - 100 || sy > vh - 50 || !off_handles(sx, sy, so, tip)) continue;
                multi_probe_pts_[0] = img_x + sx; multi_probe_pts_[1] = img_y + sy;
                multi_probe_pts_[2] = img_x + sx + 70; multi_probe_pts_[3] = img_y + sy + 25;
                multi_probe_shift_ = multi_probe_ctrl_ = false;
                say(strfmt("move: pressed on #%d (%.0f mm up its post) at %.0f,%.0f, dragged 70,25 px\n", i, up, sx, sy));
                next(3);
                return;
            }
        say("FAIL: no point of the group free of the handles\n");
        next(100);
        return;
    }
    if (s == 4) {
        moved = poses();
        show("after the move", moved);
        bool one = true;
        std::string t = "offsets (x, z; y):";
        for (size_t k = 0; k < moved.size(); k++) {
            const float dx = moved[k][0] - before[k][0], dz = moved[k][2] - before[k][2], dy = moved[k][1] - before[k][1];
            t += strfmt("  #%d %+.0f %+.0f; %+.0f", multi_probe_idx_[k], dx, dz, dy);
            if (fabsf(dx - (moved[0][0] - before[0][0])) > 0.5f || fabsf(dz - (moved[0][2] - before[0][2])) > 0.5f) one = false;
        }
        say(t + strfmt("\none offset for all: %s; turns kept: %s\n", one ? "yes" : "NO", [&] {
                for (size_t k = 0; k < moved.size(); k++) if (moved[k][3] != before[k][3]) return "NO";
                return "yes";
            }()));
        float c[3], so[2], tip[3][2], len;
        mid(moved, c);
        if (!gizmo_at(c, so, tip, len)) { say("FAIL: the manipulator is off the screen\n"); next(100); return; }
        const float rr = 0.8f * len, d40 = 40.0f * 3.14159265f / 180.0f;
        for (int k = 0; k < 24; k++) {
            const float a = k * 3.14159265f / 12.0f;
            float sx, sy, ex, ey;
            if (!v3d_.project(c[0] + rr * sinf(a), c[1], c[2] + rr * cosf(a), sx, sy) ||
                !v3d_.project(c[0] + rr * sinf(a + d40), c[1], c[2] + rr * cosf(a + d40), ex, ey)) continue;
            if (sx < 20 || sy < 20 || sx > vw - 20 || sy > vh - 20 || ex < 5 || ey < 5 || ex > vw - 5 || ey > vh - 5 || !off_handles(sx, sy, so, tip)) continue;
            multi_probe_pts_[0] = img_x + sx; multi_probe_pts_[1] = img_y + sy;
            multi_probe_pts_[2] = img_x + ex; multi_probe_pts_[3] = img_y + ey;
            say(strfmt("turn: the ring pressed at %.0f,%.0f (%.0f deg of it), dragged 40 deg on to %.0f,%.0f\n", sx, sy, k * 15.0f, ex, ey));
            next(5);
            return;
        }
        say("FAIL: no point of the ring free of the axes\n");
        next(100);
        return;
    }
    if (s == 6) {
        turned = poses();
        show("after the turn", turned);
        float c[3];
        mid(moved, c);
        std::string t = "turned (facing; its place about the middle; its distance to the middle before, after):";
        bool one = true, kept = true;
        int d0 = -1;
        for (size_t k = 0; k < turned.size(); k++) {
            const int df = turned[k][3] >= 0 ? (((int)turned[k][3] - (int)moved[k][3]) & 4095) : -1;
            const float a0 = atan2f(moved[k][0] - c[0], moved[k][2] - c[2]), a1 = atan2f(turned[k][0] - c[0], turned[k][2] - c[2]);
            const int dp = (int)lroundf((a1 - a0) * 4096.0f / 6.2831853f) & 4095;
            const float l0 = hypotf(moved[k][0] - c[0], moved[k][2] - c[2]), l1 = hypotf(turned[k][0] - c[0], turned[k][2] - c[2]);
            t += strfmt("\n  #%d  facing %+d, place %+d, distance %.0f -> %.0f", multi_probe_idx_[k], df, dp, l0, l1);
            if (d0 < 0 && df >= 0) d0 = df;
            if (df >= 0 && (df != d0 || abs(((dp - df + 2048) & 4095) - 2048) > 3)) one = false;
            if (fabsf(l0 - l1) > 2) kept = false;
        }
        say(t + strfmt("\none angle for all (facing and place): %s; distances kept: %s\n", one ? "yes" : "NO", kept ? "yes" : "NO"));
        next(7);
        return;
    }
    if (s == 8 || s == 10) {
        const std::vector<Pose> now = poses();
        show(s == 8 ? "after Ctrl+Z" : "after Ctrl+Z again", now);
        Loaded* hl = nullptr;
        bool tx = false;
        std::string redo;
        hist_top(true, hl, tx, &redo);
        say(strfmt("the editor said: \"%s\"; Redo now: \"%s\"; %s: %s\n", E.msg.c_str(), redo.c_str(),
                   s == 8 ? "back as after the move" : "back as before", same(now, s == 8 ? moved : before) ? "yes" : "NO"));
        if (s == 10) {
            std::string a;
            for (int i : picks((int)arr.size())) a += strfmt(" #%d", i);
            say(strfmt("picked now:%s\n", a.c_str()));
        }
        count0 = arr.size();
        next(s == 8 ? 9 : 11);
        return;
    }
    // 12: after Ctrl+D (the group duplicated: one step), 14: after Ctrl+Z, 16: after Ctrl+A, 18: after Esc
    auto picks_text = [&]() {
        std::string a;
        for (int i : picks((int)arr.size())) a += strfmt(" #%d", i);
        return a.empty() ? std::string(" none") : a;
    };
    Loaded* hl = nullptr;
    bool tx = false;
    std::string undo;
    hist_top(false, hl, tx, &undo);
    if (s == 12) {
        say(strfmt("after Ctrl+D: %d records (were %d), picked:%s; Undo now: \"%s\"\n", (int)arr.size(), (int)count0, picks_text().c_str(), undo.c_str()));
        next(13);
    } else if (s == 14) {
        say(strfmt("after Ctrl+Z: %d records, picked:%s; Undo now: \"%s\"\n", (int)arr.size(), picks_text().c_str(), undo.c_str()));
        next(15);
    } else if (s == 16) {
        int n = 0;
        for (int i = 0; i < (int)arr.size(); i++) n += shown(i);
        say(strfmt("after Ctrl+A: picked:%s (the view shows %d)\n", picks_text().c_str(), n));
        next(17);
    } else if (s == 18) {
        say(strfmt("after Esc: picked:%s\n", picks_text().c_str()));
        click_on(multi_probe_idx_[0], 19);
    } else if (s == 20) {   // 20, 22, 24: after a Shift+click (S19; Ctrl before) on the first, the second, the first again
        say(strfmt("after Shift+click on #%d: picked:%s\n", multi_probe_idx_[0], picks_text().c_str()));
        click_on(multi_probe_idx_[1], 21);
    } else if (s == 22) {
        say(strfmt("after Shift+click on #%d: picked:%s\n", multi_probe_idx_[1], picks_text().c_str()));
        click_on(multi_probe_idx_[0], 23);
    } else if (s == 24) {
        say(strfmt("after Shift+click on #%d again: picked:%s\n", multi_probe_idx_[0], picks_text().c_str()));
        pick_set(multi_probe_idx_, multi_probe_idx_.back());   // the three again (the box did it above), then Ctrl+C
        next(25);
    } else if (s == 26) {
        say(strfmt("after Ctrl+C: the clipboard (the Studio's own in checks) holds \"%s\", %d of them\n", clip_.value("title", std::string()).c_str(),
                   clip_.count("group") ? (int)clip_["group"].size() : 1));
        count0 = arr.size();
        next(27);
    } else if (s == 28) {
        const std::vector<int> got = picks((int)arr.size());
        std::string t = strfmt("after Ctrl+V (the mouse over the view): %d records (were %d), picked:%s; Undo now: \"%s\"\n", (int)arr.size(),
                               (int)count0, picks_text().c_str(), undo.c_str());
        bool kept = got.size() == multi_probe_idx_.size();
        for (size_t k = 1; kept && k < got.size(); k++) {   // each one as far from the first as the copied ones were
            float a[3], b[3], c[3], d[3];
            placement_point(arr[got[0]], items, a[0], a[1], a[2]);
            placement_point(arr[got[k]], items, b[0], b[1], b[2]);
            placement_point(arr[multi_probe_idx_[0]], items, c[0], c[1], c[2]);
            placement_point(arr[multi_probe_idx_[k]], items, d[0], d[1], d[2]);
            t += strfmt("  pasted #%d from the first %+.0f %+.0f, copied #%d %+.0f %+.0f\n", got[k], b[0] - a[0], b[2] - a[2], multi_probe_idx_[k],
                        d[0] - c[0], d[2] - c[2]);
            kept = kept && fabsf((b[0] - a[0]) - (d[0] - c[0])) < 1.5f && fabsf((b[2] - a[2]) - (d[2] - c[2])) < 1.5f;
        }
        say(t + strfmt("offsets kept: %s\n", kept ? "yes" : "NO"));
        next(29);
    } else if (s == 30) {
        say(strfmt("after Ctrl+Z: %d records; Arrange > Align X on the three\n", (int)arr.size()));
        pick_set(multi_probe_idx_, multi_probe_idx_.back());
        arrange_req_ = 'x';   // as the panel's or the menu's item (done below in this frame)
        next(32);
    } else if (s == 32) {
        std::string t = "after Align X:";
        for (int i : multi_probe_idx_) {
            float x, y, z;
            placement_point(arr[i], items, x, y, z);
            t += strfmt("  #%d x %.0f z %.0f", i, x, z);
        }
        say(t + strfmt("; Undo now: \"%s\"\n", undo.c_str()));
        next(33);
    } else if (s == 34) {
        const std::vector<Pose> now = poses();
        say(strfmt("after Ctrl+Z: back as before: %s\n", same(now, before) ? "yes" : "NO"));
        next(100);
    }
}

// 02.11.2026 (4.2.15, 4.2.19): the mouse and keys of --multi-probe and --history-probe as ImGui's own input (input_probe, before
// the frame; never the system's): a drag from multi_probe_pts_ 0,1 to 2,3 (S19: Ctrl held for the box, Shift for a click), Ctrl+Z; a click on the row
// of the History window
void App::probe_feed() {
    ImGuiIO& io = ImGui::GetIO();
    if (multi_probe_ && multi_probe_step_ < 100 && multi_probe_step_ % 2 == 1) {
        const int s = multi_probe_step_, f = frame_no - multi_probe_at_;
        if (s >= 7 && (s < 19 || s > 23)) {   // 7, 9, 13, 29, 33 Ctrl+Z; 11 Ctrl+D; 15 Ctrl+A; 17 Esc; 25 Ctrl+C; 27 Ctrl+V
            const ImGuiKey key = s == 11 ? ImGuiKey_D : s == 15 ? ImGuiKey_A : s == 17 ? ImGuiKey_Escape : s == 25 ? ImGuiKey_C : s == 27 ? ImGuiKey_V : ImGuiKey_Z;
            const bool ctrl = s != 17;
            if (f == 2 && ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
            if (f == 3) io.AddKeyEvent(key, true);
            if (f == 4) io.AddKeyEvent(key, false);
            if (f == 5 && ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
            if (f >= 12) { multi_probe_step_++; multi_probe_at_ = frame_no; }
        } else {
            const float* p = multi_probe_pts_;
            const float k = f <= 4 ? 0.0f : std::min(1.0f, (f - 4) / 10.0f);
            if (f >= 1 && f <= 20) io.AddMousePosEvent(p[0] + (p[2] - p[0]) * k, p[1] + (p[3] - p[1]) * k);
            if (f == 1 && multi_probe_shift_) io.AddKeyEvent(ImGuiMod_Shift, true);   // 19, 21, 23: Shift+clicks (S19)
            if (f == 1 && multi_probe_ctrl_) io.AddKeyEvent(ImGuiMod_Ctrl, true);   // the box (S19: Ctrl+drag)
            if (f == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
            if (f == 16) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
            if (f == 18 && multi_probe_shift_) io.AddKeyEvent(ImGuiMod_Shift, false);
            if (f == 18 && multi_probe_ctrl_) io.AddKeyEvent(ImGuiMod_Ctrl, false);
            if (f >= 22) { multi_probe_step_++; multi_probe_at_ = frame_no; }
        }
    }
    if (!history_probe_room_.empty() && history_probe_step_ == 5 && history_probe_xy_[0] >= 0) {
        const int f = frame_no - history_probe_at_;
        if (f >= 6 && f <= 14) io.AddMousePosEvent(history_probe_xy_[0], history_probe_xy_[1]);
        if (f == 8) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (f == 10) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (f >= 18) { history_probe_step_ = 6; history_probe_at_ = frame_no; }
    }
}

// 08.11.2026 (STUDIO plan item 23; S22a): a click (no drag) on the view of Enemies, Items or Placed pieces at (mx, my) view px: the
// model of an actor, an item (its model or box) or a placed piece there picked - in its own page when it is of another kind
// (room_pick); false - no model there
bool App::edit_model_click(Loaded& L, int what, float mx, float my) {
    RoomHit h;
    if (!edit_model_hit(L, mx, my, h.kind, h.idx)) return false;
    room_pick(L, what, h);
    return true;
}

// 06.10.2026 (игрок: «в самом вьюпорте перетаскивать предметы и спавнеры врагов, трансформить, добавлять»; «где оси координат
// у трансформа предмета»): у выбранной записи — манипулятор: оси X (красная), вверх (зелёная), Z (синяя) — тянуть вдоль оси;
// квадрат в центре или сама метка — по полу; кольцо (враги) — поворот, Shift — шагами по 11.25°. Щелчок по метке — выбрать;
// Ctrl+колесо или Q/E — поворот; Delete — убрать; правая кнопка по полу — добавить сюда.
bool App::viewport_edit(bool hovered, float img_x, float img_y) {
    Loaded* L = load(sel_.f);
    if (!L) return false;
    ensure_edit(*L);
    const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();   // картинка вида (последний элемент)
    const int what = sel_.k == K_ITEMS ? 1 : sel_.k == K_PIECES ? 2 : 0;
    const bool items = what == 1;
    RoomEdit& E = L->ed;
    if (what == 2) pieces_fresh(*L);
    json& arr = what == 1 ? E.items : what == 2 ? E.pieces : E.enemies;
    const char* rk = what == 2 ? "ry" : "rotation";            // turn about the vertical axis (4096 = 360)
    if (edit_file_ != L->c.file || edit_items_ != what) {   // another room or list - the pick starts over
        edit_file_ = L->c.file; edit_items_ = what; edit_sel_ = edit_drag_ = edit_hov_ = -1; manip_.reset();
        list_hov_ = copy_follow_ = add_on_ = -1;
        edit_group_.clear(); box_on_ = false; group_press_ = -1;   // 02.11.2026 (4.2.15)
    }
    if (edit_sel_ >= (int)arr.size()) { edit_sel_ = -1; manip_.reset(); }
    if (jump_what_ == what && jump_f_ == sel_.f) {   // 08.11.2026 (item 23): a pick of the Room tab or of a click on a model
        if (jump_idx_ >= 0 && jump_idx_ < (int)arr.size()) {
            pick_set({jump_idx_}, jump_idx_);
            edit_scroll_ = true;
            manip_.reset();
            placement_refresh(*L, what);
        }
        jump_what_ = -1;
    }
    if (!room_probe_.empty() && room_probe_n_ >= 0) room_probe(*L, what);   // --room-probe <dir> (checks)
    if (!obj_probe_.empty() && obj_probe_n_ > 0 && what == 2 && sel_.k == K_PIECES) obj_probe(*L);   // 11.11.2026 (S38d): --obj-probe - its copy picked here
    group_check((int)arr.size());   // 02.11.2026 (4.2.15): an undo, a delete - the group as it stays valid
    if (what == 0) foreign_probe(*L);   // 01.11.2026 (4.2.14): --foreign-probe
    ImGuiIO& io = ImGui::GetIO();
    const float mx = io.MousePos.x - img_x, my = io.MousePos.y - img_y;
    bool changed = false, took = false;
    auto shown = [&](int i) {
        const json& e = arr[i];
        return !e.value("removed", false) && (what != 2 || (e.value("placed", false) && e.value("lead", i) == i && piece_in_state(L->ed, i)));
    };
    // ближайшая метка под пикселем (до 18 пикселей): ноги, середина и верх стойки; -1 - нет
    auto pick_at = [&](float px, float py) {
        int best = -1;
        float bd = 18.0f * 18.0f;
        for (int i = 0; i < (int)arr.size(); i++) {
            float x, y, z;
            if (!shown(i) || !placement_point(arr[i], items, x, y, z)) continue;
            for (float up : {0.0f, items ? 300.0f : 900.0f, items ? 600.0f : what == 2 ? 900.0f : 1800.0f}) {
                float sx, sy;
                if (!v3d_.project(x, y - up, z, sx, sy)) continue;
                const float d = (sx - px) * (sx - px) + (sy - py) * (sy - py);
                if (d < bd) { bd = d; best = i; }
            }
        }
        return best;
    };
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): the picks of the group the view shows with a place (a roster dinosaur has none of
    // its own), their middle
    auto live_picks = [&]() {
        std::vector<int> g;
        for (int i : picks((int)arr.size())) {
            float x, y, z;
            if (shown(i) && placement_point(arr[i], items, x, y, z)) g.push_back(i);
        }
        return g;
    };
    auto group_mid = [&](const std::vector<int>& g, float& cx, float& cy, float& cz) {
        cx = cy = cz = 0;
        int n = 0;
        for (int i : g) {
            float x, y, z;
            if (!placement_point(arr[i], items, x, y, z)) continue;
            cx += x; cy += y; cz += z;
            n++;
        }
        if (!n) return false;
        cx /= n; cy /= n; cz /= n;
        return true;
    };
    multi_probe_view(*L, what, img_x, img_y);   // 02.11.2026 (4.2.15): --multi-probe
    auto append_probe = [&](const std::string& rep) {
        Bytes was;
        read_file(u8path(shot_path + ".edit.txt"), was);
        write_text(u8path(shot_path + ".edit.txt"), std::string(was.begin(), was.end()) + rep);
    };
    // проверка без человека (--edit-probe): на 6-м кадре метка 0 → экран → пол (ошибка в мм), затем перетаскивание той же
    // формулой, что у мыши, в экранную точку метки +1000 мм по x; отчёт — <снимок>.edit.txt
    if (edit_probe_) {
        static int frame = 0, added_at = -1;
        if (++frame == 6) {
            std::string rep;
            for (int i = 0; i < (int)arr.size(); i++) {
                float x, y, z, sx, sy, gx, gz, tx, ty;
                if (arr[i].value("removed", false) || (what == 2 && (!arr[i].value("placed", false) || arr[i].value("lead", i) != i)) ||
                    !placement_point(arr[i], items, x, y, z)) continue;
                if (!v3d_.project(x, y, z, sx, sy) || !v3d_.ground(sx, sy, y, gx, gz)) { rep += strfmt("entry %d: not on screen\n", i); continue; }
                rep += strfmt("entry %d at %.0f %.0f %.0f -> screen %.1f %.1f -> floor %.1f %.1f (error %.2f mm)\n", i, x, y, z, sx, sy, gx, gz,
                              sqrtf((gx - x) * (gx - x) + (gz - z) * (gz - z)));
                if (v3d_.project(x + 1000, y, z, tx, ty) && v3d_.ground(tx, ty, y, gx, gz)) {
                    const int dx = (int)lroundf(gx / 10.0f) * 10 - (int)lroundf(x), dz = (int)lroundf(gz / 10.0f) * 10 - (int)lroundf(z);
                    if (items) for (auto& v : arr[i]["zone"]) { v[0] = v[0].get<int>() + dx; v[1] = v[1].get<int>() + dz; }
                    else { arr[i]["x"] = arr[i]["x"].get<int>() + dx; arr[i]["z"] = arr[i]["z"].get<int>() + dz; }
                    float nx, ny, nz;
                    placement_point(arr[i], items, nx, ny, nz);
                    rep += strfmt("dragged to screen %.1f %.1f -> now at %.0f %.0f %.0f (moved %d %d)\n", tx, ty, nx, ny, nz, dx, dz);
                    edit_sel_ = i; edit_scroll_ = true; changed = true;
                }
                break;
            }
            write_text(u8path(shot_path + ".edit.txt"), rep);
        }
        // 01.11.2026: undo / redo of that move (ui_history.cpp) - back where it was, then moved again; the * of Save to mods
        if (frame == 12 || frame == 18) {
            const bool undo = frame == 12;
            if (undo) edit_undo(*L);
            else edit_redo(*L);
            std::string rep = strfmt("%s: steps %d back, %d forward, unsaved %d", undo ? "undo" : "redo", (int)E.undo.size(), (int)E.redo.size(),
                                     (int)(what == 1 ? E.dirty_items : what == 2 ? E.dirty_pieces : E.dirty_enemies));
            float x, y, z;
            if (edit_sel_ >= 0 && edit_sel_ < (int)arr.size() && placement_point(arr[edit_sel_], items, x, y, z))
                rep += strfmt(", entry %d at %.0f %.0f %.0f", edit_sel_, x, y, z);
            append_probe(rep + "\n");
        }
        // 01.11.2026: anything of the game at the floor under the view's middle (the calls of the menu), then F, Ctrl+D, End
        if (frame >= 24 && added_at < 0 && what != 2 && (what == 1 || lib_.ready.load() || frame > 900) &&
            (flags_ready_.load() || frame > 900)) {   // the kinds: the catalog; the flags: a new one gets its own
            added_at = frame;
            float cx = (r1.x - r0.x) / 2, cy = (r1.y - r0.y) / 2;
            const FloorRec* big = nullptr;   // aimed at the middle of the room's biggest floor (the view's middle may look past it)
            for (const auto& row : L->c.room.coll.floors)
                for (const FloorRec& f : row)
                    if (!big || (int64_t)f.sx * f.sz > (int64_t)big->sx * big->sz) big = &f;
            if (big) v3d_.project(big->x + big->sx * 0.5f, (big->h[0] + big->h[3]) * 0.5f, big->z + big->sz * 0.5f, cx, cy);
            float o[3], d[3], p[3] = {0, 0, 0};
            const bool on = v3d_.ray(cx, cy, o, d) && floor_hit(L->c.room, o, d, p);
            if (!on) v3d_.ground(cx, cy, 0, p[0], p[2]);
            std::string rep = strfmt("add point %.0f %.0f %.0f (%s)\n", p[0], p[1], p[2], on ? "the game's floor" : "the plane y 0");
            int i = -1;
            if (what == 0) {
                const std::vector<EnemyLook> looks = enemy_looks();
                const EnemyLook* pick = nullptr;
                for (auto& l : looks)
                    if (l.kind == 2 && l.full->actor == "raptor" && (!pick || l.full->nmot > pick->full->nmot)) pick = &l;
                if (!pick && !looks.empty()) pick = &looks[0];
                if (pick) i = add_any_enemy(*L, *pick, p[0], p[1], p[2]);
                rep += strfmt("kinds of the game: %d; added %s -> entry %d\n", (int)looks.size(), pick ? pick->name.c_str() : "nothing", i);
            } else {
                const int src = item_template(arr, -1, flags_ready_.load() && core_item_.is_object());
                int id = 1;
                while (src >= 0 && id < 0x6F && (item_name(id).empty() || id == jint(arr[src], "item"))) id++;
                i = add_any_item(*L, src, id, p[0], p[1], p[2]);
                rep += strfmt("template entry %d; added item %d (%s) -> entry %d\n", src, id, item_name(id).c_str(), i);
            }
            if (i >= 0) {
                rep += "  " + arr[i].dump() + "\n";
                edit_sel_ = i; edit_scroll_ = true; changed = true;
                float x, y, z;
                placement_point(arr[i], items, x, y, z);
                v3d_.focus(x, y - (items ? 300.0f : 900.0f), z, items ? 2500.0f : 4500.0f);
                view_cam_ = -1;
            }
            append_probe(rep);
        }
        if (added_at >= 0 && frame == added_at + 3 && what != 2 && edit_sel_ >= 0) {
            std::string rep;
            float x, y, z, sx, sy;
            placement_point(arr[edit_sel_], items, x, y, z);
            if (v3d_.project(x, y - (items ? 300.0f : 900.0f), z, sx, sy))
                rep += strfmt("F: the entry at screen %.1f %.1f, the view's middle %.1f %.1f\n", sx, sy, (r1.x - r0.x) / 2, (r1.y - r0.y) / 2);
            const int n0 = (int)arr.size();
            if (add_copy(arr, edit_sel_, items, x + 600, z)) {
                make_new(arr.back(), items);
                rep += strfmt("Ctrl+D: entries %d -> %d, the copy %s\n", n0, (int)arr.size(), arr.back().dump().c_str());
                edit_sel_ = (int)arr.size() - 1; changed = true;
            }
            json& e = arr[edit_sel_];
            float fy, x2, y2, z2;
            placement_point(e, items, x, y, z);
            set_height(e, items, y - 700);
            placement_point(e, items, x2, y2, z2);
            if (floor_at(L->c.room, x2, z2, y2, fy)) {
                set_height(e, items, fy);
                placement_point(e, items, x2, y2, z2);
                rep += strfmt("End: lifted to %.0f, the floor at %.0f, now at %.0f\n", y - 700, fy, y2);
            } else rep += "End: no floor of the game under it\n";
            changed = true;
            append_probe(rep);
        }
        // 01.11.2026: Ctrl+C of the picked one, then Paste of the view's menu 600 mm beside it (the clipboard of the checks is the
        // Studio's own, clip_put)
        static int clip_n0 = 0;
        if (added_at >= 0 && what != 2 && edit_sel_ >= 0 && frame == added_at + 6) act_ask('C');
        if (added_at >= 0 && what != 2 && edit_sel_ >= 0 && frame == added_at + 7) {
            float x, y, z;
            if (placement_point(arr[edit_sel_], items, x, y, z)) { add_at_[0] = x + 600; add_at_[1] = y; add_at_[2] = z; }
            add_floor_ = false;
            clip_n0 = (int)arr.size();
            act_ask('P');
        }
        auto undo_name = [&]() {
            Loaded* hr = nullptr;
            bool tx = false;
            std::string w;
            hist_top(false, hr, tx, &w);
            return w;
        };
        if (added_at >= 0 && what != 2 && frame == added_at + 8)
            append_probe(strfmt("clipboard: %s; paste: entries %d -> %d, %s; Undo: %s\n  %s\n", clip_.dump().c_str(), clip_n0, (int)arr.size(),
                                E.msg.c_str(), undo_name().c_str(), arr.back().dump().c_str()));
        // the same as from another room (the kind from the game's catalog, the item from a record of this room), then Cut of it
        // (the name of the step Undo shows) and Esc
        if (added_at >= 0 && what != 2 && edit_sel_ >= 0 && frame == added_at + 9) {
            float x, y, z;
            if (placement_point(arr[edit_sel_], items, x, y, z)) { add_at_[0] = x + 600; add_at_[1] = y; add_at_[2] = z; }
            clip_["room"] = "ST000";
            clip_n0 = (int)arr.size();
            act_ask('P');
        }
        if (added_at >= 0 && what != 2 && frame == added_at + 10) {
            append_probe(strfmt("paste from another room: entries %d -> %d, %s\n  %s\n", clip_n0, (int)arr.size(), E.msg.c_str(), arr.back().dump().c_str()));
            clip_n0 = (int)arr.size();
            act_ask('U');
        }
        if (added_at >= 0 && what != 2 && frame == added_at + 11) {
            append_probe(strfmt("cut: entries %d -> %d, %s; Undo: %s\n", clip_n0, (int)arr.size(), E.msg.c_str(), undo_name().c_str()));
            edit_sel_ = 0;
            act_ask('N');
        }
        if (added_at >= 0 && what != 2 && frame == added_at + 12) append_probe(strfmt("Esc: picked %d\n", edit_sel_));
        if (added_at >= 0 && what != 2 && frame == added_at + 13) { clip_n0 = (int)arr.size(); act_ask('V'); }
        if (added_at >= 0 && what != 2 && (frame == added_at + 14 || frame == added_at + 15)) {
            float x = 0, y = 0, z = 0, cx = 0, cy = 0, cz = 0;
            placement_point(arr.back(), items, x, y, z);
            if (clip_.is_object() && clip_.count("rec")) placement_point(clip_["rec"], items, cx, cy, cz);
            append_probe(strfmt("paste after the cut: entries %d -> %d, %s; %.0f mm from the cut one\n", clip_n0, (int)arr.size(),
                                E.msg.c_str(), sqrtf((x - cx) * (x - cx) + (z - cz) * (z - cz))));
            clip_n0 = (int)arr.size();
            if (frame == added_at + 14) act_ask('V');
        }
        // (review) Cut of a record of the game and its paste (it comes back as it was), then a clipboard edited by hand (a number
        // of the room's records as text)
        static int game_i = -1;
        static std::string game_rec;
        if (added_at >= 0 && what != 2 && frame == added_at + 16) {
            game_i = -1;
            for (int k = 0; k < (int)arr.size() && game_i < 0; k++)
                if (!arr[k].count("copy_of") && !arr[k].value("removed", false) && arr[k].count("offset")) game_i = k;
            if (game_i >= 0) {
                game_rec = arr[game_i].dump();
                edit_sel_ = game_i;
                clip_n0 = (int)arr.size();
                act_ask('U');
            } else append_probe("cut of the game's: no record of the game here\n");
        }
        if (added_at >= 0 && what != 2 && game_i >= 0 && frame == added_at + 17) {
            append_probe(strfmt("cut of the game's: entries %d -> %d, removed %d, %s\n", clip_n0, (int)arr.size(),
                                game_i < (int)arr.size() && arr[game_i].value("removed", false) ? 1 : 0, E.msg.c_str()));
            act_ask('V');
        }
        if (added_at >= 0 && what != 2 && game_i >= 0 && frame == added_at + 18) {
            const std::string now = game_i < (int)arr.size() ? arr[game_i].dump() : std::string();
            append_probe(strfmt("its paste: entries %d -> %d, %s; back as it was: %s\n", clip_n0, (int)arr.size(), E.msg.c_str(),
                                now == game_rec ? "yes" : ("no: " + now).c_str()));
            if (clip_.is_object() && clip_.count("rec") && game_i < (int)arr.size())
                for (auto it = arr[game_i].begin(); it != arr[game_i].end(); ++it)
                    if (it.value().is_number()) { clip_["rec"][it.key()] = "text"; break; }
            clip_n0 = (int)arr.size();
            act_ask('V');
        }
        if (added_at >= 0 && what != 2 && game_i >= 0 && frame == added_at + 19)
            append_probe(strfmt("a clipboard edited by hand: entries %d -> %d, %s\n", clip_n0, (int)arr.size(), E.msg.c_str()));
    }
    // ---- 02.11.2026 (item 23, S1.1): the picked one's move / turn tool (manip.h; gizmo_ here until then): the arrows X (red), up
    // (green), Z (blue) along themselves, the square at its own height, the mark itself along the game's floor, the ring turns
    // (Shift: 11.25 degrees when the turn step is free)
    // 06.10.2026: items turn too - about the vertical axis here (the panel has all three); it starts from what the game shows
    bool can_turn = edit_sel_ >= 0 && (items || arr[edit_sel_].count(rk));
    if (!edit_group_.empty()) {   // 02.11.2026 (4.2.15): a group turns when one of it does
        can_turn = false;
        for (int i : live_picks()) can_turn = can_turn || items || arr[i].count(rk);
    }
    auto rot_of = [&](int i) {    // 02.11.2026 (4.2.15): the turn of record i as cur_rot
        if (!items) return jint(arr[i], rk) & 4095;
        int r[3];
        item_rot(*L, arr, arr[i], r);
        return r[1];
    };
    auto cur_rot = [&]() {
        if (!items) return jint(arr[edit_sel_], rk) & 4095;   // 01.11.2026 (review): not a number - 0, not a throw
        int r[3];
        item_rot(*L, arr, arr[edit_sel_], r);
        return r[1];
    };
    auto set_rot = [&](json& e, int v) {
        if (!items) { e[rk] = v & 4095; return; }
        int r[3];
        item_rot(*L, arr, e, r);
        r[1] = v & 4095;
        item_rot_set(e, r);
    };
    // 01.11.2026 (review): Alt + drag turns the view (as in 3D tools), the editor leaves it; a newer Studio's script.txt keeps
    // the pieces as they are
    const bool ro = what == 2 && E.script_newer;
    // the pick as the tool sees it now (it may change in the frame): where it sits (a group: its middle), whether and from what
    // it turns; false - nothing picked. No place (a roster dinosaur): no handles, Q / E still turn it
    auto edit_spec = [&](ManipSpec& s) {
        s = ManipSpec();
        if (edit_sel_ < 0 || edit_sel_ >= (int)arr.size()) return false;
        std::vector<int> live;
        bool turns = items || arr[edit_sel_].count(rk) > 0;
        if (!edit_group_.empty()) {   // 02.11.2026 (4.2.15): the group's tool at its middle; it turns when one of it does
            live = live_picks();
            s.pivot = group_mid(live, s.at[0], s.at[1], s.at[2]);
            turns = false;
            for (int i : live) turns = turns || items || arr[i].count(rk) > 0;
        } else
            s.pivot = !arr[edit_sel_].value("removed", false) && (what != 2 || arr[edit_sel_].value("placed", false)) &&
                      placement_point(arr[edit_sel_], items, s.at[0], s.at[1], s.at[2]);
        for (int k = 0; k < 3; k++) s.spin[k] = s.at[k];
        s.turn = turns ? cur_rot() : -1;
        s.stands = what != 2;                                 // the mark along the game's floor (a piece: at its height)
        s.y_grid = items ? 425 : 0;                           // 01.11.2026 (review): an item stands on a floor level (425 mm each)
        s.y_stick = what == 0 && live.size() < 2 ? 200 : 0;   // an enemy alone sticks to a floor of the game within 200 mm
        s.read_only = ro;
        s.r_centre = 8, s.r_axes = 8, s.r_ring = 7;            // hover (px): the square each way, the arrows, the ring - as before S1.1
        s.prio_centre = 30, s.prio_axes = 40, s.prio_ring = 50;   // tested in this order: the square, the nearest arrow, the ring
        return true;
    };
    ManipEnv env = manip_env(hovered, img_x, img_y);
    env.room = &L->c.room;
    ManipSpec spec;
    const bool have = edit_spec(spec);
    if (!have) manip_.reset();
    if (!manip_.busy()) {   // the starts are a drag's only
        manip_starts_.clear();
        manip_back_ = nullptr;
        manip_back_script_.clear();
        manip_back_src_.clear();
    }
    // 01.11.2026 (review): Ctrl+D's copy follows the mouse along the game's floor (on the step's grid) until a click puts it;
    // Esc or a right click - no copy (the one it was made from picked again)
    std::string tip_text;
    bool follow_end = false;
    if (copy_follow_ >= 0 && (copy_follow_ >= (int)arr.size() || copy_follow_ != edit_sel_ || what == 2)) copy_follow_ = -1;   // undone, another pick
    // a press on a handle is the tool's, unless a copy follows the mouse, the pieces are a newer Studio's or Alt turns the view
    const ManipOut mo = have ? manip_.frame(env, spec, copy_follow_ < 0 && !ro && !io.KeyAlt) : ManipOut();
    const int mh = manip_.hot();   // as the probes number it (gizmo_ until S1.1): 1..3 an arrow, 4 the square, 5 the ring
    int hot = mh == MH_CENTRE ? 4 : (mh >= MH_X && mh <= MH_Z) || mh == MH_RING ? mh : 0;
    if (manip_) {   // 02.11.2026 (item 23, S1.0): --manip-probe reads them
        const ManipGeo g = have ? manip_.geo() : ManipGeo();
        std::vector<ImVec2> ring;
        for (size_t k = 0; k + 1 < g.ring.size(); k += 2) ring.push_back(ImVec2(g.ring[k], g.ring[k + 1]));
        manip_seen_edit(hovered, img_x, img_y, r0, r1, hot, g.ok, g.so, g.tip, ring, g.len_mm, can_turn, can_turn && edit_sel_ >= 0 ? cur_rot() : -1);
    }
    if (copy_follow_ >= 0) { manip_.no_hot(); hot = 0; }   // the copy follows the mouse: no handle lit
    // 02.11.2026 (4.2.15): the group as the tool moved it from where each one was (manip_group) written; turning - each one's
    // own turn too
    auto group_write = [&](const std::vector<ManipMember>& now, bool turning) {
        bool ch = false;
        for (const ManipMember& m : now) {
            if (m.id < 0 || m.id >= (int)arr.size()) continue;
            json& e = arr[m.id];
            if (move_entry(e, items, m.at[0], m.at[1], m.at[2])) ch = true;
            if (turning && m.turn >= 0 && rot_of(m.id) != m.turn) { set_rot(e, m.turn); ch = true; }
        }
        return ch;
    };
    auto group_starts = [&]() {   // each one of the group where it is now: its place and turn (-1: it does not turn)
        std::vector<ManipMember> st;
        for (int i : live_picks()) {
            ManipMember m;
            m.id = i;
            placement_point(arr[i], items, m.at[0], m.at[1], m.at[2]);
            m.turn = items || arr[i].count(rk) ? rot_of(i) : -1;
            st.push_back(m);
        }
        return st;
    };
    auto group_step = [&](const char* en, const char* ru, int n) { return group_step_name(what, n, en, ru); };   // 02.11.2026 (4.2.15)
    // 02.11.2026 (item 23, S1.1, F2): one record's step named after it as its list titles it ("Move Raptor #1"; a piece by its
    // lead); "" - the history names it
    auto own_step = [&](bool turn) {
        if (edit_sel_ < 0 || edit_sel_ >= (int)arr.size()) return std::string();
        const std::vector<std::string> t = entry_titles(*L, arr, what);
        const int i = what == 2 ? arr[edit_sel_].value("lead", edit_sel_) : edit_sel_;
        if (i < 0 || i >= (int)t.size() || t[i].empty()) return std::string();
        return std::string(turn ? T("Turn ", "Поворот: ") : T("Move ", "Сдвиг: ")) + t[i];
    };
    // поворот врага и предмета: Ctrl+колесо (1/64 круга) или Q/E (1/16) - the tool's MP_TURN (manip.h: the keys' gate F1, the
    // turn step of the corner when it has one, the first turn onto its grid); 02.11.2026 (4.2.15): a group about its middle by
    // the step, each its own turn too
    if (mo.phase == MP_TURN && edit_sel_ >= 0 && edit_sel_ < (int)arr.size()) {
        if (!edit_group_.empty()) {
            const std::vector<ManipMember> st = group_starts();
            float spin[3];
            if (group_mid(live_picks(), spin[0], spin[1], spin[2])) {
                std::vector<ManipMember> now;
                manip_group(mo, spin, st, 0, &L->c.room, now);
                if (group_write(now, true)) {
                    changed = true;
                    E.hist_next = group_step("Turn %s", "Поворот: %s", (int)st.size());
                }
            }
            turn_tip_ = strfmt("%+.2f°", mo.dturn * 360.0f / 4096);
        } else {
            const int from = cur_rot();
            set_rot(arr[edit_sel_], mo.turn);
            turn_tip_ = drag_turn_text(cur_rot(), from);
            changed = true;
            const std::string n = own_step(true);   // F2; s1_fix (E1): not while a copy follows the mouse (its step keeps "Paste ...")
            if (!n.empty() && copy_follow_ < 0) E.hist_next = n;
        }
        turn_tip_t_ = ImGui::GetTime();
    }
    // s1_fix (S1C-1): Q / E or Ctrl+wheel while one record is held by its arrows, square or mark - it turns, as before S1.1;
    // Esc or a right press puts the turn back too (the list as before it)
    if (mo.key_turn >= 0 && edit_group_.empty() && edit_sel_ >= 0 && edit_sel_ < (int)arr.size()) {
        if (!manip_back_.is_array()) {
            manip_back_ = arr;
            if (what == 2) { manip_back_script_ = E.script; manip_back_src_ = E.pieces_src; }
        }
        const int from = cur_rot();
        set_rot(arr[edit_sel_], mo.key_turn);
        turn_tip_ = drag_turn_text(cur_rot(), from);
        turn_tip_t_ = ImGui::GetTime();
        changed = true;
    }
    if (copy_follow_ >= 0) {
        hot = 0;
        json& e = arr[copy_follow_];
        float cx, cy, cz, o[3], d[3], p[3], gx, gzz, fy;
        if (hovered && !io.KeyAlt && placement_point(e, items, cx, cy, cz)) {
            if (v3d_.ray(mx, my, o, d) && floor_hit(L->c.room, o, d, p)) {
                p[0] = snap_to(p[0], snap_move_);
                p[2] = snap_to(p[2], snap_move_);
                if (floor_at(L->c.room, p[0], p[2], p[1], fy)) p[1] = fy;   // the floor at the place on the step's grid
                if (move_entry(e, items, p[0], p[1], p[2])) changed = true;
            } else if (v3d_.ground(mx, my, cy, gx, gzz) && move_entry(e, items, snap_to(gx, snap_move_), cy, snap_to(gzz, snap_move_)))
                changed = true;
            tip_text = T("Click: put it here. Esc: cancel", "Щелчок: поставить. Esc: отмена");
        }
        if ((ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !io.WantTextInput) ||
            (hovered && !fly_used_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16)) {
            if (follow_back_.is_object()) arr[copy_follow_] = follow_back_;   // (review) a record of the game the cut's paste brought back
            else arr.erase(arr.begin() + copy_follow_);
            if (!follow_back_.is_null()) cut_raw_ = clip_raw_;                 // the cut's paste is to come still
            follow_back_ = nullptr;
            E.hist_next.clear();   // the room as it was: a paste's name would go to the next change
            E.msg.clear();         // (review) and no "Pasted" over the view
            edit_sel_ = copy_src_ >= 0 && copy_src_ < (int)arr.size() ? copy_src_ : -1;
            edit_scroll_ = true;
            copy_follow_ = -1;
            follow_end = changed = true;
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {   // put here; a click elsewhere leaves it where it is
            copy_follow_ = -1;
            follow_end = true;
            took = took || hovered;
        }
    }
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): Ctrl+click (or a Shift+click let go where pressed) - the mark added to the picks
    // or taken from them; 08.11.2026 (S19, Display's scheme): a Shift press on a mark let go unmoved, a Ctrl box let go where pressed
    auto toggle = [&](int i) {
        std::vector<int> g = picks((int)arr.size());
        auto it = std::find(g.begin(), g.end(), i);
        int act = i;
        if (it == g.end()) g.push_back(i);
        else {
            g.erase(it);
            act = i != edit_sel_ ? edit_sel_ : g.empty() ? -1 : g.back();
        }
        pick_set(g, act);
        edit_scroll_ = edit_sel_ >= 0;
        manip_.reset();
        placement_refresh(*L, what);
    };
    if (!follow_end && hovered && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        geo_press_ = false;
        group_press_ = -1;
        shift_press_ = -1;
        if (manip_.busy()) took = true;   // a handle of the tool pressed (frame above)
        else if (io.KeyCtrl) {   // 08.11.2026 (S19, D5: one scheme, as Display): Ctrl - a box from here (Shift as it is let go: added;
                                 // let go where pressed - the mark there in or out of the picks); 02.11.2026 (4.2.15): Shift drew it
            box_on_ = true; box_add_ = false; box_from_[0] = mx; box_from_[1] = my;
            took = true;
        } else {
            // метка под мышью - выбрать и тянуть по полу; 08.11.2026 (S19): with Shift - let go unmoved: it in or out of the picks
            // (Display's Shift+click), dragged: up / down from the start (Shift in a drag, as in every view)
            int best = pick_at(mx, my);
            // 08.11.2026 (S22e): a press again on the spot of the last click, on a mark - the one that click took (a drag moves it;
            // let go unmoved - room_cycle takes the next thing there)
            if (best >= 0 && cyc_.again && cyc_.at >= 0 && cyc_.at < (int)cyc_.hits.size() && cyc_.hits[cyc_.at].kind == what)
                best = cyc_.hits[cyc_.at].idx;
            if (best >= 0 && io.KeyShift) { shift_press_ = best; shift_prev_ = picks((int)arr.size()); shift_prev_sel_ = edit_sel_; }
            if (best >= 0) {
                // 02.11.2026 (4.2.15): a mark of the group - the group dragged by it (let go unmoved - it alone picked)
                const bool in_group = !ro && !edit_group_.empty() && std::find(edit_group_.begin(), edit_group_.end(), best) != edit_group_.end();
                if (in_group) group_press_ = best;
                else pick_set({best}, best);
                edit_sel_ = best;
                edit_scroll_ = true;
                ManipSpec ps;
                if (!ro && edit_spec(ps) && ps.pivot) {
                    if (in_group) placement_point(arr[best], items, ps.at[0], ps.at[1], ps.at[2]);   // the drag keeps its foot under the mouse
                    manip_.grab(env, ps, MH_BODY);
                }
                placement_refresh(*L, what);
                took = true;
            } else geo_press_ = true;   // 01.11.2026 (4.2.10): no mark - let go there, the geometry picks (a drag turns the view)
        }
    }
    // 02.11.2026 (4.2.15): the box - let go: every mark the view shows with its foot inside picked (08.11.2026, S19: drawn with
    // Ctrl, Shift as it is let go - added to the picks; it was Shift, Ctrl added); let go where pressed - the mark there in or out
    // of the picks; Esc - no box
    bool box_esc = false;
    if (box_on_) {
        took = true;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) { box_on_ = false; box_esc = true; }
        else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            box_on_ = false;
            const float x0 = std::min(box_from_[0], mx), x1 = std::max(box_from_[0], mx), y0 = std::min(box_from_[1], my), y1 = std::max(box_from_[1], my);
            if (x1 - x0 < 4 && y1 - y0 < 4) {
                int i = pick_at(mx, my);
                if (i < 0 && what == 2) i = geo_piece(*L, mx, my);
                if (i >= 0) toggle(i);
            } else {
                std::vector<int> g = box_add_ || io.KeyShift ? picks((int)arr.size()) : std::vector<int>();   // S19: Shift - added
                const int was = g.empty() ? -1 : edit_sel_;
                int first = -1;
                for (int i = 0; i < (int)arr.size(); i++) {
                    float x, y, z, sx, sy;
                    if (!shown(i) || !placement_point(arr[i], items, x, y, z) || !v3d_.project(x, y, z, sx, sy)) continue;
                    if (sx < x0 || sx > x1 || sy < y0 || sy > y1 || std::find(g.begin(), g.end(), i) != g.end()) continue;
                    g.push_back(i);
                    if (first < 0) first = i;
                }
                pick_set(g, was >= 0 ? was : first);
                edit_scroll_ = edit_sel_ >= 0;
                manip_.reset();
                placement_refresh(*L, what);
            }
        }
    }
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.10): a click on a piece's geometry picks it (the nearest the view shows), a click on
    // nothing of a piece (the floor, a wall) picks none
    // 08.11.2026 (item 23): a click on the model of an enemy or an item picks it too - in its own sheet when it is of another kind
    if (geo_press_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        geo_press_ = false;
        if (hovered && !follow_end && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 16) {
            if (io.KeyShift) {   // 08.11.2026 (S19): Shift+click - a piece's geometry in or out of the picks; nothing there - they stay
                const int i = what == 2 ? geo_piece(*L, mx, my) : -1;
                if (i >= 0) toggle(i);
            } else if (!cyc_.again) {   // 08.11.2026 (S22a, PLAN_43): whatever of the room is there - picked (another kind: its
                                        // page); nothing - Placed pieces pick none, as before (S22e: a click again - room_cycle's)
                RoomHit rh;
                if (room_hit(*L, what, mx, my, rh)) room_pick(*L, what, rh);
                else if (what == 2 && (edit_sel_ >= 0 || !edit_group_.empty())) {
                    pick_set({}, -1);
                    placement_refresh(*L, what);
                }
            }
        }
    }
    // 08.11.2026 (S19): a Shift press on a mark let go unmoved - that mark in or out of the picks as they were before the press (the
    // press picked it to drag it); moved - the drag (up / down with Shift) keeps what the press picked
    if (shift_press_ >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const int i = shift_press_;
        shift_press_ = -1;
        if (!follow_end && io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < 9 && i < (int)arr.size()) {
            pick_set(shift_prev_, shift_prev_sel_);
            toggle(i);
            group_press_ = -1;   // not "it alone" below
        }
    }
    // 01.11.2026: the step of the view's corner (snap_move_ mm: the dragged coordinates to its grid; snap_turn_: the turn to its
    // multiples, Shift - 11.25 degrees when free); the mark goes along the game's floor under the mouse and takes its height (an
    // enemy's feet, an item's floor level); the square, a piece or no floor there - the plane of the start's height.
    // 02.11.2026 (item 23, S1.1): the tool computes it from the press and the mouse (manip.h), here it is written; Esc or a
    // right press in the drag puts it all back, no step (F5)
    if (manip_.holds()) took = true;
    if (mo.phase == MP_BEGIN) {   // the drag starts: the group and the list as they are now
        manip_starts_.clear();
        if (!edit_group_.empty()) manip_starts_ = group_starts();
        if (!manip_back_.is_array()) {   // s1_fix: a turn by the keys before the 3 px took the list already
            manip_back_ = arr;
            if (what == 2) { manip_back_script_ = E.script; manip_back_src_ = E.pieces_src; }
        }
    }
    const bool group_drag = manip_starts_.size() >= 2;   // 02.11.2026 (4.2.15): one offset or one turn for all of the group
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.moved && edit_sel_ >= 0 && edit_sel_ < (int)arr.size()) {
        json& e = arr[edit_sel_];
        if (group_drag) {   // lift as one dragged alone: the up arrow - up by it, the floor - each onto the floor near its height
            const bool turning = mo.handle == MH_RING;
            std::vector<ManipMember> now;
            manip_group(mo, mo.at0, manip_starts_, mo.axis == 1 || mo.lifted ? 2 : mo.on_floor ? 1 : 0, &L->c.room, now);
            if (group_write(now, turning)) changed = true;
            tip_text = turning ? strfmt("%+.2f°", mo.dturn * 360.0f / 4096) : drag_move_text(mo.d[0], -mo.d[1], mo.d[2], mo.axis);
        } else if (mo.handle == MH_RING) {
            if (mo.turn != cur_rot()) { set_rot(e, mo.turn); changed = true; }
            tip_text = drag_turn_text(cur_rot(), mo.turn0);
        } else {
            if (move_entry(e, items, mo.at[0], mo.at[1], mo.at[2])) changed = true;
            float cx, cy, cz;
            if (placement_point(e, items, cx, cy, cz)) tip_text = drag_move_text(cx - mo.at0[0], mo.at0[1] - cy, cz - mo.at0[2], mo.axis);
        }
    }
    if (mo.phase == MP_END && group_drag) {   // 02.11.2026 (4.2.15): a group let go - its step named for all of it
        bool moved_any = false, turned = false;
        for (const ManipMember& s : manip_starts_) {
            float x, y, z;
            if (s.id < 0 || s.id >= (int)arr.size() || !placement_point(arr[s.id], items, x, y, z)) continue;
            moved_any = moved_any || lroundf(x) != lroundf(s.at[0]) || lroundf(y) != lroundf(s.at[1]) || lroundf(z) != lroundf(s.at[2]);
            turned = turned || (s.turn >= 0 && rot_of(s.id) != s.turn);
        }
        if (turned) E.hist_next = group_step("Turn %s", "Поворот: %s", (int)manip_starts_.size());
        else if (moved_any) E.hist_next = group_step("Move %s", "Сдвиг: %s", (int)manip_starts_.size());
    } else if (mo.phase == MP_END) {   // F2: one record's step named after it
        const std::string n = own_step(mo.handle == MH_RING);
        if (!n.empty()) E.hist_next = n;
    }
    if (mo.phase == MP_CLICK && group_press_ >= 0 && group_press_ < (int)arr.size()) {   // one of the group let go unmoved - it alone
        pick_set({group_press_}, group_press_);
        placement_refresh(*L, what);
    }
    if (mo.phase == MP_CANCEL) {   // F5: as at the drag's start (a press that did not move changed nothing), no step
        if (manip_back_.is_array()) {
            arr = manip_back_;
            if (what == 2) {
                E.script = manip_back_script_;
                E.pieces_src = manip_back_src_;
                room_mesh(*L, true);
            }
            placement_refresh(*L, what);
        }
        if (pieces_due_ == L->c.file) pieces_due_ = nullptr;   // s1_fix (E4): the script text as it was, nothing to write
        E.hist_next.clear();
    }
    if (mo.phase == MP_END || mo.phase == MP_CLICK || mo.phase == MP_CANCEL) {
        group_press_ = -1;
        manip_starts_.clear();
        manip_back_ = nullptr;
        manip_back_script_.clear();
        manip_back_src_.clear();
    }
    // 01.11.2026 (review): the keys work over the panel too (panel_hov_); an action of the menu on a mark (act_req_) as its key;
    // 02.11.2026 (S1.1, F1): Delete, F, End by the tool's gate (env.keys: no menu open, no Ctrl, not flying)
    const bool keys = (hovered || panel_hov_) && !io.WantTextInput;
    // (review: "copy in one room, pick another in the tree, Ctrl+V - nothing"): Ctrl+C / X / V / D wherever the mouse is while
    // the editor is shown, as Ctrl+Z (no field typed in, no menu); where a paste goes the mouse still says
    const bool chords = !io.WantTextInput && !ImGui::IsAnyItemActive() && !popup_was_ && !manip_.holds() && editor_keys();   // (item 21 review) not behind Cheats
    // 08.11.2026 (S22d): what another page's menu or the Room tab's "+" asked of this page - done as this page's menu does it (a
    // paste at its point, Pick all: as their actions)
    if (room_add_due(*L, sel_.k)) {
        RoomAdd a = room_add_;
        room_add_ = RoomAdd();
        room_add_mid(*L, a);
        for (int k = 0; k < 3; k++) add_at_[k] = a.at[k];
        add_floor_ = a.floor;
        if (a.what < 0) act_req_ = a.act;
        else if (a.what == what && what != 2) {
            const bool disc_box = flags_ready_.load() && core_item_.is_object();
            const int i = what == 0 ? add_any_enemy(*L, a.look, a.at[0], a.at[1], a.at[2])
                                    : add_any_item(*L, item_template(arr, edit_sel_, disc_box), a.id, a.at[0], a.at[1], a.at[2]);
            if (i >= 0) {
                pick_set({i}, i);
                edit_scroll_ = true;
                changed = true;
                auto& recent = add_recent_[items ? 1 : 0];   // as the menu's own picks: first of its Recent
                const std::string k = items ? strfmt("i:%d", a.id)
                                            : strfmt("e:%d:%llx:%llx", a.look.kind, (unsigned long long)a.look.key, (unsigned long long)a.look.look);
                recent.erase(std::remove(recent.begin(), recent.end(), k), recent.end());
                recent.insert(recent.begin(), k);
                if (recent.size() > 6) recent.resize(6);
                if (a.follow) {   // the "+": it follows the mouse until a click puts it (Esc - none), as a copy of Ctrl+D
                    copy_follow_ = i;
                    copy_src_ = -1;
                    follow_back_ = nullptr;
                }
            } else E.msg = "Not added: no item record to copy";
        }
    }
    const char act = act_req_;
    act_req_ = 0;
    // Delete - убрать (новую - удалить совсем); 01.11.2026: Cut too; (review) a removed one stays as it is (Restore brings it back)
    auto del_pick = [&]() {
        if (arr[edit_sel_].count("copy_of")) arr.erase(arr.begin() + edit_sel_);
        else arr[edit_sel_]["removed"] = true;
        edit_sel_ = edit_drag_ = -1;
        manip_.reset();
        changed = true;
    };
    // 02.11.2026 (4.2.15): Delete and Cut of a group - each of it (a new one deleted, one of the game removed); the step's name
    auto del_group = [&]() {
        std::vector<int> g = picks((int)arr.size());
        // 02.11.2026 (b2 fixes, finding 3): a removed one of the picks stays as it is (not counted in the step's name)
        g.erase(std::remove_if(g.begin(), g.end(), [&](int i) { return arr[i].value("removed", false); }), g.end());
        bool game = true;
        for (int i : g) game = game && !arr[i].count("copy_of");
        const std::string name = game ? group_step("Remove %s", "Удаление из игры: %s", (int)g.size()) : group_step("Delete %s", "Удаление: %s", (int)g.size());
        std::sort(g.rbegin(), g.rend());
        for (int i : g) {
            if (arr[i].count("copy_of")) arr.erase(arr.begin() + i);
            else arr[i]["removed"] = true;
        }
        pick_set({}, -1);
        edit_drag_ = -1;
        manip_.reset();
        changed = true;
        return name;
    };
    if (what != 2 && edit_sel_ >= 0 && !arr[edit_sel_].value("removed", false) && ((env.keys && ImGui::IsKeyPressed(ImGuiKey_Delete)) || act == 'X')) {
        if (!edit_group_.empty()) E.hist_next = del_group();
        else del_pick();
    }
    if (what == 2 && edit_sel_ >= 0 && ((env.keys && ImGui::IsKeyPressed(ImGuiKey_Delete)) || act == 'X'))   // 10.11.2026 (S36)
        piece_del(*L, picks((int)arr.size()));
    // 02.11.2026 (4.2.15): Ctrl+A - every one the view shows picked
    if ((chords && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A)) || act == 'A') {   // 'A': Edit > Pick all
        std::vector<int> g;
        for (int i = 0; i < (int)arr.size(); i++)
            if (shown(i)) g.push_back(i);
        pick_set(g, edit_sel_ >= 0 && std::find(g.begin(), g.end(), edit_sel_) != g.end() ? edit_sel_ : g.empty() ? -1 : g.back());
        manip_.reset();
        placement_refresh(*L, what);
    }
    // 01.11.2026 (player: "the standard commands of any editor"): Esc - pick none (not the Esc that closed a menu, nor a copy's)
    if (edit_sel_ >= 0 && copy_follow_ < 0 && !follow_end && !manip_.holds() && mo.phase != MP_CANCEL && !box_esc &&
        ((keys && !popup_was_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) || act == 'N')) {
        pick_set({}, -1);   // 02.11.2026 (4.2.15): the group too
        placement_refresh(*L, what);
    }
    // Ctrl+C / Ctrl+X: the picked one onto the clipboard (Cut: and away); Ctrl+V: the clipboard's at the mouse in the view (it
    // follows the mouse until a click puts it), else beside the copied one, else at the view's middle; 'P' - at the point of
    // the view's menu
    char ca = act;
    if (!ca && chords && what != 2) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) ca = 'C';
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X)) ca = 'U';
        else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) ca = 'V';
    }
    // 02.11.2026 (b2 fixes, finding 3): the removed ones of a group are not copied nor cut (a paste would bring them back)
    std::vector<int> clip_g;
    if (what != 2 && (ca == 'C' || ca == 'U') && edit_sel_ >= 0 && !edit_group_.empty())
        for (int i : picks((int)arr.size()))
            if (shown(i)) clip_g.push_back(i);
    if (what != 2 && (ca == 'C' || ca == 'U') && edit_sel_ >= 0 && !edit_group_.empty() && !clip_g.empty()) {
        // 02.11.2026 (4.2.15): a group onto the clipboard - each one as a copy of one is (its record, look, role), the first one's
        // fields at the top too (an older Studio pastes that one)
        const std::vector<int>& g = clip_g;
        json grp = json::array();
        for (int i : g) {
            const json& e = arr[i];
            json m = {{"what", items ? "item" : "enemy"}, {"room", L->c.file->stem}, {"rec", e}};
            m["rec"].erase("removed");
            uint64_t key = 0, look = 0;
            int nmot = 0;
            if (!items && lib_.ready.load() && enemy_record_look(*L, e, key, look, nmot))
                m["look"] = {{"kind", jint(e, "kind")}, {"key", strfmt("%016llX", (unsigned long long)key)}, {"look", strfmt("%016llX", (unsigned long long)look)}};
            if (!items) m["role"] = enemy_role(*L, e);
            if (ca == 'U') m["cut"] = true;
            grp.push_back(m);
        }
        json j = grp[0];
        j["group"] = grp;
        const std::string t = clip_put(j, group_word(what, (int)g.size()));
        paste_raw_.clear();
        cut_raw_.clear();
        if (ca == 'C') E.msg = T("Copied: ", "Скопировано: ") + t;
        else {
            cut_raw_ = clip_raw_;          // its first paste brings them back (clip_paste, each one)
            E.msg = T("Cut: ", "Вырезано: ") + t;
            del_group();
            E.hist_next = T("Cut ", "Вырезание: ") + t;   // 02.11.2026 (b2b fixes): a noun in Russian
        }
        E.msg_seen.clear();
    } else if (what != 2 && (ca == 'C' || ca == 'U') && edit_sel_ >= 0 && edit_group_.empty()) {
        const json& e = arr[edit_sel_];
        const bool gone = e.value("removed", false);   // (review) a removed record of the game: Cut copies it (it is away already)
        json j = {{"what", items ? "item" : "enemy"}, {"room", L->c.file->stem}, {"rec", e}};
        j["rec"].erase("removed");
        uint64_t key = 0, look = 0;
        int nmot = 0;
        if (!items && lib_.ready.load() && enemy_record_look(*L, e, key, look, nmot))
            j["look"] = {{"kind", jint(e, "kind")}, {"key", strfmt("%016llX", (unsigned long long)key)}, {"look", strfmt("%016llX", (unsigned long long)look)}};
        if (!items) j["role"] = enemy_role(*L, e);
        if (ca == 'U' && !gone) j["cut"] = true;   // (review) its first paste beside goes back to its place
        const std::string t = clip_put(j, entry_title(*L, e, what));
        paste_raw_.clear();                // the pastes beside count from it
        cut_raw_.clear();
        if (ca == 'C' || gone) E.msg = T("Copied: ", "Скопировано: ") + t;
        else {
            cut_raw_ = clip_raw_;          // (review) its first paste brings it back (clip_paste)
            E.msg = T("Cut: ", "Вырезано: ") + t;
            E.hist_next = T("Cut ", "Вырезание: ") + t;   // 02.11.2026 (b2b fixes): a noun in Russian
            del_pick();
        }
        E.msg_seen.clear();   // the same words again show again (Ctrl+C twice)
    }
    if (what != 2 && (ca == 'V' || ca == 'P')) {
        float p[3] = {0, 0, 0}, o[3], d[3];
        bool on_floor = false, follow = false, grid = true, step_on = false;
        if (ca == 'P') {
            for (int k = 0; k < 3; k++) p[k] = add_at_[k];
            on_floor = add_floor_;
        } else if (!act && ImGui::IsMouseHoveringRect(r0, r1)) {
            on_floor = v3d_.ray(mx, my, o, d) && floor_hit(L->c.room, o, d, p);
            if (!on_floor) v3d_.ground(mx, my, 0, p[0], p[2]);
            follow = true;
        } else {
            // (review: "three pastes stood on one spot", "Cut and Paste moved it 600 mm"): each paste of the same copy 600 mm
            // further from the copied one (a cut one comes back to its place first); of another room - from the view's middle
            const json& cj = clip_get();
            if (paste_raw_ != clip_raw_ || paste_file_ != L->c.file) { paste_raw_ = clip_raw_; paste_file_ = L->c.file; paste_n_ = 0; }
            bool beside = false, cut = false;
            try {
                float rx, ry, rz;
                cut = cj.is_object() && cj.value("cut", false);
                if (cj.is_object() && cj.value("room", std::string()) == L->c.file->stem && cj.count("rec") &&
                    placement_point(cj["rec"], items, rx, ry, rz)) {
                    p[0] = rx; p[1] = ry; p[2] = rz;
                    beside = true;
                    grid = false;   // to the millimetre from it
                }
            } catch (...) {
            }
            if (!beside) {
                const float cx = (r1.x - r0.x) / 2, cy = (r1.y - r0.y) / 2;
                on_floor = v3d_.ray(cx, cy, o, d) && floor_hit(L->c.room, o, d, p);
                if (!on_floor) v3d_.ground(cx, cy, 0, p[0], p[2]);
            }
            p[0] += 600.0f * (paste_n_ + (beside && !cut ? 1 : 0));
            step_on = true;
        }
        if (grid) {
            p[0] = snap_to(p[0], snap_move_);
            p[2] = snap_to(p[2], snap_move_);
        }
        float fy;
        if (on_floor && floor_at(L->c.room, p[0], p[2], p[1], fy)) p[1] = fy;   // the floor at the place on the step's grid
        std::string why;
        const int prev = edit_sel_;
        const json& gj = clip_get();
        const int gn = gj.is_object() && gj.count("group") && gj["group"].is_array() && gj.value("what", std::string()) == (items ? "item" : "enemy")
                           ? (int)gj["group"].size() : 0;
        if (gn >= 2) {
            // 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): a group - each one as far from the others as it was (at the mouse or the menu's
            // point: their middle there; beside: the first one's place moved), the limits for all of it first; one not pasted -
            // none (each one through clip_paste: a cut one's first paste brings it back)
            const json full = gj;   // clip_ is each one in turn below
            const std::string raw = clip_raw_;
            std::string brief;
            const int fit = add_fit(*L, what, gn, &brief, what == 0 ? enemy_clip_queueable(gj) : 0);   // 14.12.2026 (S133): the queue
            if (fit < gn) say_no(E, strfmt(T("Not pasted: %d of %d fit. ", "Не вставлено: влезает %d из %d. "), fit, gn) + brief);
            else {
                const bool here = full.value("room", std::string()) == L->c.file->stem;
                std::vector<std::array<float, 3>> pts;
                std::vector<char> has;
                for (const json& m : full["group"]) {
                    float x = 0, y = 0, z = 0;
                    bool ok = false;
                    try { ok = m.is_object() && m.count("rec") && m["rec"].is_object() && placement_point(m["rec"], items, x, y, z); } catch (...) {}
                    pts.push_back({x, y, z});
                    has.push_back(ok);
                }
                float ax = 0, ay = 0, az = 0;
                int n = 0;
                if (ca != 'P' && !follow && here && has[0]) { ax = pts[0][0]; ay = pts[0][1]; az = pts[0][2]; n = 1; }
                else
                    for (size_t k = 0; k < pts.size(); k++)
                        if (has[k]) { ax += pts[k][0]; ay += pts[k][1]; az += pts[k][2]; n++; }
                if (n) { ax /= n; ay /= n; az /= n; }
                const json before = arr;
                const bool first_cut = here && !cut_raw_.empty() && cut_raw_ == raw;
                std::vector<int> got;
                for (size_t k = 0; k < full["group"].size(); k++) {
                    json m = full["group"][k];
                    if (!m.is_object()) { why = T("Not pasted: the clipboard does not read", "Не вставлено: буфер не читается"); break; }
                    for (const char* key : {"room", "disc", "app", "title", "dcme_clipboard"})
                        if (full.count(key)) m[key] = full[key];
                    float tx = p[0], ty = p[1], tz = p[2];
                    if (has[k]) { tx += pts[k][0] - ax; ty += pts[k][1] - ay; tz += pts[k][2] - az; }
                    bool fl = false;
                    float fy2;
                    if (on_floor && floor_at(L->c.room, tx, tz, ty, fy2)) { ty = fy2; fl = true; }
                    clip_ = m;
                    clip_raw_ = raw;
                    clip_frame_ = frame_no;   // clip_get gives this one in this frame
                    if (first_cut) cut_raw_ = raw;
                    const int i = clip_paste(*L, what, tx, ty, tz, fl, why);
                    if (i < 0) break;
                    got.push_back(i);
                }
                clip_ = full;
                clip_raw_ = raw;
                clip_frame_ = frame_no;
                paste_back_ = nullptr;
                if (got.size() != full["group"].size()) {
                    arr = before;
                    if (first_cut) cut_raw_ = raw;   // the cut's paste is to come still
                    say_no(E, why);
                } else {
                    if (first_cut) cut_raw_.clear();
                    if (step_on) paste_n_++;
                    pick_set(got, got.back());
                    edit_scroll_ = true;
                    changed = true;
                    const std::string t = full.value("title", std::string());
                    E.msg = T("Pasted: ", "Вставлено: ") + t;
                    E.hist_next = T("Paste ", "Вставка: ") + t;   // 02.11.2026 (b2b fixes): a noun in Russian
                }
            }
            E.msg_seen.clear();
        } else if (const int i = clip_paste(*L, what, p[0], p[1], p[2], on_floor, why); i >= 0) {
            if (follow) { copy_follow_ = i; copy_src_ = prev; follow_back_ = paste_back_; }
            if (step_on) paste_n_++;
            edit_sel_ = i; edit_scroll_ = true; changed = true;
            const std::string t = clip_get().value("title", std::string());
            E.msg = T("Pasted: ", "Вставлено: ") + t;
            E.hist_next = T("Paste ", "Вставка: ") + t;   // 02.11.2026 (b2b fixes): a noun in Russian
        } else say_no(E, why);
        E.msg_seen.clear();
    }
    // 01.11.2026: F - look at the picked one (nothing picked - the whole room, view_3d); Ctrl+D - a copy beside it; End - onto
    // the game's floor under it (the walkable floor of the collision, the one nearest to its height)
    // 02.11.2026 (S1.1, F1): no F while the right button flies the view (nor the view's own F of the whole room)
    if (edit_sel_ >= 0 && keys && (fly_hold_ || qe_block_) && ImGui::IsKeyPressed(ImGuiKey_F, false)) focus_done_ = true;
    if (edit_sel_ >= 0 && !edit_group_.empty() && ((env.keys && ImGui::IsKeyPressed(ImGuiKey_F, false)) || act == 'F')) {
        // 02.11.2026 (4.2.15): a group - its middle, far enough to see all of it
        const std::vector<int> g = live_picks();
        float cx, cy, cz, r = 0;
        if (group_mid(g, cx, cy, cz)) {
            for (int i : g) {
                float x, y, z;
                if (placement_point(arr[i], items, x, y, z)) r = std::max(r, sqrtf((x - cx) * (x - cx) + (z - cz) * (z - cz)));
            }
            v3d_.focus(cx, cy - (items ? 300.0f : 900.0f), cz, std::max(items ? 2500.0f : 4500.0f, r * 2.4f));
            view_cam_ = -1;
            view_regina_ = false;
            focus_done_ = true;
        }
    } else if (edit_sel_ >= 0 && ((env.keys && ImGui::IsKeyPressed(ImGuiKey_F, false)) || act == 'F')) {
        float x, y, z;
        if (placement_point(arr[edit_sel_], items, x, y, z)) {
            v3d_.focus(x, y - (items ? 300.0f : 900.0f), z, items ? 2500.0f : 4500.0f);
            view_cam_ = -1;
            view_regina_ = false;
            focus_done_ = true;
        }
    }
    if (what != 2 && edit_sel_ >= 0 && !edit_group_.empty() && ((chords && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) || act == 'D')) {
        // 02.11.2026 (4.2.15): a group - a copy of each 600 mm beside it (the limits for all of it first), the copies picked;
        // 02.11.2026 (b2 fixes, finding 3): of the ones the view shows (a removed one is not copied)
        const std::vector<int> g = live_picks();
        std::string brief;
        int nq = 0;   // 14.12.2026 (S133): the dinosaurs of them may wait in the creature queue
        for (int i : g) nq += what == 0 && i >= 0 && i < (int)arr.size() && enemy_rec_queueable(arr[i]);
        const int fit = add_fit(*L, what, (int)g.size(), &brief, nq);
        if (fit < (int)g.size()) say_no(E, strfmt(T("Not duplicated: %d of %d fit. ", "Не дублировано: влезает %d из %d. "), fit, (int)g.size()) + brief);
        else {
            std::vector<int> got;
            for (int i : g) {
                float x, y, z;
                if (placement_point(arr[i], items, x, y, z) && add_copy(arr, i, items, x + 600, z)) {
                    make_new(arr.back(), items);
                    got.push_back((int)arr.size() - 1);
                }
            }
            if (!got.empty()) {
                pick_set(got, got.back());
                edit_scroll_ = true;
                changed = true;
                E.hist_next = group_step("Duplicate %s", "Дублирование: %s", (int)got.size());
            }
        }
        E.msg_seen.clear();
    } else if (what != 2 && edit_sel_ >= 0 && ((chords && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) || act == 'D')) {
        float x, y, z;
        std::string brief;
        const bool queue = what == 0 && edit_sel_ < (int)arr.size() && enemy_rec_queueable(arr[edit_sel_]);   // 14.12.2026 (S133): the queue
        const std::string why = add_why(*L, what, true, &brief, queue);   // 01.11.2026: the room takes no more - it says why
        if (!why.empty()) say_no(E, T("Not duplicated. ", "Не дублировано. ") + brief);
        else if (placement_point(arr[edit_sel_], items, x, y, z) && add_copy(arr, edit_sel_, items, x + 600, z)) {
            make_new(arr.back(), items);
            // 01.11.2026 (review): the mouse in the view - the copy follows it until a click puts it
            if (ImGui::IsMouseHoveringRect(r0, r1)) { copy_follow_ = (int)arr.size() - 1; copy_src_ = edit_sel_; follow_back_ = nullptr; }
            edit_sel_ = (int)arr.size() - 1; edit_scroll_ = true; changed = true;
        }
    }
    if (what == 2 && edit_sel_ >= 0 && ((chords && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) || act == 'D'))   // 10.11.2026 (S36)
        piece_dup(*L, picks((int)arr.size()));
    char arrange = arrange_req_;   // 02.11.2026 (4.2.15): Arrange of the panel or the menu; End of a group - all onto the floor
    arrange_req_ = 0;
    if (what != 2 && edit_sel_ >= 0 && !edit_group_.empty() && ((env.keys && ImGui::IsKeyPressed(ImGuiKey_End, false)) || act == 'E')) arrange = 'g';
    else if (what != 2 && edit_sel_ >= 0 && ((env.keys && ImGui::IsKeyPressed(ImGuiKey_End, false)) || act == 'E')) {
        float x, y, z, fy;
        if (placement_point(arr[edit_sel_], items, x, y, z)) {
            if (!floor_at(L->c.room, x, z, y, fy)) E.msg = T("No floor of the game under it", "Под ним нет пола игры");
            else if (set_height(arr[edit_sel_], items, fy)) changed = true;
        }
    }
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): Arrange - X, Z or the height of each at the group's middle; each facing as the one
    // picked last; spread evenly between the two farthest apart (in the order they lie along that line, each at its height);
    // each onto the game's floor under it (End)
    if (arrange && !ro && edit_group_.size() >= 2 && (arrange != 'g' || what != 2)) {
        const std::vector<int> g = live_picks();
        float cx, cy, cz;
        bool ch = false;
        if (g.size() >= 2 && group_mid(g, cx, cy, cz)) {
            if (arrange == 'x' || arrange == 'z' || arrange == 'h') {
                for (int i : g) {
                    float x, y, z;
                    placement_point(arr[i], items, x, y, z);
                    if (arrange == 'x') x = cx;
                    else if (arrange == 'z') z = cz;
                    else y = items ? snap_to(cy, 425) : cy;
                    if (move_entry(arr[i], items, x, y, z)) ch = true;
                }
            } else if (arrange == 'f' && can_turn) {
                int r = -1;
                if (items || arr[edit_sel_].count(rk)) r = rot_of(edit_sel_);
                for (int i : g)
                    if (r < 0 && (items || arr[i].count(rk))) r = rot_of(i);
                for (int i : g)
                    if (r >= 0 && (items || arr[i].count(rk)) && rot_of(i) != r) { set_rot(arr[i], r); ch = true; }
            } else if (arrange == 's') {
                int a = g[0], b = g[1];
                float best = -1, pa[3], pb[3];
                for (size_t u = 0; u < g.size(); u++)
                    for (size_t v = u + 1; v < g.size(); v++) {
                        placement_point(arr[g[u]], items, pa[0], pa[1], pa[2]);
                        placement_point(arr[g[v]], items, pb[0], pb[1], pb[2]);
                        const float dd = (pa[0] - pb[0]) * (pa[0] - pb[0]) + (pa[2] - pb[2]) * (pa[2] - pb[2]);
                        if (dd > best) { best = dd; a = g[u]; b = g[v]; }
                    }
                placement_point(arr[a], items, pa[0], pa[1], pa[2]);
                placement_point(arr[b], items, pb[0], pb[1], pb[2]);
                const float ux = pb[0] - pa[0], uz = pb[2] - pa[2], l2 = ux * ux + uz * uz;
                if (l2 >= 1) {
                    std::vector<std::pair<float, int>> order;
                    for (int i : g) {
                        float x, y, z;
                        placement_point(arr[i], items, x, y, z);
                        order.push_back({((x - pa[0]) * ux + (z - pa[2]) * uz) / l2, i});
                    }
                    std::sort(order.begin(), order.end());
                    for (size_t k = 0; k < order.size(); k++) {
                        float x, y, z;
                        placement_point(arr[order[k].second], items, x, y, z);
                        const float t = (float)k / (float)(order.size() - 1);
                        if (move_entry(arr[order[k].second], items, pa[0] + ux * t, y, pa[2] + uz * t)) ch = true;
                    }
                }
            } else if (arrange == 'g') {
                int none = 0;
                for (int i : g) {
                    float x, y, z, fy;
                    placement_point(arr[i], items, x, y, z);
                    if (!floor_at(L->c.room, x, z, y, fy)) none++;
                    else if (set_height(arr[i], items, fy)) ch = true;
                }
                if (none) E.msg = strfmt(T("No floor of the game under %d of them", "Под %d из них нет пола игры"), none);
            }
        }
        if (ch) {
            changed = true;
            const int n = (int)g.size();
            E.hist_next = arrange == 'x' ? group_step("Align %s on X", "Выравнивание по X: %s", n)
                        : arrange == 'z' ? group_step("Align %s on Z", "Выравнивание по Z: %s", n)
                        : arrange == 'h' ? group_step("Align %s in height", "Выравнивание по высоте: %s", n)
                        : arrange == 'f' ? group_step("Face %s one way", "Разворот в одну сторону: %s", n)
                        : arrange == 's' ? group_step("Spread %s evenly", "Ровная расстановка: %s", n)
                                         : group_step("Put %s onto the floor", "Установка на пол: %s", n);
        }
    }
    // 01.11.2026: --add-menu (checks, --shot) - the menu at the floor under the view's middle once the game is read; --add-find
    // types into its search
    bool add_req_pos = false;
    if (add_menu_req_ && (items ? flags_ready_.load() : lib_.ready.load())) {   // (08.11.2026: the pieces' menu too)
        add_menu_req_ = false;
        add_on_ = add_menu_mark_ ? edit_sel_ : -1;
        const float cx = (r1.x - r0.x) / 2, cy = (r1.y - r0.y) / 2;
        float o[3], d[3], p[3];
        add_floor_ = v3d_.ray(cx, cy, o, d) && floor_hit(L->c.room, o, d, p);
        if (add_floor_) for (int k = 0; k < 3; k++) add_at_[k] = p[k];
        else { add_at_[1] = 0; v3d_.ground(cx, cy, 0, add_at_[0], add_at_[2]); }
        ImGui::OpenPopup("addhere");
        add_req_pos = true;
    }
    // правая кнопка без перетаскивания — меню «добавить сюда»; 01.11.2026: the point is on the game's floor under the mouse
    // (the collision's), else on the plane of the picked one's height
    // (01.11.2026: let go where it was pressed - the farthest it went, not where it is now - and not after a flight)
    if (!follow_end && hovered && !fly_used_ && !manip_.eats_rmb() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16) {
        // 01.11.2026 (review): on a mark - it is picked, the menu starts with its actions
        add_on_ = pick_at(mx, my);
        if (what == 2 && add_on_ < 0) add_on_ = geo_piece(*L, mx, my);   // 01.11.2026 (4.2.10): on a piece's geometry - as on its mark
        if (add_on_ >= 0 && add_on_ != edit_sel_) {
            edit_sel_ = add_on_;
            group_check((int)arr.size());   // 02.11.2026 (4.2.15): on a mark of the group - the group stays (its menu), else it alone
            edit_scroll_ = true; placement_refresh(*L, what);
        }
        float o[3], d[3], p[3];
        if (v3d_.ray(mx, my, o, d) && floor_hit(L->c.room, o, d, p)) {
            for (int k = 0; k < 3; k++) add_at_[k] = p[k];
            add_floor_ = true;
            ImGui::OpenPopup("addhere");
        } else {
            float y = 0;
            if (edit_sel_ >= 0) { float x, z; placement_point(arr[edit_sel_], items, x, y, z); }
            float gx, gz;
            if (v3d_.ground(mx, my, y, gx, gz)) { add_at_[0] = gx; add_at_[1] = y; add_at_[2] = gz; add_floor_ = false; ImGui::OpenPopup("addhere"); }
            // 11.11.2026 (S37m, the player: "looking from below upwards, the right button does not work on polygons"): the view looks
            // up - the polygon under the button is the point
            else if (tex_hit_.ok && tex_hit_.f == L->c.file) {
                for (int k = 0; k < 3; k++) add_at_[k] = tex_hit_.p[k];
                add_floor_ = false;
                ImGui::OpenPopup("addhere");
            }
        }
    }
    if (add_req_pos) ImGui::SetNextWindowPos(ImVec2(r0.x + (r1.x - r0.x) / 2, r0.y + (r1.y - r0.y) / 2));
    // 01.11.2026 (review): a right click on a mark - its title and actions first (as their keys, act_req_)
    std::vector<std::string> pop_titles;
    auto mark_actions = [&](const std::string& why) {
        if (add_on_ < 0 || add_on_ >= (int)arr.size() || add_on_ >= (int)pop_titles.size()) return false;
        if (edit_group_.size() >= 2 && std::find(edit_group_.begin(), edit_group_.end(), add_on_) != edit_group_.end()) {
            // 02.11.2026 (4.2.15): on a mark of the group - the group's actions (as their keys), Arrange
            const int n = (int)edit_group_.size();
            ImGui::SeparatorText(group_word(what, n).c_str());
            if (ImGui::MenuItem(T("Look at them", "Показать"), "F")) act_ask('F');
            if (what != 2) {
                std::string brief;
                int nq = 0;   // 14.12.2026 (S133): the dinosaurs of them may wait in the creature queue
                for (int i : edit_group_) nq += what == 0 && i >= 0 && i < (int)arr.size() && enemy_rec_queueable(arr[i]);
                const int fit = add_fit(*L, what, n, &brief, nq);
                const std::string dup_no = fit < n ? strfmt(T("Only %d of %d fit: %s", "Влезает только %d из %d: %s"), fit, n, brief.c_str()) : std::string();
                // 02.11.2026 (b2 fixes, finding 18): Onto the floor only in Arrange; Delete named as the Edit menu names it
                if (ImGui::MenuItem(T("Cut", "Вырезать"), "Ctrl+X")) act_ask('U');
                if (ImGui::MenuItem(T("Copy", "Копировать"), "Ctrl+C")) act_ask('C');
                if (ImGui::MenuItem(T("Duplicate", "Дублировать"), "Ctrl+D", false, dup_no.empty())) act_ask('D');
                if (!dup_no.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", dup_no.c_str());
                if (ImGui::MenuItem(del_word(arr, edit_group_), "Del")) act_ask('X');
            } else piece_menu_items(*L, edit_group_);   // 10.11.2026 (S36)
            if (ImGui::BeginMenu(T("Arrange", "Выровнять"))) {
                arrange_items(what, true, edit_sel_ >= 0 && edit_sel_ < (int)pop_titles.size() ? pop_titles[edit_sel_] : std::string());
                ImGui::EndMenu();
            }
            return true;
        }
        ImGui::SeparatorText(pop_titles[add_on_].c_str());
        if (ImGui::MenuItem(T("Look at it", "Показать"), "F")) act_ask('F');
        if (what == 2) {   // 10.11.2026 (S36): Duplicate, Replace with, Delete (08.11.2026, item 25: a piece of another room put here too)
            piece_menu_items(*L, {add_on_});
            return true;
        }
        if (ImGui::MenuItem(T("Onto the floor", "На пол"), "End")) act_ask('E');
        if (ImGui::MenuItem(T("Cut", "Вырезать"), "Ctrl+X")) act_ask('U');
        if (ImGui::MenuItem(T("Copy", "Копировать"), "Ctrl+C")) act_ask('C');
        if (ImGui::MenuItem(T("Duplicate", "Дублировать"), "Ctrl+D", false, why.empty())) act_ask('D');
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
        if (ImGui::MenuItem(del_word(arr, {add_on_}), "Del")) act_ask('X');
        return true;
    };
    if (what == 2 && ImGui::BeginPopup("addhere")) {   // pieces: the script places them - their actions, the game from here
        pop_titles = entry_titles(*L, arr, what);
        if (mark_actions(std::string())) ImGui::Separator();
        piece_other_menu(*L);   // 08.11.2026 (item 25): a piece of another room here
        if (pv_close_) { pv_close_ = false; ImGui::CloseCurrentPopup(); }   // --piece-probe: the menu seen
        room_add_menu(*L, 1, add_at_, add_floor_);   // 08.11.2026 (S22d): the other kinds here
        ImGui::Separator();
        here_menu(L->c.file, add_at_, add_floor_);   // the game from here, the ME camera
        ImGui::EndPopup();
    } else if (what != 2 && ImGui::BeginPopup("addhere")) {
        // 01.11.2026 (STUDIO_REVIEW_1101 4.1): the search over all that can be added here (Enter - the first found), the recent
        // picks first, the game's items by groups; what the room has no place for is off, with the reason (add_why)
        std::string why_brief;
        const std::string why = add_why(*L, what, false, &why_brief);
        // 14.12.2026 (S133): a dinosaur over the room's 10 actor slots may wait in the creature queue
        const std::string why_q = what == 0 ? add_why(*L, 0, false, nullptr, true) : why;
        pop_titles = entry_titles(*L, arr, what);
        if (mark_actions(what == 0 && add_on_ >= 0 && add_on_ < (int)arr.size() && enemy_rec_queueable(arr[add_on_]) ? why_q : why))
            ImGui::SeparatorText(T("Add here", "Добавить сюда"));
        if (const json& cj = clip_get(); cj.is_object() && cj.value("what", std::string()) == (items ? "item" : "enemy")) {   // 01.11.2026
            const std::string& cw = what == 0 && enemy_clip_queueable(cj) > 0 ? why_q : why;
            if (ImGui::MenuItem((T("Paste: ", "Вставить: ") + cj.value("title", std::string())).c_str(), "Ctrl+V", false, cw.empty())) act_ask('P');
            if (!cw.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", cw.c_str());
        }
        if (ImGui::IsWindowAppearing()) {
            snprintf(add_find_, sizeof(add_find_), "%s", add_find_req_.c_str());
            add_find_req_.clear();
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(300);
        bool take_first = ImGui::InputTextWithHint("##addfind", items ? T("Search: name or #", "Поиск: имя или №") : T("Search: name", "Поиск: имя"),
                                                   add_find_, sizeof(add_find_), ImGuiInputTextFlags_EnterReturnsTrue);
        const std::string q = add_find_;
        const bool digits = !q.empty() && std::all_of(q.begin(), q.end(), [](char ch) { return ch >= '0' && ch <= '9'; });
        auto found = [&](const std::string& s, int id) { return q.empty() || (digits && id == atoi(q.c_str())) || find_ci(s, q); };
        auto& recent = add_recent_[items ? 1 : 0];
        auto remember = [&](const std::string& k) {
            recent.erase(std::remove(recent.begin(), recent.end(), k), recent.end());
            recent.insert(recent.begin(), k);
            if (recent.size() > 6) recent.resize(6);
        };
        // a line of the menu (take_first: Enter in the search picks the first one shown)
        int shown = 0;
        auto line = [&](const std::string& label, const char* note, bool on) {
            bool hit = ImGui::MenuItem(label.c_str(), note, false, on);
            if (take_first && on) { hit = true; take_first = false; }
            shown++;
            return hit;
        };
        auto off_tip = [&](const std::string& w) {
            if (!w.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", w.c_str());
        };
        std::vector<EnemyLook> looks;
        if (what == 0) {
            looks = enemy_looks();
            std::stable_sort(looks.begin(), looks.end(), [](const EnemyLook& a, const EnemyLook& b) {
                if ((a.kind == 1) != (b.kind == 1)) return a.kind != 1;   // dinosaurs first, then people
                return a.name < b.name;
            });
        }
        auto look_key = [](const EnemyLook& l) { return strfmt("e:%d:%llx:%llx", l.kind, (unsigned long long)l.key, (unsigned long long)l.look); };
        auto enemy_line = [&](const EnemyLook& l, const char* note) {
            // 02.11.2026 (4.2 rest, F16): a kind of another room tagged as the list tags a borrowed one
            const bool other = l.full && l.full->f && l.full->f->stem != L->c.file->stem;
            const std::string tag = other ? (note ? std::string(note) + ", " : std::string()) + strfmt(T("from %s", "из %s"), room_label(*l.full->f).c_str())
                                          : std::string(note ? note : "");
            const std::string& lw = l.kind >= 2 ? why_q : why;   // 14.12.2026 (S133): a dinosaur may wait in the creature queue
            if (line(strfmt("%s###%s", l.name.c_str(), look_key(l).c_str()), tag.empty() ? nullptr : tag.c_str(), lw.empty())) {
                const int i = add_any_enemy(*L, l, add_at_[0], add_at_[1], add_at_[2]);
                edit_sel_ = i; edit_scroll_ = true; changed = true;
                remember(look_key(l));
                ImGui::CloseCurrentPopup();
            }
            if (!lw.empty()) off_tip(lw);
            else if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", other ? T("Its model and motions come with it on save", "Модель и движения придут с ним при сохранении")
                                              : T("A kind of this room", "Вид этой комнаты"));
        };
        // 01.11.2026: the room's own item of the common box, else the disc's (a weapon's own model fits no other item)
        const bool disc_box = flags_ready_.load() && core_item_.is_object();
        const int isrc = items ? item_template(arr, edit_sel_, disc_box) : -1;
        const bool item_ok = isrc >= 0 || disc_box;
        auto item_line = [&](int id, const char* note) {
            if (line(strfmt("%s###i%d", item_title(id).c_str(), id), note, why.empty() && item_ok)) {
                const int i = add_any_item(*L, isrc, id, add_at_[0], add_at_[1], add_at_[2]);
                if (i >= 0) { edit_sel_ = i; edit_scroll_ = true; changed = true; remember(strfmt("i:%d", id)); }
                ImGui::CloseCurrentPopup();
            }
            if (!why.empty()) off_tip(why);
            else if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("A copy of an item record with the item you pick; it looks as that record's model",
                                          "Копия записи предмета с выбранным предметом; выглядит как модель той записи"));
        };
        // образцы: выбранная запись, затем по одной записи каждого вида (у врагов — вид и вариант, у предметов — предмет)
        std::vector<int> tpl;
        std::vector<std::string> seen;
        auto label = [&](const json& e) {
            if (items) { const int id = e.value("item", 0); return id == 0xFF ? std::string(T("random", "случайный")) : item_name(id); }
            const std::string kn = e.value("kind_name", std::string());
            const std::string who = person_of(lib_, L->c, e);
            if (!who.empty()) return who;
            return (kn.empty() ? strfmt("kind %d", e.value("kind", 0)) : actor_label(kn)) + (e.value("variant", 0) ? strfmt(" %d", e.value("variant", 0)) : std::string());
        };
        if (edit_sel_ >= 0) { tpl.push_back(edit_sel_); seen.push_back(label(arr[edit_sel_])); }
        for (int i = 0; i < (int)arr.size(); i++) {
            float x, y, z;
            // 06.10.2026: an enemy without a place of its own (roster) is a model to copy too - the copy gets the click's place
            if (!placement_point(arr[i], items, x, y, z) && (items || !arr[i].count("model") || arr[i].value("removed", false))) continue;
            const std::string l = label(arr[i]);
            if (std::find(seen.begin(), seen.end(), l) != seen.end()) continue;
            seen.push_back(l);
            tpl.push_back(i);
        }
        // the recent picks (the search empty)
        if (q.empty() && what != 2) {
            bool head = false;
            for (const std::string& k : std::vector<std::string>(recent)) {   // a copy: a pick reorders the list
                if (what == 0) {
                    for (auto& l : looks)
                        if (look_key(l) == k) {
                            if (!head) { ImGui::SeparatorText(T("Recent", "Недавние")); head = true; }
                            enemy_line(l, nullptr);
                        }
                } else if (k.rfind("i:", 0) == 0 && !item_name(atoi(k.c_str() + 2)).empty()) {
                    if (!head) { ImGui::SeparatorText(T("Recent", "Недавние")); head = true; }
                    item_line(atoi(k.c_str() + 2), strfmt("#%d", atoi(k.c_str() + 2)).c_str());
                }
            }
        }
        // copies of the room's records: the picked one, then one of each look / item
        if (what != 2) {
            bool head = false;
            for (size_t k = 0; k < tpl.size(); k++) {   // 01.11.2026 (review): by the titles of the list (one of each look)
                const std::string& t = pop_titles[tpl[k]];
                if (!found(t, items ? jint(arr[tpl[k]], "item") : -1)) continue;
                if (!head) { ImGui::SeparatorText(T("From this room", "Из этой комнаты")); head = true; }
                // 02.11.2026 (4.2 rest, F16): a copy of a borrowed one - the room its look comes from, as the list tags it
                const json& te = arr[tpl[k]];
                std::string tag = k == 0 && edit_sel_ >= 0 ? T("picked", "выбранный") : "";
                if (!items && te.count("species") && te["species"].is_object())
                    tag += (tag.empty() ? "" : ", ") + strfmt(T("from %s", "из %s"), room_label(te["species"].value("room", std::string())).c_str());
                const std::string& cw = !items && enemy_rec_queueable(te) ? why_q : why;   // 14.12.2026 (S133): a dinosaur's copy (the queue)
                if (line(strfmt("%s###c%d", t.c_str(), tpl[k]), tag.empty() ? nullptr : tag.c_str(), cw.empty())) {
                    if (add_copy(arr, tpl[k], items, add_at_[0], add_at_[2])) {
                        if (add_floor_) set_height(arr.back(), items, add_at_[1]);   // 01.11.2026: on the floor clicked, not at the model's height
                        make_new(arr.back(), items);
                        edit_sel_ = (int)arr.size() - 1; edit_scroll_ = true; changed = true;
                    }
                    ImGui::CloseCurrentPopup();
                }
                off_tip(cw);
            }
        }
        // 01.11.2026 (player: "add anything there is in the game"): every kind of the game, a room without enemies too (a record
        // from nothing); every item (a copy of an item record with another item - the common box shows any)
        if (what == 0) {
            if (looks.empty()) {
                ImGui::Separator();
                ImGui::TextDisabled("%s", T("The kinds of the game are still being collected...", "Виды игры ещё собираются..."));
            } else if (!q.empty()) {
                bool head = false;
                for (auto& l : looks) {
                    if (!found(l.name, -1)) continue;
                    if (!head) { ImGui::SeparatorText(T("Any enemy", "Любой враг")); head = true; }
                    enemy_line(l, l.kind == 1 ? T("person", "человек") : nullptr);
                }
            } else {
                ImGui::Separator();
                if (ImGui::BeginMenu(T("Any enemy", "Любой враг"))) {
                    bool people = false;
                    for (auto& l : looks) {
                        if (l.kind == 1 && !people) { ImGui::SeparatorText(T("People", "Люди")); people = true; }
                        enemy_line(l, nullptr);
                    }
                    ImGui::EndMenu();
                }
            }
        } else if (what == 1) {
            if (!q.empty()) {   // 01.11.2026 (review): the found ones under their groups
                for (int g = 0; g < kItemGroups; g++) {
                    bool head = false;
                    for (int id = 1; id < 0x70; id++) {
                        if (item_group(id) != g || item_name(id).empty() || !found(item_title(id), id)) continue;
                        if (!head) { ImGui::SeparatorText(item_group_title(g)); head = true; }
                        item_line(id, strfmt("#%d", id).c_str());
                    }
                }
            } else {
                ImGui::Separator();
                if (ImGui::BeginMenu(T("Any item", "Любой предмет"), item_ok)) {
                    for (int g = 0; g < kItemGroups; g++)
                        if (ImGui::BeginMenu(item_group_title(g))) {
                            for (int id = 1; id < 0x70; id++)
                                if (item_group(id) == g && !item_name(id).empty()) item_line(id, strfmt("#%d", id).c_str());
                            ImGui::EndMenu();
                        }
                    ImGui::EndMenu();
                }
                if (!item_ok && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", !flags_ready_.load() ? T("The items of the game are still being collected...", "Предметы игры ещё собираются...")
                                                                 : T("No item record to copy", "Нет записи предмета, которую можно скопировать"));
            }
        }
        if (!q.empty() && !shown) ImGui::TextDisabled("%s", T("Nothing found", "Ничего не найдено"));
        if (!why.empty()) {   // the reason in a few words, the sentence in its tooltip
            ImGui::Separator();
            ImGui::TextDisabled("%s", why_brief.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", why.c_str());
        }
        room_add_menu(*L, 1, add_at_, add_floor_);   // 08.11.2026 (S22d): the other kinds here
        ImGui::Separator();
        here_menu(L->c.file, add_at_, add_floor_);   // the game from here, the ME camera
        ImGui::EndPopup();
    }
    if (changed) {
        (what == 2 ? E.dirty_pieces : items ? E.dirty_items : E.dirty_enemies) = true;
        if (what == 2) {
            pieces_sync(E.pieces, edit_sel_);
            for (int i : edit_group_) pieces_sync(E.pieces, i);   // 02.11.2026 (4.2.15): each one of a group
            // s1_fix (E4): in a drag the script's text is written once, when it is let go (PLAN_43 risks: not E.script every
            // frame); the piece still moves with its geometry
            if (manip_.busy()) pieces_due_ = L->c.file;
            else pieces_write(E);
            room_mesh(*L, true);   // the piece moves with its geometry
        }
        placement_refresh(*L, what);
    }
    if (pieces_due_ == L->c.file && !manip_.busy()) {   // s1_fix (E4): the drag let go - its script text
        pieces_due_ = nullptr;
        pieces_write(E);
    }
    // 01.11.2026: names over the marks (Names in the view's corner): the picked one and the one under the mouse always, the
    // others where they cover no name already there, a dot of the mark's colour where they would (STUDIO_REVIEW_1101 4.1: a
    // crowded room); off - only the picked one and the one under the mouse. Picked white, under the mouse yellow, new green
    // 01.11.2026 (review): not under a handle; the mouse over the list - the mark of its row
    if (what == 2) outline_probe_view(*L, img_x, img_y, r1.x - r0.x, r1.y - r0.y);   // 02.11.2026 (4.2 rest, F11): --outline-probe
    int hov_i = hovered ? (!manip_.holds() && !hot && copy_follow_ < 0 ? pick_at(mx, my) : -1)
                        : list_hov_ >= 0 && list_hov_ < (int)arr.size() && shown(list_hov_) ? list_hov_ : -1;
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.10): no mark there - the piece the view shows under the mouse, yellow as its mark
    // (02.11.2026, 4.2 rest F11: then also named at the mouse - its mark may be far)
    bool hov_geo = false;
    // 08.11.2026 (S22a, PLAN_43): no mark of this page there - whatever else of the room is under the mouse (another kind's mark, a
    // model, a door's or zone's zone): of this kind - yellow as its mark (a piece: named at the mouse, its mark may be far); of another
    // - its mark yellow too and its name at the mouse. The mouse over the Room tab's row of another kind - that one
    int ok_k = -1, ok_i = -1;   // the other kind's thing under the mouse
    if (hovered && hov_i < 0 && !manip_.holds() && !hot && copy_follow_ < 0) {
        RoomHit rh;
        if (room_hit(*L, what, mx, my, rh)) {
            if (rh.kind == what) {
                hov_i = rh.idx;
                hov_geo = what == 2;
            } else {
                ok_k = rh.kind;
                ok_i = rh.idx;
            }
        }
    } else if (!hovered && room_list_k_ >= 0 && room_list_k_ != what) {
        ok_k = room_list_k_;
        ok_i = room_list_i_;
    }
    bool other = false;
    if (ok_k != room_hov_k_ || ok_i != room_hov_i_) {
        room_hov_k_ = ok_k;
        room_hov_i_ = ok_i;
        room_hov_t_ = ok_k >= 0 ? room_title(*L, ok_k, ok_i) : std::string();
        other = true;
    }
    if (what == 2) piece_outlines(*L, hov_i);   // 02.11.2026 (4.2 rest, F11): the hovered and the picked ones outlined in the view
    // the mark under the mouse yellow (S22c: drawn again when the camera looked through changed - its eye mark not drawn then)
    if (hov_i != edit_hov_ || other || (room_layer_[7] && layer_cam_ != view_cam_)) {
        edit_hov_ = hov_i;
        placement_lines(*L, what);
    }
    if (what == 0 && !edit_roles_lib_ && lib_.ready.load()) placement_refresh(*L, 0);   // the catalog came: the roles by it
    {
        std::vector<int> order;
        if (edit_sel_ >= 0 && edit_sel_ < (int)arr.size()) order.push_back(edit_sel_);
        for (int i : edit_group_) if (i != edit_sel_ && i != hov_i) order.push_back(i);   // 02.11.2026 (4.2.15): the group named too
        if (hov_i >= 0 && hov_i != edit_sel_) order.push_back(hov_i);
        if (view_labels_)
            for (int i = 0; i < (int)arr.size(); i++)
                if (!picked(i) && i != hov_i) order.push_back(i);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(r0, r1, true);
        const std::vector<std::string> titles = entry_titles(*L, arr, what);
        struct Name { ImVec4 rc; ImVec2 p; std::string t; ImU32 c, bg; };
        std::vector<Name> names;                       // the names to draw (the picked one first): box, place, text, colours
        std::vector<std::pair<ImVec2, ImU32>> dots;    // the marks whose name would cover one: a dot of the mark's colour
        bool hov_named = false;                        // 02.11.2026 (b2b fixes): the hovered one's name at its mark, its box
        ImVec4 hov_rc;
        for (int i : order) {
            float x, y, z, sx, sy;
            if (!shown(i) || !placement_point(arr[i], items, x, y, z) ||
                !v3d_.project(x, y - (items ? 650.0f : what == 2 ? 950.0f : 1900.0f), z, sx, sy)) continue;
            // 01.11.2026 (review): a mark out of the view has no name; a name at the view's edge stays inside it
            float bx, by;
            if (!v3d_.project(x, y, z, bx, by) || img_x + bx < r0.x || img_x + bx > r1.x || img_y + by < r0.y || img_y + by > r1.y) continue;
            const json& e = arr[i];
            const std::string& t = titles[i];   // 01.11.2026 (review): as the list names it; a new one is green
            const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
            ImVec2 p(img_x + sx - ts.x / 2, img_y + sy - ts.y);
            p.x = std::clamp(p.x, r0.x + 4, std::max(r0.x + 4, r1.x - 4 - ts.x));
            p.y = std::clamp(p.y, r0.y + 2, std::max(r0.y + 2, r1.y - 2 - ts.y));
            const ImVec4 rc(p.x - 3, p.y - 1, p.x + ts.x + 3, p.y + ts.y + 1);
            bool covers = false;
            if (i != edit_sel_ && i != hov_i)
                for (const Name& o : names)
                    if (rc.x < o.rc.z && o.rc.x < rc.z && rc.y < o.rc.w && o.rc.y < rc.w) { covers = true; break; }
            if (covers) {                              // no room for the name: a dot of the mark's colour
                const float* mc = what == 0 && i < (int)edit_roles_.size() ? role_color(edit_roles_[i]) : nullptr;
                const ImU32 dc = mc ? IM_COL32((int)(mc[0] * 255), (int)(mc[1] * 255), (int)(mc[2] * 255), 255)
                               : items ? IM_COL32(255, 140, 38, 255) : IM_COL32(90, 255, 140, 255);
                dots.push_back({ImVec2(img_x + sx, img_y + sy - 4), dc});
                continue;
            }
            const ImU32 c = picked(i) ? IM_COL32(255, 255, 255, 255) : i == hov_i ? IM_COL32(255, 220, 70, 255)   // 02.11.2026: the group's too
                          : e.count("copy_of") ? IM_COL32(150, 235, 150, 255) : IM_COL32(215, 215, 215, 230);
            // 02.11.2026 (b2 fixes, finding 14): the active one of a group on an orange plate (Face one way copies its turn)
            const ImU32 bg = i == edit_sel_ && !edit_group_.empty() ? IM_COL32(150, 80, 25, 235) : IM_COL32(15, 16, 20, picked(i) || i == hov_i ? 220 : 150);
            names.push_back({rc, p, t, c, bg});
            if (i == hov_i) { hov_named = true; hov_rc = rc; }
        }
        // 01.11.2026 (review: "a 1 px white ring is lost on a bright floor"): the picked mark and the one under the mouse
        // outlined 2 px over a dark stroke - the post and the ring at its feet (under the names)
        auto outline = [&](int i, ImU32 c) {
            float x, y, z, bx, by, tx, ty;
            if (i < 0 || i >= (int)arr.size() || !shown(i) || !placement_point(arr[i], items, x, y, z)) return;
            const float h = items ? 600.0f : what == 2 ? 900.0f : 1800.0f;
            ImVec2 ring[17];
            int n = 0;
            for (int k = 0; k <= 16; k++) {
                float sx, sy;
                const float a = k * 0.3926991f;
                if (!v3d_.project(x + 650 * cosf(a), y - 8, z + 650 * sinf(a), sx, sy)) { n = 0; break; }
                ring[n++] = ImVec2(img_x + sx, img_y + sy);
            }
            const ImU32 dark = IM_COL32(10, 11, 14, 200);
            if (n == 17) { dl->AddPolyline(ring, n, dark, 0, 4.0f); dl->AddPolyline(ring, n, c, 0, 2.0f); }
            if (v3d_.project(x, y, z, bx, by) && v3d_.project(x, y - h, z, tx, ty)) {
                dl->AddLine(ImVec2(img_x + bx, img_y + by), ImVec2(img_x + tx, img_y + ty), dark, 4.0f);
                dl->AddLine(ImVec2(img_x + bx, img_y + by), ImVec2(img_x + tx, img_y + ty), c, 2.0f);
            }
        };
        // 01.11.2026 (batch1, review: only the cross showed it): in Pieces the triangles of the piece faint over the view,
        // the picked one white, the one under the mouse yellow (under the outlines and the names)
        auto tint = [&](int i, ImU32 c) {
            if (what != 2 || i < 0 || pick_f_ != L->c.file) return;
            const ImDrawListFlags fl = dl->Flags;
            dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;   // no fringe: the shared edges do not show as lines
            for (const PickTri& q : pick_tris_) {
                if (q.kind != 1 || q.owner != i) continue;
                float ax, ay, bx, by, cx, cy;
                if (!v3d_.project(q.a[0], q.a[1], q.a[2], ax, ay) ||
                    !v3d_.project(q.a[0] + q.e1[0], q.a[1] + q.e1[1], q.a[2] + q.e1[2], bx, by) ||
                    !v3d_.project(q.a[0] + q.e2[0], q.a[1] + q.e2[1], q.a[2] + q.e2[2], cx, cy)) continue;
                dl->AddTriangleFilled(ImVec2(img_x + ax, img_y + ay), ImVec2(img_x + bx, img_y + by), ImVec2(img_x + cx, img_y + cy), c);
            }
            dl->Flags = fl;
        };
        tint(edit_sel_, IM_COL32(255, 255, 255, 40));
        for (int i : edit_group_) if (i != edit_sel_) tint(i, IM_COL32(255, 255, 255, 40));   // 02.11.2026 (4.2.15): the group
        if (hov_i != edit_sel_) tint(hov_i, IM_COL32(255, 220, 70, 70));
        if (hov_i != edit_sel_) outline(hov_i, IM_COL32(255, 220, 70, 255));
        // 02.11.2026 (b2b fixes): the group's other picks light orange (the active one white), as their outlines in the view
        for (int i : edit_group_) if (i != edit_sel_) outline(i, IM_COL32(255, 174, 97, 255));
        outline(edit_sel_, IM_COL32(255, 255, 255, 255));
        // the names (the picked one on top), then the dots no name covers (01.11.2026, review: a name drawn later hid a dot,
        // a dot sat in a name)
        for (auto n = names.rbegin(); n != names.rend(); ++n) {
            dl->AddRectFilled(ImVec2(n->rc.x, n->rc.y), ImVec2(n->rc.z, n->rc.w), n->bg, 3.0f);
            dl->AddText(n->p, n->c, n->t.c_str());
        }
        for (auto& d : dots) {
            bool in = false;
            for (const Name& o : names) in = in || (d.first.x > o.rc.x - 3 && d.first.x < o.rc.z + 3 && d.first.y > o.rc.y - 3 && d.first.y < o.rc.w + 3);
            if (in) continue;
            dl->AddCircleFilled(d.first, 4.5f, IM_COL32(15, 16, 20, 200));
            dl->AddCircleFilled(d.first, 3.0f, d.second);
        }
        // 02.11.2026 (4.2 rest, F11): the piece under the mouse by its geometry - its name at the mouse, as the list names it
        // (b2b fixes) not when its mark's name is there already, near the mouse (under 150 px): one name, not two
        const float hdx = std::max({hov_rc.x - (img_x + mx), 0.0f, img_x + mx - hov_rc.z}), hdy = std::max({hov_rc.y - (img_y + my), 0.0f, img_y + my - hov_rc.w});
        if (hov_geo && hov_i < (int)titles.size() && !titles[hov_i].empty() && (!hov_named || hdx * hdx + hdy * hdy >= 150.0f * 150.0f)) {
            const char* t = titles[hov_i].c_str();
            const ImVec2 ts = ImGui::CalcTextSize(t);
            ImVec2 p(img_x + mx + 16, img_y + my + 14);   // below and right of the cursor
            p.x = std::clamp(p.x, r0.x + 4, std::max(r0.x + 4, r1.x - 4 - ts.x));
            p.y = std::clamp(p.y, r0.y + 2, std::max(r0.y + 2, r1.y - 2 - ts.y));
            dl->AddRectFilled(ImVec2(p.x - 3, p.y - 1), ImVec2(p.x + ts.x + 3, p.y + ts.y + 1), IM_COL32(15, 16, 20, 220), 3.0f);
            dl->AddText(p, picked(hov_i) ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 220, 70, 255), t);
        }
        if (box_on_) {   // 02.11.2026 (4.2.15): the box being drawn
            const ImVec2 lo(img_x + std::min(box_from_[0], mx), img_y + std::min(box_from_[1], my)),
                hi(img_x + std::max(box_from_[0], mx), img_y + std::max(box_from_[1], my));
            dl->AddRectFilled(lo, hi, IM_COL32(120, 170, 255, 40));
            dl->AddRect(lo, hi, IM_COL32(160, 200, 255, 230), 0, 0, 1.5f);
        }
        dl->PopClipRect();
    }
    if (hovered && room_hov_k_ >= 0) room_hov_name(r0.x, r0.y, r1.x, r1.y, img_x + mx, img_y + my);   // (S22a) another kind's thing
    // ---- рисунок манипулятора поверх вида (02.11.2026, item 23 S1.1: the tool draws itself, each handle over a dark outline, F6)
    {
        ManipSpec ds;
        if (edit_spec(ds) && ds.pivot) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(r0, r1, true);
            manip_.draw(dl, env, ds);
            dl->PopClipRect();
        }
    }
    if (tip_text.empty() && hovered && ImGui::GetTime() - turn_tip_t_ < 1.0) tip_text = turn_tip_;   // a turn by Q / E, the wheel
    if (!tip_text.empty()) ImGui::SetTooltip("%s", tip_text.c_str());   // 01.11.2026: the value of the drag at the cursor
    return took;
}


// ---------------------------------------------------------------- 08.11.2026 (STUDIO_REVIEW_1101 item 25): a piece of another room
// The library's still pieces (LibPiece: what a room's script puts at a place, each content once) put into this room: a CREATE in
// a free model slot after the room's own pieces of sub 00 and "from ROOM GROUP" under it - the build copies that group and its
// pictures into this room (convert.cpp), the view draws it as the build gives it (fk_prepare, room_tris_placed)

static std::vector<std::string> text_lines(const std::string& s) {   // the lines ("\r" kept)
    std::vector<std::string> out;
    size_t a = 0;
    while (a < s.size()) {
        size_t b = s.find('\n', a);
        if (b == std::string::npos) b = s.size();
        out.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    return out;
}
static std::string text_join(const std::vector<std::string>& l, bool nl_end) {
    std::string s;
    for (size_t i = 0; i < l.size(); i++) {
        s += l[i];
        if (i + 1 < l.size() || nl_end) s += '\n';
    }
    return s;
}
static int line_op(const std::string& ln) {   // the first byte of a command line ("@XXXX 23 ..", "#N 23 ..", "23 .."); -1 - none
    std::istringstream ps(ln);
    std::string a, b;
    if (!(ps >> a)) return -1;
    if (a[0] == '@' || a[0] == '#') {
        if (!(ps >> b)) return -1;
    } else b = a;
    if (b.size() != 2 || !isxdigit((unsigned char)b[0]) || !isxdigit((unsigned char)b[1])) return -1;
    return (int)strtol(b.c_str(), nullptr, 16);
}
static int line_label(const std::string& ln) {   // N of a "#N ..." line; -1 - none
    const size_t q = ln.find_first_not_of(" \t");
    if (q == std::string::npos || ln[q] != '#' || q + 1 >= ln.size() || !isdigit((unsigned char)ln[q + 1])) return -1;
    return atoi(ln.c_str() + q + 1);
}

// the first n bytes of a command line ("@XXXX 28 00 0C ..", "#N ..", "28 .."); fewer - the line has fewer
static std::vector<int> line_bytes(const std::string& ln, int n) {
    std::istringstream ps(ln);
    std::string a;
    std::vector<int> b;
    bool first = true;
    while ((int)b.size() < n && ps >> a) {
        if (first && (a[0] == '@' || a[0] == '#')) {
            first = false;
            continue;
        }
        first = false;
        if (a.size() != 2 || !isxdigit((unsigned char)a[0]) || !isxdigit((unsigned char)a[1])) break;
        b.push_back((int)strtol(a.c_str(), nullptr, 16));
    }
    return b;
}

// where a new piece's lines go: after the room's last piece of sub 00 (the room's start makes its pieces) and the "from" under it,
// else right after "sub 00"; -1 - no sub 00. lab: the highest "#N" of the script, 899 at least (10.11.2026, S36: Duplicate too)
// 13.11.2026 (S50, the player's ST109: the new pieces went after the start's last piece - in the branch of a flag, so the room
// showed them in some of its states only): the last piece the start always comes to - before its first branch, jump, end or
// task that stands (0x0E, 0x0C, 0x04, 0x10, 0x05; 0x28 with +2 >= 12, room_states.cpp Replay::sub)
static int piece_insert_row(const std::vector<std::string>& lines, int& lab) {
    int sub = -1, after = -1;
    bool after_piece = false, open = true;
    lab = 899;
    for (int i = 0; i < (int)lines.size(); i++) {
        lab = std::max(lab, line_label(lines[i]));
        const size_t q = lines[i].find_first_not_of(" \t\r");
        if (q == std::string::npos) continue;
        if (lines[i].compare(q, 4, "sub ") == 0) {
            sub = atoi(lines[i].c_str() + q + 4);
            if (sub == 0 && after < 0) after = i;
            after_piece = false;
            continue;
        }
        if (sub != 0 || !open) continue;
        if (lines[i].compare(q, 5, "from ") == 0) {   // under a piece of another room: the new one goes below it
            if (after_piece && after == i - 1) after = i;
            continue;
        }
        const int op = line_op(lines[i]);
        if (op < 0) continue;
        if (op == 0x0E || op == 0x0C || op == 0x04 || op == 0x10 || op == 0x05) {
            open = false;
            continue;
        }
        if (op == 0x28) {
            const std::vector<int> b = line_bytes(lines[i], 3);
            if (b.size() >= 3 && b[2] >= 12) {
                open = false;
                continue;
            }
        }
        after_piece = op == 0x23;
        if (after_piece) after = i;
    }
    return after;
}

// 13.11.2026 (S50): the player's new pieces (#N lines with a CREATE, and the "from" under them) that sub 00 has past its first
// branch - moved where the start always comes (piece_insert_row); how many were moved
static int pieces_to_every_entry(std::string& script) {
    std::vector<std::string> lines = text_lines(script);
    int lab = 0;
    const int row = piece_insert_row(lines, lab);
    if (row < 0) return 0;
    std::vector<std::string> moved, keep;
    int sub = -1, n = 0;
    for (int i = 0; i < (int)lines.size(); i++) {
        const std::string& ln = lines[i];
        const size_t q = ln.find_first_not_of(" \t\r");
        if (q != std::string::npos && ln.compare(q, 4, "sub ") == 0) sub = atoi(ln.c_str() + q + 4);
        if (i > row && sub == 0 && line_label(ln) >= 0 && line_op(ln) == 0x23) {
            moved.push_back(ln);
            n++;
            while (i + 1 < (int)lines.size()) {   // its "from" line
                const size_t r = lines[i + 1].find_first_not_of(" \t\r");
                if (r == std::string::npos || lines[i + 1].compare(r, 5, "from ") != 0) break;
                moved.push_back(lines[++i]);
            }
            continue;
        }
        keep.push_back(ln);
        if (i == row) keep.push_back("\x01");   // the place they go
    }
    if (!n) return 0;
    std::vector<std::string> out;
    for (const std::string& ln : keep)
        if (ln == "\x01") out.insert(out.end(), moved.begin(), moved.end());
        else out.push_back(ln);
    script = text_join(out, !script.empty() && script.back() == '\n');
    return n;
}

void App::pieces_every_entry(Loaded& L) {
    RoomEdit& E = L.ed;
    std::string s = E.script;
    const int n = pieces_to_every_entry(s);
    if (!n) return;
    E.script = s;
    E.hist_next = strfmt("Your %d new piece(s) to every state", n);
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    fk_prepare(L);
    room_mesh(L, true);
    E.msg = strfmt("%d new piece(s) moved where the room's start always comes: the game makes them in every state", n);
}

bool App::piece_other_add(Loaded& L, const LibPiece& p, const float at[3]) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    if (!p.f || !L.c.is_room) return false;
    if (E.script_newer) {
        E.msg = T("Not applied: script.txt is from a newer Studio", "Не применено: script.txt из более новой студии");
        return false;
    }
    // a free model slot of the room's 32 (pieces and item models, as the build counts them; 10.11.2026, S36: and a deleted piece's -
    // Restore brings it back)
    const std::set<int> taken = piece_slots_taken(L, true);
    int slot = -1;
    for (int s = 0; s < 32 && slot < 0; s++)
        if (!taken.count(s)) slot = s;
    if (slot < 0) {
        E.msg = T("Not added: the room has 32 of 32 models (pieces and item models)", "Не добавлено: в комнате 32 из 32 моделей (куски и модели предметов)");
        return false;
    }
    // where: after the room's last piece of sub 00 (the room's start makes its pieces), else right after "sub 00"
    std::vector<std::string> lines = text_lines(E.script);
    int lab = 899;
    const int after = piece_insert_row(lines, lab);
    if (after < 0) {
        E.msg = T("Not added: the script has no sub 00", "Не добавлено: в скрипте нет sub 00");
        return false;
    }
    lab++;
    // sorted as there; a fixed place in the order (2) is that room's - here by its nearest corner (0)
    const int mode = p.ot_mode == 2 ? 0 : p.ot_mode, oslot = p.ot_mode == 2 ? 0 : p.ot_slot;
    uint8_t b[32] = {};
    b[0] = 0x23;
    b[1] = (uint8_t)slot;
    b[3] = (uint8_t)mode;
    put16(&b[4], (uint16_t)oslot);
    put32(&b[8], p.group);   // that room's address: the build puts its copy's here
    const int v[6] = {(int)lroundf(at[0]), (int)lroundf(at[1]) + p.y, (int)lroundf(at[2]), p.rx, p.ry, p.rz};
    for (int k = 0; k < 6; k++) put16(&b[12 + 2 * k], (uint16_t)(int16_t)std::clamp(v[k], -32768, 32767));
    const std::string cr = !lines[after].empty() && lines[after].back() == '\r' ? "\r" : "";
    const std::string room = upper(p.f->stem);
    std::string cmd = strfmt("#%d ", lab);
    for (uint8_t x : b) cmd += strfmt(" %02X", x);
    cmd += "   ; piece of " + room + cr;
    lines.insert(lines.begin() + after + 1, {cmd, strfmt("from %s %08X", room.c_str(), p.group) + cr});
    E.script = text_join(lines, !E.script.empty() && E.script.back() == '\n');
    E.hist_next = strfmt(T("Add a piece of %s", "Добавление: кусок %s"), room.c_str());
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    fk_prepare(L);   // its pictures in the view's video memory where the build puts them
    for (int i = 0; i < (int)E.pieces.size(); i++)
        if (E.pieces[i].value("at", (int64_t)0) == (int64_t)kNewPieceAt + lab) {   // picked, as a click on it
            jump_f_ = L.c.file;
            jump_what_ = 2;
            jump_idx_ = i;
            break;
        }
    const std::string key = strfmt("%s %08X", room.c_str(), p.group);
    const auto w = L.fp_where.find(key);
    if (w == L.fp_where.end())
        E.msg = strfmt(T("Piece of %s added, but its group is not found there", "Кусок %s добавлен, но его группы там нет"), room.c_str());
    else if (w->second.empty())
        E.msg = strfmt(T("Piece of %s added. Its pictures find no free place in this room's video memory: the game shows it in wrong colors",
                         "Кусок %s добавлен. Его картинкам нет места в видеопамяти комнаты: игра покажет его не теми цветами"),
                       room.c_str());
    else E.msg = strfmt(T("Piece of %s added (its pictures: %s)", "Кусок %s добавлен (картинки: %s)"), room.c_str(), w->second.c_str());
    room_mesh(L, true);
    placement_refresh(L, 2);
    return true;
}

bool App::piece_other_delete(Loaded& L, int i) {
    RoomEdit& E = L.ed;
    pieces_fresh(L);
    if (i < 0 || i >= (int)E.pieces.size() || E.script_newer) return false;
    const int64_t at = E.pieces[i].value("at", (int64_t)0);
    if (at < (int64_t)kNewPieceAt) return false;
    const int lab = (int)(at - (int64_t)kNewPieceAt);
    const std::string title = entry_title(L, E.pieces[i], 2);
    std::vector<std::string> lines = text_lines(E.script);
    bool done = false;
    for (size_t k = 0; k < lines.size() && !done; k++) {
        if (line_label(lines[k]) != lab) continue;
        size_t n = 1;
        if (k + 1 < lines.size()) {
            const size_t q = lines[k + 1].find_first_not_of(" \t");
            if (q != std::string::npos && lines[k + 1].compare(q, 5, "from ") == 0) n = 2;
        }
        lines.erase(lines.begin() + (std::ptrdiff_t)k, lines.begin() + (std::ptrdiff_t)(k + n));
        done = true;
    }
    if (!done) return false;
    E.script = text_join(lines, !E.script.empty() && E.script.back() == '\n');
    E.hist_next = T("Delete ", "Удаление: ") + title;
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    edit_sel_ = add_on_ = -1;
    edit_group_.clear();
    manip_.reset();
    room_mesh(L, true);
    placement_refresh(L, 2);
    return true;
}

void App::piece_tip(const LibPiece& p) {
    const float w = std::floor(ImGui::GetFontSize() * 16), h = std::floor(ImGui::GetFontSize() * 11);
    if (!v3d_piece_ok_) v3d_piece_ok_ = v3d_piece_.init();
    const std::string id = p.f ? strfmt("%s %08X", p.f->stem.c_str(), p.group) : std::string();
    if (v3d_piece_ok_ && pv_id_ != id) {
        pv_id_ = id;
        if (pv_f_ != p.f) {   // its room read (one at a time)
            pv_f_ = p.f;
            pv_c_ = std::make_unique<FileContent>();
            if (!p.f || !analyze(disc_, *p.f, *pv_c_)) pv_c_.reset();
        }
        std::vector<MTri> tris;
        if (pv_c_ && piece_group(*pv_c_, p.group, nullptr, &tris)) {
            Vram v = pv_c_->vram;   // its pictures there, CORE's over them (as the game has them)
            with_core_vram(v, side_content("CORE.DAT"));
            v3d_piece_.set_mesh(tris, v);
            v3d_piece_.fit();
        } else v3d_piece_.clear();
    }
    if (v3d_piece_ok_ && v3d_piece_.tris() > 0) {
        v3d_piece_.grid = false;
        v3d_piece_.orbit(ImGui::GetIO().DeltaTime * 40.0f, 0);   // turning slowly: its shape
        v3d_piece_.render((int)w, (int)h);
        ImGui::Image(ImTextureRef((ImTextureID)(intptr_t)v3d_piece_.texture()), ImVec2(w, h), ImVec2(0, 1), ImVec2(1, 0));
    }
    std::string s = strfmt(T("%d triangles", "Треугольников: %d"), p.nt);
    if (p.rooms > 1) s += strfmt(T(", in %d rooms", ", есть в %d комнатах"), p.rooms);
    ImGui::TextUnformatted(s.c_str());
}

void App::piece_other_menu(Loaded& L) {
    const bool ready = lib_.ready.load(), can = ready && L.c.is_room && !L.ed.script_newer;
    // 30.11.2026 (S94, the player: "...so the whole list shows"): its rooms as many as the screen holds (were 24) - ImGui ends a
    // menu at the screen's edge, and then it scrolls
    if (!ImGui::BeginMenu(T("Piece of another room", "Кусок другой комнаты"), can)) {
        if (!can && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", !ready ? T("The library is still being read", "Библиотека ещё читается")
                                           : T("script.txt is from a newer Studio", "script.txt из более новой студии"));
        return;
    }
    const DiscFile* cur = nullptr;
    bool open = false;
    for (const LibPiece& p : lib_.pieces) {
        if (!p.f || p.f == L.c.file) continue;
        if (p.f != cur) {
            if (open) ImGui::EndMenu();
            cur = p.f;
            open = ImGui::BeginMenu(room_label(*p.f).c_str());
        }
        if (!open) continue;
        ImGui::PushID(&p);
        const std::string lb = strfmt(T("Piece %d: %.1f x %.1f x %.1f m", "Кусок %d: %.1f x %.1f x %.1f м"), p.slot, (p.hi[0] - p.lo[0]) / 1000.0,
                                      (p.hi[1] - p.lo[1]) / 1000.0, (p.hi[2] - p.lo[2]) / 1000.0);
        if (ImGui::MenuItem(lb.c_str())) piece_other_add(L, p, add_at_);
        if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) {
            piece_tip(p);
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    if (open) ImGui::EndMenu();
    if (!cur) ImGui::TextDisabled("%s", T("No pieces in other rooms", "В других комнатах кусков нет"));
    ImGui::EndMenu();
}

// 11.11.2026 (S38d, the player: "pick by polygons the whole object, a chair say, and delete it, or duplicate it, and move it where
// I want, and how I want"): a new piece of polygons of this room's mesh (by: group -> its 't' / 'q' indices) - its CREATE #N in a
// free model slot after the room's last piece of sub 00 and "from ROOM GROUP T.. Q.." under it (script_edit.h PieceFrom: the
// build copies them into one new group, the middle of their box at its place, so its turn turns them about it). Their groups at
// one place (the room's body or one CREATE each, the same; its sort as the first one's): the piece stands where their middle
// does, moved by mv (their own move, their groups' coordinates), beside them along X by their width + 200 mm (600 at least)
// unless in_place (dx: how far). Its entry; -1 - not made (why)
int App::piece_polys_add(Loaded& L, const std::map<uint32_t, std::vector<std::pair<char, int>>>& by, const float mv[3], bool in_place, int* dx,
                         std::string& why) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    if (dx) *dx = 0;
    if (by.empty() || !L.c.file || !L.c.is_room) {
        why = "no polygons of a room";
        return -1;
    }
    if (E.script_newer) {
        why = "script.txt is from a newer Studio";
        return -1;
    }
    pieces_fresh(L);
    // their groups' places as the view draws them (room_body_tris, room_tris_placed): the script's pieces, the item models, the
    // state of the room picked
    json all = E.pieces;
    for (auto& m : room_item_models(L.c, E.script, E.items)) all.push_back(m);
    pieces_view_off(L, all);   // (S50) the scene's step, Dynamic off
    std::set<int> item_gi;
    for (const json& p : all)
        if (p.value("item", false)) item_gi.insert(p.value("gi", -1));
    const MeshPart* rp = nullptr;
    for (const MeshPart& m : L.c.meshes)
        if (!rp && m.kind == "room" && m.block >= 0 && m.block < (int)L.c.blocks.size()) rp = &m;
    if (!rp) {
        why = "no room mesh";
        return -1;
    }
    std::array<int, 6> at{};   // their groups' place and turn
    bool at_set = false, ot_set = false;
    int mode = 1, oslot = 1000;
    for (const auto& g : by) {
        int gi = -1;
        for (size_t k = 0; k < rp->hdrs.size() && gi < 0; k++)
            if (((L.c.blocks[rp->block].dest + rp->hdrs[k]) & 0x1FFFFFu) == (g.first & 0x1FFFFFu)) gi = (int)k;
        if (gi < 0) {
            why = strfmt("no mesh group %06X in the room", g.first & 0x1FFFFFu);
            return -1;
        }
        std::set<std::array<int, 6>> v;
        for (const json& p : all) {
            if (p.value("gi", -1) != gi || p.value("off", false)) continue;
            if (!p.value("item", false) && item_gi.count(gi) && !p.value("placed", false)) continue;   // an item's model: the item puts it
            if (p.value("anim", 0) != 0) {
                why = strfmt("a scene of the game moves the piece of group %06X", g.first & 0x1FFFFFu);
                return -1;
            }
            if (p.value("placed", false))
                v.insert({p.value("x", 0), p.value("y", 0), p.value("z", 0), p.value("rx", 0), p.value("ry", 0), p.value("rz", 0)});
            else v.insert(std::array<int, 6>{});   // the room's body: as it is
            if (!ot_set && !p.value("item", false)) {
                mode = p.value("ot_mode", 1);
                oslot = p.value("ot_slot", 1000);
                ot_set = true;
            }
        }
        if (v.size() > 1) {
            why = strfmt("the group %06X stands at %d places", g.first & 0x1FFFFFu, (int)v.size());
            return -1;
        }
        const std::array<int, 6> here = v.empty() ? std::array<int, 6>{} : *v.begin();
        if (at_set && here != at) {
            why = "the picked are of pieces at different places - one of them at a time";
            return -1;
        }
        at = here;
        at_set = true;
    }
    PieceFrom pf, pn;
    pf.room = upper(L.c.file->stem);
    pf.polys = true;
    for (const auto& g : by) pf.groups.push_back({0x80000000u | (g.first & 0x1FFFFFu), g.second});
    const std::string from = piece_from_norm(piece_from_text(pf));   // in order, runs
    std::vector<MTri> tris;
    int mid[3] = {0, 0, 0};
    if (!piece_from_parse(from, pn, &why) || !piece_from_build(L.c, pn, nullptr, &tris, mid, &why)) return -1;
    const std::set<int> taken = piece_slots_taken(L, true);
    int slot = -1;
    for (int s = 0; s < 32 && slot < 0; s++)
        if (!taken.count(s)) slot = s;
    if (slot < 0) {
        why = "the room has 32 of 32 models (pieces and item models)";
        return -1;
    }
    std::vector<std::string> lines = text_lines(E.script);
    int lab = 899;
    const int after = piece_insert_row(lines, lab);
    if (after < 0) {
        why = "the script has no sub 00";
        return -1;
    }
    lab++;
    // its place: where their middle stands (their groups' place and turn, their own move), beside them by their width
    float R[9];
    piece_rot(at[3], at[4], at[5], R);
    const float q[3] = {mid[0] + mv[0], mid[1] + mv[1], mid[2] + mv[2]};
    float w[3];
    for (int a = 0; a < 3; a++) w[a] = (float)at[a] + R[a * 3] * q[0] + R[a * 3 + 1] * q[1] + R[a * 3 + 2] * q[2];
    float lo = 1e9f, hi = -1e9f;   // their width along X in the room
    for (const MTri& t : tris)
        for (const MVert& c : t.v) {
            const float x = R[0] * c.x + R[1] * c.y + R[2] * c.z;
            lo = std::min(lo, x);
            hi = std::max(hi, x);
        }
    const int off = in_place || tris.empty() ? 0 : std::max(600, (int)ceilf((hi - lo + 200.f) / 10.f) * 10);
    if (dx) *dx = off;
    const int v[6] = {(int)lroundf(w[0]) + off, (int)lroundf(w[1]), (int)lroundf(w[2]), at[3], at[4], at[5]};
    uint8_t b[32] = {};
    b[0] = 0x23;
    b[1] = (uint8_t)slot;
    b[3] = (uint8_t)mode;
    put16(&b[4], (uint16_t)oslot);
    put32(&b[8], pn.groups[0].first);   // the build puts its copy's address here
    for (int k = 0; k < 6; k++) put16(&b[12 + 2 * k], (uint16_t)(int16_t)std::clamp(v[k], -32768, 32767));
    int np = 0;
    for (const auto& g : pn.groups) np += (int)g.second.size();
    const std::string cr = !lines[after].empty() && lines[after].back() == '\r' ? "\r" : "";
    std::string cmd = strfmt("#%d ", lab);
    for (uint8_t x : b) cmd += strfmt(" %02X", x);
    cmd += strfmt("   ; %s of %d polygons", in_place ? "piece" : "copy", np) + cr;
    lines.insert(lines.begin() + after + 1, {cmd, "from " + from + cr});
    E.script = text_join(lines, !E.script.empty() && E.script.back() == '\n');
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    fk_prepare(L);   // its triangles for the views (Display's too: room_body_tris)
    int idx = -1;
    for (int i = 0; i < (int)E.pieces.size(); i++)
        if (E.pieces[i].value("at", (int64_t)0) == (int64_t)kNewPieceAt + lab) idx = i;
    if (sel_.k != K_DISPLAY) {   // Display's view is its own (disp_refresh); Pieces' is built when it shows
        room_mesh(L, true);
        placement_refresh(L, 2);
    }
    if (idx < 0) why = "its line is not read back";
    return idx;
}

// ---------------------------------------------------------------- 10.11.2026 (S36): the pieces' Duplicate, Replace with, Delete
// (player: "duplicate, replace and delete pieces of the scene: copy the whole chairs and put them in place of the two cut ones").
// Duplicate - a new command #N 600 mm beside it in a free model slot; Replace with - its CREATE (each one of its lead) takes another
// mesh group of the room, "was GROUP" in the line's comment keeps the game's (its place, turn, slot and sort stay); Delete - the
// game's CREATE a NOP with its bytes in the comment (Restore of the panel's Deleted list brings it back), a new one's lines out;
// the panel's Revert takes all of it back
static bool piece_item_model(const RoomEdit& E, int slot) {   // an item of the room shows this slot's model
    if (!E.items.is_array()) return false;
    for (const json& it : E.items)
        if (it.is_object() && !it.value("removed", false) && jint(it, "model_section", 255) == slot) return true;
    return false;
}

std::set<int> App::piece_slots_taken(Loaded& L, bool now) {
    std::set<int> s = room_limits(L, now).model_slots;
    pieces_fresh(L);
    for (const json& p : L.ed.pieces)
        if (p.value("deleted", false)) s.insert(p.value("slot", -1));   // its slot stays its own: Restore
    return s;
}

std::string App::piece_why(Loaded& L, const std::vector<int>& g, char act) {
    RoomEdit& E = L.ed;
    if (!L.c.is_room) return "Not a room";
    if (E.script_newer) return "script.txt is from a newer Studio";
    pieces_fresh(L);
    if (g.empty()) return "Pick a piece first";
    for (int i : g) {
        if (i < 0 || i >= (int)E.pieces.size()) return "Pick a piece first";
        const json& p = E.pieces[i];
        const std::string t = entry_title(L, p, 2);
        if (p.value("deleted", false)) return t + ": deleted already (Restore: the panel's Deleted list)";
        if (p.value("anim", 0) != 0) return t + ": a scene of the game animates it";
        if (piece_item_model(E, p.value("slot", -1))) return t + ": an item's model (the Items page has it)";
        if (act == 'R' && p.count("from")) return t + ": a piece of another room (delete it, put another one)";
    }
    if (act == 'D') {
        const std::set<int> t = piece_slots_taken(L);
        int nfree = 0;
        for (int s = 0; s < 32; s++) nfree += !t.count(s);
        if (nfree < (int)g.size()) return strfmt("%d of the room's 32 model slots free, %d wanted", nfree, (int)g.size());
    }
    return std::string();
}

bool App::piece_dup(Loaded& L, const std::vector<int>& g) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const std::string why = piece_why(L, g, 'D');
    if (!why.empty()) {
        say_no(E, "Not duplicated: " + why);
        return false;
    }
    std::set<int> taken = piece_slots_taken(L, true);
    std::vector<std::string> lines = text_lines(E.script);
    int lab = 899;
    int after = piece_insert_row(lines, lab);
    if (after < 0) {
        say_no(E, "Not duplicated: the script has no sub 00");
        return false;
    }
    const std::string cr = !lines[after].empty() && lines[after].back() == '\r' ? "\r" : "";
    const std::string names = g.size() == 1 ? entry_title(L, E.pieces[g[0]], 2) : group_word(2, (int)g.size());
    std::vector<int64_t> made;
    bool foreign = false;
    for (int i : g) {
        const json& p = E.pieces[i];
        std::vector<uint8_t> b;
        std::string from;
        if (!piece_line_bytes(E.script, (uint32_t)p.value("at", (int64_t)0), b, &from)) continue;
        int slot = -1;
        for (int s = 0; s < 32 && slot < 0; s++)
            if (!taken.count(s)) slot = s;
        if (slot < 0) break;
        taken.insert(slot);
        b[1] = (uint8_t)slot;
        const int x = (int)(int16_t)(b[12] | (b[13] << 8)) + 600;   // beside it, as the other lists' copies
        put16(&b[12], (uint16_t)(int16_t)std::clamp(x, -32768, 32767));
        std::string cmd = strfmt("#%d ", ++lab);
        for (uint8_t v : b) cmd += strfmt(" %02X", v);
        lines.insert(lines.begin() + ++after, cmd + "   ; copy of " + entry_title(L, p, 2) + cr);
        if (!from.empty()) {   // a piece of another room: its copy is of there too
            lines.insert(lines.begin() + ++after, from + cr);
            foreign = true;
        }
        made.push_back((int64_t)kNewPieceAt + lab);
    }
    if (made.empty()) {
        say_no(E, "Not duplicated: its line is not in the script");
        return false;
    }
    E.script = text_join(lines, !E.script.empty() && E.script.back() == '\n');
    E.hist_next = "Duplicate " + names;
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    if (foreign) fk_prepare(L);   // its pictures in the view's video memory where the build puts them
    std::vector<int> got;
    for (int i = 0; i < (int)E.pieces.size(); i++)
        if (std::find(made.begin(), made.end(), E.pieces[i].value("at", (int64_t)0)) != made.end()) got.push_back(i);
    pick_set(got, got.empty() ? -1 : got.back());
    edit_scroll_ = true;
    manip_.reset();
    E.msg = "Duplicated " + names + ": 600 mm beside, in a free model slot";
    E.msg_seen.clear();
    room_mesh(L, true);
    placement_refresh(L, 2);
    return true;
}

bool App::piece_replace(Loaded& L, const std::vector<int>& g, int src) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const std::string why = piece_why(L, g, 'R');
    if (!why.empty()) {
        say_no(E, "Not replaced: " + why);
        return false;
    }
    if (src < 0 || src >= (int)E.pieces.size()) return false;
    const uint32_t grp = (uint32_t)strtoul(E.pieces[src].value("group", std::string()).c_str(), nullptr, 16);
    const std::string st = entry_title(L, E.pieces[src], 2);
    const std::string names = g.size() == 1 ? entry_title(L, E.pieces[g[0]], 2) : group_word(2, (int)g.size());
    const std::set<int> leads(g.begin(), g.end());
    std::string s = E.script, err;
    for (int i = 0; i < (int)E.pieces.size(); i++)
        if (leads.count(E.pieces[i].value("lead", i)) && !piece_line_group(s, (uint32_t)E.pieces[i].value("at", (int64_t)0), grp, err)) {
            say_no(E, "Not replaced: " + err);
            return false;
        }
    if (s == E.script) return false;
    E.script = s;
    E.hist_next = "Replace " + names + " with " + st;
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    E.msg = names + ": the mesh of " + st + " now (its place, turn and slot as they were)";
    E.msg_seen.clear();
    room_mesh(L, true);
    placement_refresh(L, 2);
    return true;
}

void App::piece_replace_menu(Loaded& L, const std::vector<int>& g) {
    RoomEdit& E = L.ed;
    pieces_fresh(L);
    std::set<std::string> own, seen;   // the picks' meshes; one row a mesh
    for (int i : g)
        if (i >= 0 && i < (int)E.pieces.size()) own.insert(E.pieces[i].value("group", std::string()));
    int rows = 0, pick = -1;
    for (int i = 0; i < (int)E.pieces.size(); i++) {
        const json& p = E.pieces[i];
        if (!p.value("placed", false) || p.value("lead", i) != i || p.value("gi", -1) < 0 || p.count("from") || p.value("anim", 0) != 0) continue;
        const std::string grp = p.value("group", std::string());
        if ((own.size() == 1 && own.count(grp)) || !seen.insert(grp).second) continue;
        LibPiece lp;
        lp.f = L.c.file;
        lp.group = (uint32_t)strtoul(grp.c_str(), nullptr, 16);
        std::vector<MTri> tris;
        if (!piece_group(L.c, lp.group, nullptr, &tris) || tris.empty()) continue;
        lp.nt = (int)tris.size();
        int lo[3] = {32767, 32767, 32767}, hi[3] = {-32768, -32768, -32768};
        for (const MTri& t : tris)
            for (int k = 0; k < 3; k++) {
                const int v[3] = {t.v[k].x, t.v[k].y, t.v[k].z};
                for (int a = 0; a < 3; a++) {
                    lo[a] = std::min(lo[a], v[a]);
                    hi[a] = std::max(hi[a], v[a]);
                }
            }
        ImGui::PushID(i);
        const std::string lb = strfmt("%s: %.1f x %.1f x %.1f m", entry_title(L, p, 2).c_str(), (hi[0] - lo[0]) / 1000.0, (hi[1] - lo[1]) / 1000.0,
                                      (hi[2] - lo[2]) / 1000.0);
        if (ImGui::MenuItem(lb.c_str())) pick = i;
        if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) {
            piece_tip(lp);
            ImGui::EndTooltip();
        }
        ImGui::PopID();
        rows++;
    }
    if (!rows) ImGui::TextDisabled("%s", "No other placed mesh in this room");
    if (pick >= 0) piece_replace(L, g, pick);
}

void App::piece_menu_items(Loaded& L, const std::vector<int>& g) {
    const std::string dn = piece_why(L, g, 'D'), rn = piece_why(L, g, 'R'), xn = piece_why(L, g, 'X');
    auto off = [](const std::string& why) {
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
    };
    if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, dn.empty())) act_ask('D');
    off(dn);
    if (ImGui::BeginMenu("Replace with", rn.empty())) {
        piece_replace_menu(L, g);
        ImGui::EndMenu();
    } else off(rn);
    if (ImGui::MenuItem("Delete", "Del", false, xn.empty())) act_ask('X');
    off(xn);
}

void App::piece_actions_row(Loaded& L, const std::vector<int>& g) {
    const std::string dn = piece_why(L, g, 'D'), rn = piece_why(L, g, 'R'), xn = piece_why(L, g, 'X');
    auto tip = [](const std::string& why, const char* what) {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.empty() ? what : why.c_str());
    };
    ImGui::BeginDisabled(!dn.empty());
    if (ImGui::SmallButton("Duplicate")) act_ask('D');
    ImGui::EndDisabled();
    tip(dn, "A copy 600 mm beside it, in a free model slot (Ctrl+D)");
    ImGui::SameLine();
    ImGui::BeginDisabled(!rn.empty());
    if (ImGui::SmallButton("Replace with...")) ImGui::OpenPopup("##prepl");
    ImGui::EndDisabled();
    tip(rn, "Another mesh of this room in its place: its place, turn and slot stay");
    if (ImGui::BeginPopup("##prepl")) {
        piece_replace_menu(L, g);
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!xn.empty());
    if (ImGui::SmallButton("Delete")) act_ask('X');
    ImGui::EndDisabled();
    tip(xn, "Out of the room (Del). The game's stays in the script as a note: Restore brings it back");
}

bool App::piece_del(Loaded& L, const std::vector<int>& g) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    const std::string why = piece_why(L, g, 'X');
    if (!why.empty()) {
        say_no(E, "Not deleted: " + why);
        return false;
    }
    const std::set<int> leads(g.begin(), g.end());
    const std::string names = g.size() == 1 ? entry_title(L, E.pieces[g[0]], 2) : group_word(2, (int)g.size());
    std::string s = E.script, err, uses;
    bool game = false;
    for (int i = 0; i < (int)E.pieces.size(); i++) {
        if (!leads.count(E.pieces[i].value("lead", i))) continue;
        const int64_t at = E.pieces[i].value("at", (int64_t)0);
        game = game || at < (int64_t)kNewPieceAt;
        if (!piece_line_delete(s, (uint32_t)at, err)) {
            say_no(E, "Not deleted: " + err);
            return false;
        }
    }
    std::set<int> slots;
    for (int i : g) slots.insert(E.pieces[i].value("slot", -1));
    for (int slot : slots)
        for (const std::string& u : piece_slot_uses(s, slot)) uses += (uses.empty() ? "" : ", ") + u;
    E.script = s;
    E.hist_next = "Delete " + names;
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    pick_set({}, -1);
    edit_drag_ = add_on_ = -1;
    manip_.reset();
    E.msg = "Deleted " + names + (game ? ". Restore: the panel's Deleted list" : ". Undo brings it back") +
            (uses.empty() ? std::string() : ". Its slot is still named by the script: " + uses);
    E.msg_seen.clear();
    room_mesh(L, true);
    placement_refresh(L, 2);
    return true;
}

bool App::piece_restore(Loaded& L, int i) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    pieces_fresh(L);
    if (i < 0 || i >= (int)E.pieces.size() || !E.pieces[i].value("deleted", false) || E.script_newer) return false;
    const int slot = E.pieces[i].value("slot", -1), ld = E.pieces[i].value("lead", i);
    const std::string name = entry_title(L, E.pieces[i], 2);
    for (const json& q : E.pieces)   // one put here took its slot (by a hand edit of the script: the Studio keeps it free)
        if (!q.value("deleted", false) && q.value("at", (int64_t)0) >= (int64_t)kNewPieceAt && q.value("slot", -1) == slot) {
            say_no(E, "Not restored: " + entry_title(L, q, 2) + " has its slot now - delete that one first");
            return false;
        }
    std::string s = E.script, err;
    for (const json& q : E.pieces)
        if (q.value("deleted", false) && q.value("lead", -1) == ld && !piece_line_restore(s, (uint32_t)q.value("at", (int64_t)0), err)) {
            say_no(E, "Not restored: " + err);
            return false;
        }
    E.script = s;
    E.hist_next = "Restore " + name;
    E.dirty_pieces = E.dirty_script = true;
    pieces_fresh(L);
    pick_set({i}, i);
    edit_scroll_ = true;
    manip_.reset();
    E.msg = name + " back";
    E.msg_seen.clear();
    room_mesh(L, true);
    placement_refresh(L, 2);
    return true;
}

bool App::pieces_revert_all(Loaded& L) {
    ensure_edit(L);
    RoomEdit& E = L.ed;
    pieces_fresh(L);
    if (E.script_newer) return false;
    std::string s = E.script, err;
    for (const json& p : E.pieces) {   // the deleted ones back (a deleted one keeps its "was"), then the meshes
        const int64_t at = p.value("at", (int64_t)0);
        if (at < (int64_t)kNewPieceAt && p.value("deleted", false)) piece_line_restore(s, (uint32_t)at, err);
    }
    for (const json& p : E.pieces) {
        const int64_t at = p.value("at", (int64_t)0);
        if (at < (int64_t)kNewPieceAt && p.count("was"))
            piece_line_group(s, (uint32_t)at, (uint32_t)strtoul(p.value("was", std::string()).c_str(), nullptr, 16), err);
    }
    E.script = s;
    pieces_fresh(L);
    std::map<int64_t, const json*> orig;   // the places and turns
    for (auto& p : E.pieces_orig) orig[p.value("at", (int64_t)0)] = &p;
    bool moved = false;
    for (auto& p : E.pieces) {
        auto it = orig.find(p.value("at", (int64_t)0));
        if (it == orig.end()) continue;
        for (const char* k : {"x", "y", "z", "rx", "ry", "rz"})
            if (p.value(k, 0) != it->second->value(k, 0)) {
                p[k] = it->second->value(k, 0);
                moved = true;
            }
    }
    if (moved) pieces_write(E);
    E.hist_next = T("Pieces as in the game", "Куски как в игре");
    E.dirty_pieces = E.dirty_script = true;
    manip_.reset();
    room_mesh(L, true);
    placement_refresh(L, 2);
    return true;
}

// --piece-probe <dir> (checks), with --select ST --item pieces: the right button's menu at the view's middle, a piece's hover
// picture, the piece put there (its lines, its pictures, the limits, the view), Delete, put again and Undo, Redo - the script as
// before each time; piece_probe.txt and studio shots in <dir>
void App::piece_probe() {
    const fs::path dir = u8path(piece_probe_);
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    auto line = [&](const std::string& s) { piece_log_ += s + "\n"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "piece_probe.txt").c_str(), "w")) {
            fputs(piece_log_.c_str(), t);
            fclose(t);
        }
        piece_probe_n_ = -1000;
    };
    static int n0 = -1;
    if (!L || !lib_.ready.load() || sel_.k != K_PIECES || n0 < 0) {   // the room and the library first (its pieces)
        ++piece_probe_n_;
        if (L && lib_.ready.load() && sel_.k == K_PIECES && piece_probe_n_ > 30) n0 = piece_probe_n_;
        else if (piece_probe_n_ > 7200) {
            line("no room, no library or not the Pieces sheet");
            finish();
        }
        return;
    }
    const int n = ++piece_probe_n_ - n0;
    RoomEdit& E = L->ed;
    static std::string orig;
    static const LibPiece* pc = nullptr;
    auto ours = [&]() {   // the lines put by the Studio (#900 and up) and the "from" under them
        std::string s;
        bool next = false;
        for (const std::string& l : text_lines(E.script)) {
            if (line_label(l) >= 900 || next) s += "    " + l + "\n";
            next = line_label(l) >= 900;
        }
        return s.empty() ? std::string("    (none)\n") : s;
    };
    auto added = [&]() {
        for (int i = 0; i < (int)E.pieces.size(); i++)
            if (E.pieces[i].value("at", (int64_t)0) >= (int64_t)kNewPieceAt) return i;
        return -1;
    };
    if (n == 1) {
        ensure_edit(*L);
        pieces_fresh(*L);
        orig = E.script;
        int other = 0;
        for (const LibPiece& p : lib_.pieces) {
            if (!p.f || p.f == L->c.file) continue;
            other++;
            if (!pc || (p.f->stem == "ST100" && p.group == 0x80103C50u)) pc = &p;
        }
        line(strfmt("room %s: %d pieces in its script; the library: %d still pieces, %d of other rooms", L->c.file->stem.c_str(),
                    (int)E.pieces.size(), (int)lib_.pieces.size(), other));
        if (!pc) {
            line("no piece of another room");
            finish();
            return;
        }
        line(strfmt("the piece: %s %08X, slot %d there, %d triangles, size %d x %d x %d, at y %d turn %d %d %d, sort %d/%d, in %d rooms",
                    pc->f->stem.c_str(), pc->group, pc->slot, pc->nt, pc->hi[0] - pc->lo[0], pc->hi[1] - pc->lo[1], pc->hi[2] - pc->lo[2], pc->y,
                    pc->rx, pc->ry, pc->rz, pc->ot_mode, pc->ot_slot, pc->rooms));
        add_menu_req_ = true;   // the right button's menu at the view's middle (add_at_ on the floor there)
    }
    if (n == 6) {
        line(strfmt("the menu: the point %.0f %.0f %.0f%s", add_at_[0], add_at_[1], add_at_[2], add_floor_ ? " (on the floor)" : ""));
        snap_path = path_u8(dir / "1_menu.png");
    }
    if (n == 8) pv_close_ = true;
    if (n >= 10 && n < 20) {   // the hover's picture as the menu shows it
        ImGui::SetNextWindowPos(ImVec2(60, 140));
        if (ImGui::Begin("##pvprobe", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                                   ImGuiWindowFlags_NoFocusOnAppearing))
            piece_tip(*pc);
        ImGui::End();
        if (n == 18) {
            line(strfmt("the hover: %d triangles drawn", v3d_piece_.tris()));
            snap_path = path_u8(dir / "2_hover.png");
        }
    }
    if (n == 22) {
        const bool ok = piece_other_add(*L, *pc, add_at_);
        line(strfmt("put: %s; %s", ok ? "ok" : "NOT put", E.msg.c_str()));
        line("  the script's new lines:\n" + ours());
        const int i = added();
        if (i >= 0) {
            const json& e = E.pieces[i];
            line(strfmt("  the entry %d: \"%s\" slot %d place %d %d %d turn %d %d %d, picked %d", i, entry_title(*L, e, 2).c_str(), e.value("slot", -1),
                        e.value("x", 0), e.value("y", 0), e.value("z", 0), e.value("rx", 0), e.value("ry", 0), e.value("rz", 0), jump_idx_));
        } else line("  no entry of it");
        for (auto& kv : L->fp_tris)
            line(strfmt("  the view: %s - %d triangles, its pictures: %s", kv.first.c_str(), (int)kv.second.size(),
                        L->fp_where[kv.first].empty() ? "no free place (wrong colors)" : L->fp_where[kv.first].c_str()));
        v3d_.focus(add_at_[0], add_at_[1] + pc->y, add_at_[2], 7000);
    }
    if (n == 30) {
        const RoomLimits r = room_limits(*L, true);
        line(strfmt("the limits: models %d/32, the room block %d of %d bytes%s%s", r.models, r.mem, 0x5D000, r.mem_err.empty() ? "" : (" - " + r.mem_err).c_str(),
                    r.err.empty() ? "" : (" - " + r.err).c_str()));
    }
    if (n == 34) snap_path = path_u8(dir / "3_put.png");
    if (n == 40) {
        const bool ok = piece_other_delete(*L, added());
        line(strfmt("delete: %s; the script as before: %s", ok ? "ok" : "NOT deleted", E.script == orig ? "yes" : "NO"));
    }
    if (n == 46) snap_path = path_u8(dir / "4_deleted.png");
    if (n == 50) line(strfmt("put again: %s", piece_other_add(*L, *pc, add_at_) ? "ok" : "NOT put"));
    if (n == 56) hist_undo();
    if (n == 62) {
        line(strfmt("Undo: the script as before: %s; entries %d", E.script == orig ? "yes" : "NO", (int)E.pieces.size()));
        hist_redo();
    }
    if (n == 68) {
        pieces_fresh(*L);
        line(strfmt("Redo: the piece back: %s", added() >= 0 ? "yes" : "NO"));
        line("  the script's new lines:\n" + ours());
        snap_path = path_u8(dir / "5_redo.png");
    }
    // 10.11.2026 (S36): Replace with, Duplicate, Delete, Restore, Revert on two placed pieces of different meshes (ST10B: the cut
    // chair of slot 1, the whole one of slot 5) - the lines, the view's triangles of both meshes, Undo, the menu and the panel
    static std::string base, s_rep, s_dup;
    static int64_t atA = -1, atB = -1, atC = -1;
    static int giA = -1, giB = -1, nA = 0, nB = 0, na0 = 0, nb0 = 0, nrest = 0;
    static uint32_t gA = 0, gB = 0;
    auto idx = [&](int64_t at) {
        for (int i = 0; i < (int)E.pieces.size(); i++)
            if (E.pieces[i].value("at", (int64_t)0) == at) return i;
        return -1;
    };
    auto tris_of = [&](int gi) {   // the view's triangles of that mesh group
        int c = 0;
        for (const MTri& t : room_tris_placed(L->c, E.pieces)) c += t.group == gi;
        return c;
    };
    auto grp_of = [&](int64_t at) {   // the mesh group of the command's line now
        std::vector<uint8_t> b;
        if (!piece_line_bytes(E.script, (uint32_t)at, b)) return 0u;
        return (uint32_t)b[8] | ((uint32_t)b[9] << 8) | ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 24);
    };
    auto text_of = [&](int64_t at) {   // the command's line
        const std::string h = at >= (int64_t)kNewPieceAt ? strfmt("#%u ", (unsigned)(at - (int64_t)kNewPieceAt)) : strfmt("@%04X ", (unsigned)at);
        for (std::string l : text_lines(E.script)) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            const size_t q = l.find_first_not_of(" \t");
            if (q != std::string::npos && l.compare(q, h.size(), h) == 0) return l.substr(q);
        }
        return std::string("(none)");
    };
    auto pf = [](bool b) { return b ? "PASS" : "FAIL"; };
    if (n == 74) {
        pieces_fresh(*L);
        base = E.script;
        auto fit = [&](int i) {
            const json& p = E.pieces[i];
            return p.value("placed", false) && p.value("lead", i) == i && p.value("gi", -1) >= 0 && !p.count("from") && piece_why(*L, {i}, 'X').empty();
        };
        int pa = -1, pb = -1;
        for (int i = 0; i < (int)E.pieces.size(); i++) {
            if (!fit(i)) continue;
            if (E.pieces[i].value("slot", -1) == 1 && pa < 0) pa = i;
            if (E.pieces[i].value("slot", -1) == 5 && pb < 0) pb = i;
        }
        if (pa < 0 || pb < 0 || E.pieces[pa].value("gi", -1) == E.pieces[pb].value("gi", -1)) {   // else any two of different meshes
            pa = pb = -1;
            for (int i = 0; i < (int)E.pieces.size() && pb < 0; i++) {
                if (!fit(i)) continue;
                if (pa < 0) pa = i;
                else if (E.pieces[i].value("gi", -1) != E.pieces[pa].value("gi", -1)) pb = i;
            }
        }
        if (pa < 0 || pb < 0) {
            line("S36: no two placed pieces of different meshes");
            finish();
            return;
        }
        atA = E.pieces[pa].value("at", (int64_t)0);
        atB = E.pieces[pb].value("at", (int64_t)0);
        giA = E.pieces[pa].value("gi", -1);
        giB = E.pieces[pb].value("gi", -1);
        gA = (uint32_t)strtoul(E.pieces[pa].value("group", std::string()).c_str(), nullptr, 16);
        gB = (uint32_t)strtoul(E.pieces[pb].value("group", std::string()).c_str(), nullptr, 16);
        std::vector<MTri> t;
        piece_group(L->c, gA, nullptr, &t);
        nA = (int)t.size();
        piece_group(L->c, gB, nullptr, &t);
        nB = (int)t.size();
        na0 = tris_of(giA);
        nb0 = tris_of(giB);
        line(strfmt("S36: A = %s (group %08X, %d triangles; the view: %d), B = %s (group %08X, %d triangles; the view: %d)",
                    entry_title(*L, E.pieces[pa], 2).c_str(), gA, nA, na0, entry_title(*L, E.pieces[pb], 2).c_str(), gB, nB, nb0));
        for (int i = 0; i < (int)E.pieces.size(); i++) {
            const json& p = E.pieces[i];
            if (!p.value("placed", false) || p.value("lead", i) != i) continue;
            std::string u;
            for (const std::string& s : piece_slot_uses(E.script, p.value("slot", -1))) u += " " + s;
            line(strfmt("  %s: group %s at %d %d %d%s%s", entry_title(*L, p, 2).c_str(), p.value("group", std::string()).c_str(), p.value("x", 0),
                        p.value("y", 0), p.value("z", 0), u.empty() ? "" : "; its slot named by", u.c_str()));
        }
        jump_f_ = L->c.file;   // A picked, as a click on it
        jump_what_ = 2;
        jump_idx_ = pa;
        v3d_.focus((float)E.pieces[pa].value("x", 0), (float)E.pieces[pa].value("y", 0), (float)E.pieces[pa].value("z", 0), 6000);
    }
    if (n == 76) {   // the right button's menu on it
        add_menu_mark_ = true;
        add_menu_req_ = true;
    }
    if (n == 79) snap_path = path_u8(dir / "6_menu.png");
    if (n == 80) {
        pv_close_ = true;
        add_menu_mark_ = false;
    }
    if (n == 83) snap_path = path_u8(dir / "7_panel.png");
    if (n == 84) {
        const bool ok = piece_replace(*L, {idx(atA)}, idx(atB));
        const int a = idx(atA);
        const int ca = tris_of(giA), cb = tris_of(giB);
        const std::string was = a >= 0 ? E.pieces[a].value("was", std::string()) : std::string();
        const int wgi = a >= 0 ? E.pieces[a].value("was_gi", -1) : -1;
        line(strfmt("replace A with B's mesh: %s; %s", ok ? "ok" : "NOT replaced", E.msg.c_str()));
        line("  its line: " + text_of(atA));
        line(strfmt("  the line's group %08X (B's %08X), was %s (gi %d, A's %d); the view: A's mesh %d (%d - %d), B's %d (%d + %d) - %s", grp_of(atA), gB,
                    was.c_str(), wgi, giA, ca, na0, nA, cb, nb0, nB,
                    pf(ok && grp_of(atA) == gB && was == strfmt("%08X", gA) && wgi == giA && ca == na0 - nA && cb == nb0 + nB)));
        s_rep = E.script;
    }
    if (n >= 86 && n < 96) {   // the menu Replace with as the panel opens it (for B: the room's other meshes)
        ImGui::SetNextWindowPos(ImVec2(60, 140));
        if (ImGui::Begin("##prprobe", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                                   ImGuiWindowFlags_NoFocusOnAppearing))
            piece_replace_menu(*L, {idx(atB)});
        ImGui::End();
        if (n == 94) snap_path = path_u8(dir / "8_replace_menu.png");
    }
    if (n == 96) {   // the rest of A's mesh too (the other cut chair)
        std::vector<int> g;
        for (int i = 0; i < (int)E.pieces.size(); i++)
            if (E.pieces[i].value("placed", false) && E.pieces[i].value("lead", i) == i && E.pieces[i].value("gi", -1) == giA) g.push_back(i);
        nrest = (int)g.size();
        const bool ok = g.empty() || piece_replace(*L, g, idx(atB));
        const int ca = tris_of(giA);
        line(strfmt("replace the other %d piece(s) of A's mesh: %s; the view: A's mesh %d triangles - %s", nrest, ok ? "ok" : "NOT replaced", ca,
                    pf(ok && ca == 0)));
    }
    if (n == 100 && nrest) hist_undo();
    if (n == 104 && nrest) line(strfmt("Undo: the script as after the first replace: %s", pf(E.script == s_rep)));
    if (n == 108) {
        const std::set<int> before = piece_slots_taken(*L, true);
        const int b = idx(atB);
        const int bx = b >= 0 ? E.pieces[b].value("x", 0) : 0;
        const bool ok = b >= 0 && piece_dup(*L, {b});
        const int c = edit_sel_;
        atC = c >= 0 && c < (int)E.pieces.size() ? E.pieces[c].value("at", (int64_t)0) : -1;
        const json* e = atC >= (int64_t)kNewPieceAt ? &E.pieces[c] : nullptr;
        line(strfmt("duplicate B: %s; %s", ok ? "ok" : "NOT duplicated", E.msg.c_str()));
        line("  the copy's line: " + text_of(atC));
        if (e) {
            const int sl = e->value("slot", -1);
            line(strfmt("  slot %d (taken before: %s), x %d (B's %d + 600), group %08X (B's %08X), picked alone: %s - %s", sl, before.count(sl) ? "yes" : "no",
                        e->value("x", 0), bx, grp_of(atC), gB, edit_group_.empty() ? "yes" : "no",
                        pf(ok && !before.count(sl) && e->value("x", 0) == bx + 600 && grp_of(atC) == gB && !e->count("from") && edit_group_.empty())));
        } else line("  no copy picked - FAIL");
        s_dup = E.script;
    }
    if (n == 114) snap_path = path_u8(dir / "9_duplicated.png");
    if (n == 116) {
        const int a = idx(atA);
        const int slot = a >= 0 ? E.pieces[a].value("slot", -1) : -1;
        const bool ok = a >= 0 && piece_del(*L, {a});
        const int a2 = idx(atA);
        const json* e = a2 >= 0 ? &E.pieces[a2] : nullptr;
        const RoomLimits r = room_limits(*L, true);
        const std::string ln = text_of(atA);
        const int cb = tris_of(giB);
        const bool kept = piece_slots_taken(*L, true).count(slot) > 0;
        line(strfmt("delete A: %s; %s", ok ? "ok" : "NOT deleted", E.msg.c_str()));
        line("  its line: " + ln);
        if (e) {
            const bool pass = ok && e->value("deleted", false) && e->value("off", false) && !e->value("placed", true) && e->value("was_gi", -1) == giA &&
                              r.err.empty() && kept && ln.find(" 0D 00 00 00 ") != std::string::npos && ln.find("deleted piece:") != std::string::npos &&
                              cb == nb0 + nB;
            line(strfmt("  deleted %d, off %d, placed %d, was_gi %d; the limits: models %d/32%s, slot %d in the build's slots: %s, kept for Restore: %s; "
                        "the view: B's mesh %d (%d + the copy's %d) - %s",
                        (int)e->value("deleted", false), (int)e->value("off", false), (int)e->value("placed", false), e->value("was_gi", -1), r.models,
                        r.err.empty() ? "" : (" - " + r.err).c_str(), slot, r.model_slots.count(slot) ? "yes" : "no", kept ? "yes" : "no", cb, nb0, nB,
                        pf(pass)));
        } else line("  no entry of it - FAIL");
    }
    if (n == 120) snap_path = path_u8(dir / "10_deleted.png");
    if (n == 124) {
        const bool ok = piece_restore(*L, idx(atA));
        line(strfmt("restore A: %s; the script as before the delete: %s; its line: %s", ok ? "ok" : "NOT restored", pf(E.script == s_dup),
                    text_of(atA).c_str()));
    }
    if (n == 128) {   // the copy deleted as its key does it (Del)
        const int c = idx(atC);
        pick_set({c}, c);
        act_ask('X');
    }
    if (n == 132) {
        pieces_fresh(*L);
        line(strfmt("the copy deleted (Del): its line gone: %s; the script as after the replace: %s", idx(atC) < 0 ? "yes" : "NO", pf(E.script == s_rep)));
    }
    if (n == 136) {
        const bool ok = pieces_revert_all(*L);
        line(strfmt("Revert of the panel: %s; the script as at the start: %s", ok ? "ok" : "NOT done", pf(E.script == base)));
        if (E.script != base) {   // where they differ
            const std::vector<std::string> x = text_lines(E.script), y = text_lines(base);
            int shown = 0;
            for (size_t k = 0; k < std::max(x.size(), y.size()) && shown < 6; k++)
                if (k >= x.size() || k >= y.size() || x[k] != y[k]) {
                    line(strfmt("  line %d: now \"%s\", at the start \"%s\"", (int)k + 1, k < x.size() ? x[k].c_str() : "", k < y.size() ? y[k].c_str() : ""));
                    shown++;
                }
        }
    }
    if (n == 140) hist_undo();
    if (n == 144) {
        line(strfmt("Undo: the script as before the Revert: %s", pf(E.script == s_rep)));
        hist_redo();
    }
    if (n == 148) {
        line(strfmt("Redo: the script as at the start again: %s", pf(E.script == base)));
        snap_path = path_u8(dir / "11_reverted.png");
    }
    if (n == 152) finish();
}

// 14.12.2026 (S132): --dino-start-probe <dir> (checks; with --select <room> --item room): a dinosaur added from nothing starts
// unaware (ai 0), a fighter; the raptor's Start (knows at once) kept through its temper and its look picked again; a scene's ai
// 0x80, a fighter again unaware; a game raptor's own ai (1, 2) kept on its look; another kind added unaware, its scene with the
// bit 0x80, again unaware; a raptor made another kind unaware; a roster copy made an ACTOR (enemy_as_actor) unaware; the Actors
// page with the raptor's Start (three pictures: calm, knows, the game's own 2), the Start named by what it does (not "ai N").
// Nothing is saved: the room's enemies are put back as they were
void App::ds_probe() {
    const fs::path dir = u8path(ds_probe_);
    const int n = ++ds_probe_n_;
    static const DiscFile* from = nullptr;
    static json keep;
    static bool dirty_was = false;
    static int t = -1, ri = -1, pass = 0, fail = 0;
    auto line = [&](const std::string& s) { ds_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        (ok ? pass : fail)++;
        line((ok ? "PASS " : "FAIL ") + what);
    };
    auto finish = [&]() {
        line(strfmt("PASS %d, FAIL %d", pass, fail));
        if (FILE* f = fopen(path_u8(dir / "dino_start_probe.txt").c_str(), "w")) {
            fputs(ds_log_.c_str(), f);
            fclose(f);
        }
        ds_probe_n_ = -1000;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n < 40) return;
    if (n == 40) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room) {
            line("no room picked (--select <room> --item room)");
            finish();
            return;
        }
    }
    Loaded* L = from ? load(from) : nullptr;
    if (!L) return;
    RoomEdit& E = L->ed;
    auto ai_of = [](const json& e) { return jint(e, "ai", -1); };
    auto role_of = [](const json& e) { return e.value("role", std::string("-")); };
    if (t < 0) {
        if (!lib_.ready.load()) {   // the kinds of the game (enemy_looks)
            if (n > 40 + 60 * 180) {
                line("the kinds of the game not read in 3 minutes");
                finish();
            }
            return;
        }
        t = n;
        ensure_edit(*L);
        keep = E.enemies;
        dirty_was = E.dirty_enemies;
        const std::vector<EnemyLook> looks = enemy_looks();
        const EnemyLook* rap = nullptr;
        const EnemyLook* other = nullptr;
        for (const EnemyLook& l : looks) {
            if (l.kind == 2 && !rap) rap = &l;
            if (l.kind != 1 && l.kind != 2 && !other) other = &l;
        }
        line(strfmt("room %s: %d enemy records; looks %d (a raptor: %s; another kind: %s)", from->stem.c_str(), (int)E.enemies.size(),
                    (int)looks.size(), rap ? rap->name.c_str() : "none", other ? other->name.c_str() : "none"));
        if (!rap) {
            line("no raptor in the catalog");
            finish();
            return;
        }
        ri = add_any_enemy(*L, *rap, 0, 0, 0);
        check(ai_of(E.enemies[ri]) == 0 && role_of(E.enemies[ri]) == "enemy",
              strfmt("a raptor added from nothing: ai %d, role %s (want 0, enemy: unaware, a fighter)", ai_of(E.enemies[ri]),
                     role_of(E.enemies[ri]).c_str()));
        E.enemies[ri]["ai"] = 1;        // Start: knows at once (as the record's Start writes it)
        E.enemies[ri]["variant"] = 7;   // temper: fierce (as the record's temper writes it)
        check(ai_of(E.enemies[ri]) == 1, "Start: knows at once, then the temper fierce: ai 1 kept");
        enemy_apply_look(*L, E.enemies[ri], *rap, true, 7);   // its look picked again (the record's enemy)
        check(ai_of(E.enemies[ri]) == 1, strfmt("its look picked again: ai %d (want 1, kept)", ai_of(E.enemies[ri])));
        enemy_apply_look(*L, E.enemies[ri], *rap, false, 7);   // role: scene
        check(ai_of(E.enemies[ri]) == 0x80 && role_of(E.enemies[ri]) == "scene",
              strfmt("role scene: ai 0x%X, role %s (want 0x80, scene)", ai_of(E.enemies[ri]), role_of(E.enemies[ri]).c_str()));
        enemy_apply_look(*L, E.enemies[ri], *rap, true, 4);   // role: enemy again
        check(ai_of(E.enemies[ri]) == 0 && role_of(E.enemies[ri]) == "enemy",
              strfmt("role enemy again: ai %d, role %s (want 0, enemy: unaware)", ai_of(E.enemies[ri]), role_of(E.enemies[ri]).c_str()));
        for (int own : {1, 2}) {   // a game raptor's own start (ST401: 1, ST30A: 2) on its look picked again
            json g = E.enemies[ri];
            g.erase("copy_of");
            g["ai"] = own;
            enemy_apply_look(*L, g, *rap, true, 4);
            check(ai_of(g) == own, strfmt("a game raptor's ai %d, its look picked again: ai %d (kept)", own, ai_of(g)));
        }
        if (other) {
            const int oi = add_any_enemy(*L, *other, 600, 0, 0);
            check(ai_of(E.enemies[oi]) == 0 && role_of(E.enemies[oi]) == "enemy",
                  strfmt("%s added from nothing: ai %d, role %s (want 0, enemy)", other->name.c_str(), ai_of(E.enemies[oi]),
                         role_of(E.enemies[oi]).c_str()));
            enemy_apply_look(*L, E.enemies[oi], *other, false, other->full->variant);
            check((ai_of(E.enemies[oi]) & 0x80) != 0 && role_of(E.enemies[oi]) == "scene",
                  strfmt("  its role scene: ai 0x%X, role %s (want the bit 0x80, scene)", ai_of(E.enemies[oi]), role_of(E.enemies[oi]).c_str()));
            enemy_apply_look(*L, E.enemies[oi], *other, true, other->full->variant);
            check(ai_of(E.enemies[oi]) == 0, strfmt("  its role enemy again: ai %d (want 0)", ai_of(E.enemies[oi])));
            json g = E.enemies[ri];
            g["ai"] = 1;
            enemy_apply_look(*L, g, *other, true, other->full->variant);   // a raptor that knows made another kind
            check(ai_of(g) == 0, strfmt("a raptor with ai 1 made %s: ai %d (want 0: a new kind starts unaware)", other->name.c_str(), ai_of(g)));
        } else line("(no other kind in the catalog)");
        json r = {{"op", "59"}, {"kind", 2}, {"variant", 4}, {"model", "0"}, {"motions", "0"}, {"x", 100}, {"z", 200}, {"copy_of", 3}};
        enemy_as_actor(r);
        check(r.value("op", std::string()) == "20" && ai_of(r) == 0,
              strfmt("a roster raptor copied (enemy_as_actor): op %s, ai %d (want 20, 0)", r.value("op", std::string()).c_str(), ai_of(r)));
        for (int k = 0; k < 3; k++)   // the Start's names by what it does (the player 14.12: not "ai 1, ai 2")
            check(raptor_start_name(k).find("ai ") == std::string::npos,
                  strfmt("Start %d named: \"%s\" (want a name, no number)", k, raptor_start_name(k).c_str()));
        check(raptor_start_name(3).find("ai 3") != std::string::npos,
              strfmt("Start 3 (no raptor of the game has it): \"%s\" (want its number shown)", raptor_start_name(3).c_str()));
        keep_view_next_ = true;
        select(Sel{from, K_ENEMIES, -1, -1});
    }
    if (n == t + 6) {   // the added raptor's record open on the Actors page
        edit_sel_ = ri;
        edit_scroll_ = true;
    }
    if (n == t + 24) snap_path = path_u8(dir / "1_raptor_unaware.png");
    if (n == t + 30) E.enemies[ri]["ai"] = 1;
    if (n == t + 44) snap_path = path_u8(dir / "2_raptor_knows.png");
    if (n == t + 46) E.enemies[ri]["ai"] = 2;   // a game raptor's own number (ST30A's)
    if (n == t + 60) snap_path = path_u8(dir / "3_raptor_busy_ai2.png");
    if (n == t + 66) {
        E.enemies = keep;
        E.dirty_enemies = dirty_was;
        edit_sel_ = -1;
        line(strfmt("the room's enemies put back: %d records", (int)E.enemies.size()));
    }
    if (n == t + 72) finish();
}

}  // namespace dc
