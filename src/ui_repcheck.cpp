// 12.11.2026 (S42; the player: "Если нет, то делай. Дорабатывай" - my model instead of Regina's, a room changed in Blender):
// Replace... checks a model before it goes in place of the game's (modelcheck.h). Nothing to warn about - it goes in at once,
// the check said in the status bar; something off - a box with what the game will make of it: Replace anyway or Cancel.
// --repcheck-probe <dir> (checks).
#include <imgui.h>

#include <cctype>

#include "export.h"
#include "i18n.h"
#include "ui.h"

namespace dc {

bool App::rep_ref(ModelRef& ref) {   // 12.11.2026 (S43): the check's and the window Put it on the game's bones
    ref = ModelRef();
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    if (!L) return false;
    const Sel s = grid_owner(sel_);   // 15.12.2026 (S141): a part's grid of textures, none picked - the part (Library's one row)
    if (s.k == K_MODEL && s.a >= 0 && s.a < (int)L->c.actors.size()) {
        model_ref_actor(L->c.actors[(size_t)s.a], ref);
        return true;
    }
    if (s.k == K_MESH && s.a >= 0 && s.a < (int)L->c.meshes.size()) {
        const MeshPart& m = L->c.meshes[(size_t)s.a];
        model_ref_mesh(m, std::max(1, (int)m.hdrs.size()), ref);   // a part of the game's model a key (Library::names_text)
        return true;
    }
    return false;
}

bool App::rep_check(const std::string& file) {
    rep_chk_ = ModelCheck();
    ModelRef ref;
    if (!rep_ref(ref)) return true;   // no game's model to check it against: as before
    model_check(u8path(file), ref, rep_chk_);
    if (!rep_probe_.empty() || !rc_probe_.empty() || !rt_probe_.empty()) {   // the probes: every line in their log
        std::string& lg = !rt_probe_.empty() ? rt_log_ : !rc_probe_.empty() ? rc_log_ : rep_log_;
        lg += "  " + rep_chk_.summary + "\n";
        for (auto& l : rep_chk_.lines) lg += std::string(l.warn ? "    ! " : "    - ") + l.text + "\n";
    }
    if (!rep_chk_.warns || !rep_probe_.empty()) return true;   // the probe of S23 goes on as it did
    rep_ask_ = file;
    rep_ask_open_ = true;
    return false;
}

void App::rep_check_popup() {
    const char* id = "###repcheck";
    if (rep_ask_open_) { ImGui::OpenPopup(id); rep_ask_open_ = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    rep_ask_up_ = ImGui::BeginPopupModal(strfmt("%s%s", T("Replace: what the game will make of it", "Замена: что из этого сделает игра"), id).c_str(),
                                         nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    if (!rep_ask_up_) return;
    ImGui::TextDisabled("%s", path_u8(u8path(rep_ask_).filename()).c_str());
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34);
    for (auto& l : rep_chk_.lines) {
        if (l.warn) ImGui::TextColored(ImVec4(0.95f, 0.62f, 0.30f, 1), "%s", l.text.c_str());
        else ImGui::TextUnformatted(l.text.c_str());
    }
    // 12.11.2026 (S43): a character with joints of its own - they can be put on the game's bones (not what that made again)
    const bool offer = rep_chk_.retarget && rep_ask_ != rt_out_;
    if (offer)
        ImGui::TextDisabled("%s", T("Its skeleton can be put on the game's bones: each bone of the game takes a joint of the file, "
                                    "the model is turned, posed and scaled as the game's, and a new glTF goes in place.",
                                    "Его скелет можно посадить на кости игры: каждая кость игры берёт сустав файла, модель "
                                    "поворачивается, встаёт в позу и рост модели игры, и на место идёт новый glTF."));
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    int act = rep_ask_press_;   // the probes: 1 Replace anyway, 2 Cancel, 3 Put it on the game's bones...
    rep_ask_press_ = 0;
    if (offer) {
        if (primary_button(T("Put it on the game's bones...", "Посадить на кости игры..."), true)) act = 3;
        ImGui::SameLine();
        if (ImGui::Button(T("Replace anyway", "Заменить всё равно"))) act = 1;
    } else if (primary_button(T("Replace anyway", "Заменить всё равно"), true)) {
        act = 1;
    }
    ImGui::SameLine();
    if ((ImGui::Button(T("Cancel", "Отмена")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) && !act) act = 2;
    const std::string f = rep_ask_;
    if (act == 1) {
        rep_ask_.clear();
        ImGui::CloseCurrentPopup();
        rep_refresh(true);
        if (rep_.kind == 1 && replace_apply(f)) {
            status_ += " (" + rep_chk_.summary + ")";
            if (f == rt_out_ && !rt_note_.empty()) status_ = rt_note_ + ". " + status_;
        }
    } else if (act == 2) {
        rep_ask_.clear();
        status_ = std::string(T("Replace: cancelled (", "Замена отменена (")) + rep_chk_.summary + ")";
        ImGui::CloseCurrentPopup();
    } else if (act == 3 && offer) {
        rep_ask_.clear();
        ImGui::CloseCurrentPopup();
        retarget_open(f);
    }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------- --repcheck-probe <dir> (checks)
namespace {

bool rc_has(const ModelCheck& c, const char* part) {
    for (auto& l : c.lines)
        if (l.text.find(part) != std::string::npos) return true;
    return false;
}

fs::path rc_find(const fs::path& root, const std::string& name, const std::string& ext) {   // name.ext, else any *.ext
    std::error_code ec;
    fs::path any;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string x = path_u8(it->path().extension());
        for (auto& c : x) c = (char)tolower((unsigned char)c);
        if (x != ext) continue;
        if (upper(path_u8(it->path().stem())) == upper(name)) return it->path();
        if (any.empty()) any = it->path();
    }
    return any;
}

bool rc_json(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(std::string(b.begin(), b.end()));
        return true;
    } catch (...) {
        return false;
    }
}

// the scene's roots under one new node (a person's export with its own root: scaled, turned)
void rc_wrap(json& j, const json& xf) {
    json n = xf;
    n["name"] = "probe_root";
    n["children"] = j["scenes"][0]["nodes"];
    j["nodes"].push_back(n);
    j["scenes"][0]["nodes"] = json::array({(int)j["nodes"].size() - 1});
}

int rc_node(const json& j, const std::string& name) {
    for (size_t i = 0; i < j["nodes"].size(); i++)
        if (j["nodes"][i].value("name", std::string()) == name) return (int)i;
    return -1;
}

}  // namespace

// With --select CORE.DAT --item model:0 and --mods <a temporary folder>: Regina exported as glTF, FBX and OBJ, files made from
// her glTF the way a person gets them wrong (other bone names, no skin, 100 times bigger, Z up, facing back), each checked; a
// room's body the same way (group_03 named Group_03, group_02 with no mesh, a mesh outside the parts, group_99, 100 times
// bigger, the OBJ in the game's own coordinates); then Replace...: the box for a file with warnings - Cancel leaves nothing,
// Replace anyway puts it in place - and the studio's own glTF goes in with no box. repcheck_probe.txt and shots in <dir>
void App::repcheck_probe() {
    if (rc_probe_step_ >= 100) return;
    if (rc_probe_wait_ > 0) { rc_probe_wait_--; return; }
    const fs::path dir = u8path(rc_probe_);
    std::error_code ec;
    auto log = [&](const std::string& s) { rc_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) rc_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", rc_probe_fail_ ? "RESULT FAIL" : "RESULT OK", rc_probe_fail_));
        write_text(dir / "repcheck_probe.txt", rc_log_);
        rc_probe_step_ = 100;
    };
    auto settled = [&] { return !job_ && !mod_open_ && mod_after_ == MOD_NONE && !rep_ask_open_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup); };
    auto run = [&](const fs::path& f, const ModelRef& ref, const std::string& what) {   // one file checked, its lines logged
        ModelCheck c;
        log(what + ": " + path_u8(f.filename()));
        model_check(f, ref, c);
        log("  " + c.summary);
        for (auto& l : c.lines) log(std::string(l.warn ? "    ! " : "    - ") + l.text);
        return c;
    };
    auto variant = [&](const fs::path& from, const std::string& name, const std::function<bool(json&)>& change) {
        json j;
        if (!rc_json(from, j) || !change(j)) return fs::path();
        const fs::path to = from.parent_path() / u8path(name + ".gltf");   // next to it: its .bin and pictures where it names them
        write_text(to, j.dump(1));
        return to;
    };
    static fs::path own;     // Regina's glTF of the studio
    static fs::path wrong;   // ... with no skin (the box asks)
    static int waited = 0;
    switch (rc_probe_step_) {
    case 0: {   // the files and their checks
        if (!sel_.f || !lib_.ready.load() || job_ || built_ != sel_) return;
        Loaded* L = load(sel_.f);
        check(sel_.k == K_MODEL && L && sel_.a >= 0 && sel_.a < (int)L->c.actors.size() && L->c.actors[(size_t)sel_.a].kind == "regina",
              "the selection is Regina (" + sel_.f->name + strfmt(" model:%d)", sel_.a));
        int ai = -1;
        for (size_t i = 0; i < lib_.actors.size() && ai < 0; i++) {
            const LibActor& a = lib_.actors[i];
            bool here = a.at.f == sel_.f && a.at.part == sel_.a;
            for (auto& p : a.also) here = here || (p.f == sel_.f && p.part == sel_.a);
            if (here) ai = (int)i;
        }
        check(ai >= 0, "her place in the catalog");
        if (ai < 0 || !L) { finish(); return; }
        ModelRef ref;
        model_ref_actor(L->c.actors[(size_t)sel_.a], ref);
        log(strfmt("Regina: %d bones, root %d, %d triangles, box %.0f x %.0f x %.0f mm", (int)ref.bone_names.size(), ref.root, ref.tris,
                   ref.hi[0] - ref.lo[0], ref.hi[1] - ref.lo[1], ref.hi[2] - ref.lo[2]));
        const std::string id = lib_.actors[(size_t)ai].id;
        fs::path f3[3];
        const char* fx[3] = {"ex_gltf", "ex_fbx", "ex_obj"};
        for (int k = 0; k < 3; k++) {
            ExportOptions o;
            o.native = false;
            o.model_format = (ModelFormat)k;
            Exporter ex(disc_, dir / fx[k], o, nullptr, false);
            std::vector<int> none;
            check(ex.export_actor(lib_, ai, &none), strfmt("Regina exported as %s", model_format_name((ModelFormat)k)));
            f3[k] = rc_find(dir / fx[k], id, model_format_ext((ModelFormat)k));
        }
        own = f3[0];
        ModelCheck c = run(f3[0], ref, "Regina, the studio's glTF");
        check(c.read && c.warns == 0 && rc_has(c, "Bones by name: 15 of 15") && rc_has(c, "Rest pose: as the game's"),
              "her glTF: 15 of 15 bones, the rest pose as the game's, nothing to warn about");
        c = run(f3[1], ref, "Regina, the studio's FBX");
        check(c.read && c.warns == 0 && rc_has(c, "Bones by name: 15 of 15"), "her FBX (ufbx, the game's options): 15 of 15 bones, nothing to warn about");
        c = run(f3[2], ref, "Regina, the studio's OBJ");
        check(c.read && c.warns == 1 && rc_has(c, "No skin"), "her OBJ: only that it has no skin");
        if (own.empty()) { finish(); return; }
        const fs::path names = variant(own, "probe_names", [](json& j) {   // a skeleton of other names (Joint0 ...)
            if (!j.count("skins") || j["skins"].empty()) return false;
            int k = 0;
            for (auto& jn : j["skins"][0]["joints"]) j["nodes"][(size_t)jn.get<int>()]["name"] = strfmt("Joint%d", k++);
            return true;
        });
        c = run(names, ref, "other bone names");
        check(rc_has(c, "Bones by name: 0 of 15") && rc_has(c, "of the weight is on joints the game does not know"), "other bone names: none of hers, the weight to the root");
        wrong = variant(own, "probe_noskin", [](json& j) {
            for (auto& n : j["nodes"]) n.erase("skin");
            return true;
        });
        c = run(wrong, ref, "no skin");
        check(rc_has(c, "No skin"), "no skin: moved as one piece");
        c = run(variant(own, "probe_big", [](json& j) { rc_wrap(j, {{"scale", {100, 100, 100}}}); return true; }), ref, "100 times bigger");
        check(rc_has(c, "times bigger"), "100 times bigger: the units");
        c = run(variant(own, "probe_zup", [](json& j) { rc_wrap(j, {{"rotation", {-0.70710678, 0, 0, 0.70710678}}}); return true; }), ref, "Z up");
        check(rc_has(c, "whole skeleton is turned") || rc_has(c, "rest pose is not the game's") || rc_has(c, "longest side"), "Z up: turned against the game's");
        c = run(variant(own, "probe_back", [](json& j) { rc_wrap(j, {{"rotation", {0, 1, 0, 0}}}); return true; }), ref, "facing back");
        check(rc_has(c, "Right and left are the other way round"), "facing back: right and left the other way round");
        // a room's body: the first room of 4 parts or more
        const DiscFile* rf = nullptr;
        int mi = -1, tried = 0;
        for (auto& f : disc_.files) {
            if (f.cat != "rooms" || tried >= 60) continue;
            tried++;
            Loaded* R = load(&f);
            if (!R) continue;
            for (size_t i = 0; i < R->c.meshes.size() && mi < 0; i++)
                if (R->c.meshes[i].kind == "room" && R->c.meshes[i].hdrs.size() >= 4) mi = (int)i;
            if (mi >= 0) { rf = &f; break; }
        }
        check(rf != nullptr, "a room of 4 parts or more" + (rf ? ": " + rf->name : std::string()));
        if (rf) {
            const MeshPart& m = load(rf)->c.meshes[(size_t)mi];
            ModelRef rr;
            model_ref_mesh(m, (int)m.hdrs.size(), rr);
            int kept = 0;
            for (int t : rr.group_tris) kept += t > 0 ? 1 : 0;
            log(strfmt("%s: %d parts (%d with triangles), %d triangles", rf->name.c_str(), rr.groups, kept, rr.tris));
            fs::path r3[3];
            const char* rx[3] = {"rx_gltf", "rx_fbx", "rx_obj"};
            for (int k = 0; k < 3; k++) {
                ExportOptions o;
                o.native = false;
                o.room_part = "mesh";
                o.model_format = (ModelFormat)k;
                Exporter ex(disc_, dir / rx[k], o, nullptr, false);
                check(ex.export_file(*rf), strfmt("its body exported as %s", model_format_name((ModelFormat)k)));
                r3[k] = rc_find(dir / rx[k], rf->stem, model_format_ext((ModelFormat)k));
            }
            c = run(r3[0], rr, "the room, the studio's glTF");
            check(c.read && c.warns == 0 && rc_has(c, "Parts: "), "its glTF: the parts group_NN, nothing to warn about");
            c = run(r3[1], rr, "the room, the studio's FBX");
            check(c.read && c.warns == 0, "its FBX (ufbx): nothing to warn about");
            c = run(r3[2], rr, "the room, the studio's OBJ");
            check(c.read && c.warns == 0, "its OBJ (ufbx, objects group_NN): nothing to warn about");
            const fs::path native = r3[0].empty() ? fs::path() : r3[0].parent_path() / u8path(rf->stem + ".obj");
            if (fs::is_regular_file(native, ec)) {
                c = run(native, rr, "the OBJ in the game's own coordinates (next to the glTF)");
                check(c.warns > 0, "that OBJ is not for Replace...: warned");
            }
            if (!r3[0].empty()) {
                c = run(variant(r3[0], "probe_Group", [](json& j) {
                    const int n = rc_node(j, "group_03");
                    if (n < 0) return false;
                    j["nodes"][(size_t)n]["name"] = "Group_03";
                    return true;
                }), rr, "group_03 named Group_03");
                check(rc_has(c, "Names close to group_NN") && rc_has(c, "No group_03"), "Group_03: not the game's name, its part stays the game's");
                c = run(variant(r3[0], "probe_gone", [](json& j) {
                    const int n = rc_node(j, "group_02");
                    if (n < 0) return false;
                    j["nodes"][(size_t)n].erase("mesh");
                    return true;
                }), rr, "group_02 with no mesh");
                check(rc_has(c, "No group_02"), "group_02 with no mesh: its part stays the game's");
                c = run(variant(r3[0], "probe_outside", [](json& j) {
                    j["nodes"].push_back({{"name", "Cube"}, {"mesh", 0}});
                    j["scenes"][0]["nodes"].push_back((int)j["nodes"].size() - 1);
                    return true;
                }), rr, "a mesh outside the parts");
                check(rc_has(c, "outside group_00"), "a mesh outside the parts: not shown");
                c = run(variant(r3[0], "probe_g99", [](json& j) {
                    j["nodes"].push_back({{"name", "group_99"}, {"mesh", 0}});
                    j["scenes"][0]["nodes"].push_back((int)j["nodes"].size() - 1);
                    return true;
                }), rr, "group_99");
                check(rc_has(c, "not used"), "group_99: the model has no such part");
                c = run(variant(r3[0], "probe_big", [](json& j) { rc_wrap(j, {{"scale", {100, 100, 100}}}); return true; }), rr, "the room 100 times bigger");
                check(rc_has(c, "times bigger"), "the room 100 times bigger: the units");
            }
        }
        // Replace... with the file that has no skin: the box of the mod's name first (a temporary mods folder), then the check's box
        check(!wrong.empty(), "a file for the box: " + path_u8(wrong.filename()));
        if (wrong.empty()) { finish(); return; }
        log("Replace... " + path_u8(wrong.filename()));
        replace_start(path_u8(wrong));
        if (mod_after_ == MOD_REPLACE) {
            log("the box asks the name of the mod (Create and replace)");
            snprintf(mod_name_, sizeof mod_name_, "%s", "Probe Check");
            mod_probe_press_ = 1;
        }
        waited = 0;
        rc_probe_step_ = 1;
        rc_probe_wait_ = 4;
        return;
    }
    case 1: {   // the check's box is up
        waited++;
        if (!rep_ask_up_ && waited < 300) return;
        check(rep_ask_up_ && rep_ask_ == path_u8(wrong), "the box asks before it goes in: " + rep_chk_.summary);
        check(mv_model_in(rep_.dir, rep_.id).empty(), "nothing in place while it asks");
        snap_path = path_u8(dir / "1_ask.png");
        rc_probe_step_ = 2;
        rc_probe_wait_ = 3;
        return;
    }
    case 2: {   // Cancel
        rep_ask_press_ = 2;
        rc_probe_step_ = 3;
        rc_probe_wait_ = 3;
        return;
    }
    case 3: {
        if (!settled()) return;
        check(!rep_ask_up_ && rep_ask_.empty(), "Cancel closed the box");
        check(mv_model_in(rep_.dir, rep_.id).empty(), "Cancel: nothing in place");
        check(status_.find("cancelled") != std::string::npos, "the status bar: " + status_);
        log("Replace... " + path_u8(wrong.filename()) + " again");
        replace_start(path_u8(wrong));
        waited = 0;
        rc_probe_step_ = 4;
        rc_probe_wait_ = 3;
        return;
    }
    case 4: {   // Replace anyway
        waited++;
        if (!rep_ask_up_ && waited < 300) return;
        check(rep_ask_up_, "the box asks again");
        rep_ask_press_ = 1;
        rc_probe_step_ = 5;
        rc_probe_wait_ = 3;
        return;
    }
    case 5: {
        if (!settled()) return;
        const fs::path want = rep_.dir / u8path(rep_.id + ".gltf");
        check(fs::is_regular_file(want, ec) && fs::file_size(want, ec) == fs::file_size(wrong, ec), "Replace anyway: it is in place: " + path_u8(want));
        check(status_.find("Replaced") != std::string::npos && status_.find(rep_chk_.summary) != std::string::npos, "the status bar: " + status_);
        snap_path = path_u8(dir / "2_anyway.png");
        log("Replace... " + path_u8(own.filename()) + " (the studio's own)");
        replace_start(path_u8(own));
        waited = 0;
        rc_probe_step_ = 6;
        rc_probe_wait_ = 3;
        return;
    }
    case 6: {   // nothing to warn about: in at once
        if (!settled()) return;
        const fs::path want = rep_.dir / u8path(rep_.id + ".gltf");
        check(!rep_ask_up_ && rep_ask_.empty(), "the studio's own glTF: no box");
        check(fs::is_regular_file(want, ec) && fs::file_size(want, ec) == fs::file_size(own, ec), "it is in place: " + path_u8(want));
        check(status_.find("nothing to warn about") != std::string::npos, "the status bar: " + status_);
        snap_path = path_u8(dir / "3_own.png");
        rc_probe_step_ = 7;
        rc_probe_wait_ = 2;
        return;
    }
    default:
        finish();
        return;
    }
}

}  // namespace dc
