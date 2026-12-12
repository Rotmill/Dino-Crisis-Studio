// 12.11.2026 (S43; the player: "Если нет, то делай. Дорабатывай" - my model instead of Regina's): Replace... with a character
// whose skeleton is its own (other names, arms out, facing the other way, other units): the box of the check offers "Put it on
// the game's bones..." - a window with the game's bones and the joint of the file each takes (found by name, can be changed)
// and Scale to the game's height; Put it in - the glTF retarget.h makes of it goes in place (checked first, as any model).
// --retarget-probe <dir> (checks).
#include <imgui.h>

#include <cctype>
#include <cmath>

#include "export.h"
#include "i18n.h"
#include "ui.h"

namespace dc {

void App::retarget_open(const std::string& file) {
    rt_file_ = file;
    rt_model_ = RtModel();
    rt_map_.clear();
    if (!rep_ref(rt_ref_) || rt_ref_.kind != 0 || rt_ref_.bone_names.empty()) {
        status_ = T("Put on the game's bones: the selection is not a character", "Посадка на кости игры: выбран не персонаж");
        return;
    }
    std::string err;
    if (!rt_read(u8path(file), rt_model_, err)) {
        status_ = std::string(T("Put on the game's bones: the file cannot be read: ", "Посадка на кости игры: файл не читается: ")) + err;
        return;
    }
    rt_map_ = rt_auto(rt_model_, rt_ref_);
    rt_open_ = true;
}

void App::retarget_popup() {
    const char* id = "###retarget";
    if (rt_open_) { ImGui::OpenPopup(id); rt_open_ = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    rt_up_ = ImGui::BeginPopupModal(strfmt("%s%s", T("Put it on the game's bones", "Посадить на кости игры"), id).c_str(), nullptr,
                                    ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    if (!rt_up_) return;
    const int nb = (int)rt_ref_.bone_names.size(), nj = (int)rt_model_.joints.size();
    rt_map_.resize((size_t)nb, -1);
    int taken = 0;
    for (int v : rt_map_) taken += v >= 0 ? 1 : 0;
    ImGui::TextDisabled("%s", path_u8(u8path(rt_file_).filename()).c_str());
    ImGui::TextUnformatted(strfmt(T("%d joint(s), %d triangles; the game's bones with a joint: %d of %d",
                                    "Суставов: %d, треугольников: %d; костей игры с суставом: %d из %d"),
                                  nj, (int)rt_model_.tris, taken, nb).c_str());
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 36);
    ImGui::TextDisabled("%s", T("Each bone of the game moves its joint and the joints below it no bone takes. The model is turned to "
                                "face as the game's, its arms and legs posed as the game's model stands; a new glTF goes in place, "
                                "your file stays as it is.",
                                "Каждая кость игры двигает свой сустав и суставы ниже него, не взятые другой костью. Модель "
                                "поворачивается лицом как у игры, руки и ноги - как стоит модель игры; на место встаёт новый glTF, "
                                "ваш файл не меняется."));
    ImGui::PopTextWrapPos();
    const std::string none = T("(none)", "(нет)");
    if (ImGui::BeginTable("##rtmap", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        for (int b = 0; b < nb; b++) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted(rt_ref_.bone_names[(size_t)b].c_str());
            ImGui::TableSetColumnIndex(1);
            const int cur = rt_map_[(size_t)b];
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 18);
            if (ImGui::BeginCombo(strfmt("##rtj%d", b).c_str(), cur >= 0 && cur < nj ? rt_model_.joints[(size_t)cur].name.c_str() : none.c_str(),
                                  ImGuiComboFlags_HeightLargest)) {
                if (ImGui::Selectable(none.c_str(), cur < 0)) rt_map_[(size_t)b] = -1;
                for (int j = 0; j < nj; j++) {   // by the file's hierarchy, a step in a level
                    ImGui::PushID(j);
                    const RtJoint& jt = rt_model_.joints[(size_t)j];
                    const std::string nm = std::string((size_t)std::min(jt.depth, 10) * 2, ' ') + jt.name;
                    if (ImGui::Selectable(nm.c_str(), cur == j)) rt_map_[(size_t)b] = j;
                    if (cur == j) ImGui::SetItemDefaultFocus();
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
        }
        ImGui::EndTable();
    }
    const float gh = rt_ref_.box ? (rt_ref_.hi[1] - rt_ref_.lo[1]) / 1000.f : 0.f;
    if (gh > 0.f) ImGui::Checkbox(strfmt(T("Scale to the game's height (%.2f m)", "Подогнать под рост модели игры (%.2f м)"), gh).c_str(), &rt_fit_);
    ImGui::Spacing();
    int act = rt_press_;   // --retarget-probe: 1 Put it in, 2 Cancel
    rt_press_ = 0;
    if (primary_button(T("Put it in", "Поставить"), taken > 0)) act = 1;
    ImGui::SameLine();
    if ((ImGui::Button(T("Cancel", "Отмена")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) && !act) act = 2;
    if (act == 1 && taken > 0) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        retarget_apply();
        return;
    }
    if (act == 2) {
        status_ = T("Put on the game's bones: cancelled", "Посадка на кости игры отменена");
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void App::retarget_apply() {
    std::error_code ec;
    std::string stem = path_u8(u8path(rt_file_).stem());
    if (stem.find_first_not_of(". ") == std::string::npos) stem = "model";
    const fs::path base = rt_probe_.empty() ? fs::temp_directory_path(ec) / "DinoCrisisME_Studio" / "retarget" : u8path(rt_probe_) / "rt_out";
    const fs::path dir = base / u8path(stem);
    fs::remove_all(dir, ec);   // what it made of the file last time
    const fs::path out = dir / u8path(stem + "_game.gltf");
    RtResult r;
    std::string err;
    if (!rt_write(rt_model_, rt_ref_, rt_map_, rt_fit_, out, r, err)) {
        status_ = std::string(T("Put on the game's bones: ", "Посадка на кости игры: ")) + err;
        return;
    }
    rt_out_ = path_u8(out);
    rt_note_ = strfmt(T("Put on the game's bones (%d of %d, turned %.0f degrees, x%.3g", "Посажена на кости игры (%d из %d, поворот %.0f градусов, x%.3g"),
                      r.bones, (int)rt_ref_.bone_names.size(), r.turn, r.scale);
    if (r.pictures) rt_note_ += strfmt(T(", %d picture(s)", ", картинок: %d"), r.pictures);
    if (r.missing) rt_note_ += strfmt(T(", %d picture(s) not found", ", не найдено картинок: %d"), r.missing);
    rt_note_ += ")";
    if (!rt_probe_.empty()) rt_log_ += "  " + rt_note_ + ": " + rt_out_ + "\n";
    rep_refresh(true);
    if (rep_.kind != 1) {
        status_ = rt_note_ + T(": the selection has nothing to replace", ": у выбранного нечего заменять");
        return;
    }
    if (!rep_check(rt_out_)) return;   // something off still: the check's box asks (with no offer to put it on the bones again)
    if (replace_apply(rt_out_)) status_ = rt_note_ + ". " + status_ + " (" + rep_chk_.summary + ")";
}

// ---------------------------------------------------------------- --retarget-probe <dir> (checks)
namespace {

bool rt_has(const ModelCheck& c, const char* part) {
    for (auto& l : c.lines)
        if (l.text.find(part) != std::string::npos) return true;
    return false;
}

fs::path rt_find(const fs::path& root, const std::string& name, const std::string& ext) {   // name.ext, else any *.ext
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

bool rt_json(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(std::string(b.begin(), b.end()));
        return true;
    } catch (...) {
        return false;
    }
}

int rt_node(const json& j, const std::string& name) {
    for (size_t i = 0; i < j["nodes"].size(); i++)
        if (j["nodes"][i].value("name", std::string()) == name) return (int)i;
    return -1;
}

const RtJoint* rt_joint(const RtModel& m, const std::string& key) {
    for (auto& jt : m.joints)
        if (jt.key == key) return &jt;
    return nullptr;
}

void rt_box(const RtModel& m, float lo[3], float hi[3]) {
    for (int c = 0; c < 3; c++) { lo[c] = 1e30f; hi[c] = -1e30f; }
    for (auto& p : m.prims)
        for (size_t k = 0; k + 2 < p.pos.size(); k += 3)
            for (int c = 0; c < 3; c++) { lo[c] = std::min(lo[c], p.pos[k + (size_t)c]); hi[c] = std::max(hi[c], p.pos[k + (size_t)c]); }
}

// two files of one model, vertex by vertex (mm): false - not the same vertices
bool rt_apart(const RtModel& a, const RtModel& b, float& most, float& mean) {
    most = mean = 0.f;
    if (a.prims.size() != b.prims.size()) return false;
    double s = 0;
    size_t n = 0;
    for (size_t p = 0; p < a.prims.size(); p++) {
        const auto& pa = a.prims[p].pos;
        const auto& pb = b.prims[p].pos;
        if (pa.size() != pb.size()) return false;
        for (size_t k = 0; k + 2 < pa.size(); k += 3) {
            const float dx = pa[k] - pb[k], dy = pa[k + 1] - pb[k + 1], dz = pa[k + 2] - pb[k + 2];
            const float d = sqrtf(dx * dx + dy * dy + dz * dz) * 1000.f;
            most = std::max(most, d);
            s += d;
            n++;
        }
    }
    mean = n ? (float)(s / (double)n) : 0.f;
    return n > 0;
}

}  // namespace

// With --select CORE.DAT --item model:0 and --mods <a temporary folder>: Regina exported as glTF and FBX and put on the game's
// bones (the same model back); her glTF made a person's export of a rig of its own (Mixamo's names, three joints more, arms
// out, turned 120 degrees, 1.1 times bigger, moved) and put back - against her own vertices; then Replace... with it: the box
// of the check offers it, the window takes 15 of 15 by name, Put it in - in place with nothing to warn about; a file with no
// skin - no offer. retarget_probe.txt and shots in <dir>
void App::retarget_probe() {
    if (rt_probe_step_ >= 100) return;
    if (rt_probe_wait_ > 0) { rt_probe_wait_--; return; }
    const fs::path dir = u8path(rt_probe_);
    std::error_code ec;
    auto log = [&](const std::string& s) { rt_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) rt_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", rt_probe_fail_ ? "RESULT FAIL" : "RESULT OK", rt_probe_fail_));
        write_text(dir / "retarget_probe.txt", rt_log_);
        rt_probe_step_ = 100;
    };
    auto settled = [&] {
        return !job_ && !mod_open_ && mod_after_ == MOD_NONE && !rep_ask_open_ && !rt_open_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    };
    static fs::path mix, noskin;
    static int waited = 0;
    switch (rt_probe_step_) {
    case 0: {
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
        const float gh = (ref.hi[1] - ref.lo[1]) / 1000.f;
        log(strfmt("Regina: %d bones, root %d, %d triangles, %.3f m high", (int)ref.bone_names.size(), ref.root, ref.tris, gh));
        const std::string id = lib_.actors[(size_t)ai].id;
        fs::path f2[2];
        const char* fx[2] = {"ex_gltf", "ex_fbx"};
        for (int k = 0; k < 2; k++) {
            ExportOptions o;
            o.native = false;
            o.model_format = (ModelFormat)k;
            Exporter ex(disc_, dir / fx[k], o, nullptr, false);
            std::vector<int> none;
            check(ex.export_actor(lib_, ai, &none), strfmt("Regina exported as %s", model_format_name((ModelFormat)k)));
            f2[k] = rt_find(dir / fx[k], id, model_format_ext((ModelFormat)k));
        }
        std::string err;
        RtModel og;
        check(rt_read(f2[0], og, err), "her glTF read: " + err);
        log(strfmt("  her glTF: %d joints, %d vertices, %d triangles, %d primitive(s), %d material(s)", (int)og.joints.size(), (int)og.verts,
                   (int)og.tris, (int)og.prims.size(), (int)og.mats.size()));
        auto run = [&](const fs::path& f, const std::string& what) {   // the check of S42 on a file
            ModelCheck c;
            model_check(f, ref, c);
            log("  check of " + what + ": " + c.summary);
            for (auto& l : c.lines) log(std::string(l.warn ? "    ! " : "    - ") + l.text);
            return c;
        };
        auto put = [&](const fs::path& in, const std::string& sub, bool fit, RtModel& got, RtResult& r) {   // read, matched, written
            RtModel m;
            std::string e;
            log("put on the game's bones: " + path_u8(in.filename()) + (fit ? "" : " (not scaled)"));
            if (!rt_read(in, m, e)) { check(false, "read: " + e); return false; }
            const std::vector<int> map = rt_auto(m, ref);
            int taken = 0;
            for (int v : map) taken += v >= 0 ? 1 : 0;
            log(strfmt("  %d joint(s), %d triangles, skinned %d; the game's bones with a joint: %d of %d", (int)m.joints.size(), (int)m.tris,
                       m.skinned ? 1 : 0, taken, (int)ref.bone_names.size()));
            for (size_t b = 0; b < map.size(); b++)
                log("    " + ref.bone_names[b] + " <- " + (map[b] >= 0 ? m.joints[(size_t)map[b]].name : std::string("(none)")));
            check(taken == (int)ref.bone_names.size(), strfmt("all the game's bones found by name (%d)", taken));
            const fs::path out = dir / sub / u8path(path_u8(in.stem()) + "_game.gltf");
            if (!rt_write(m, ref, map, fit, out, r, e)) { check(false, "written: " + e); return false; }
            log(strfmt("  written: %d bones, %d round(s), turned %.2f degrees, x%.6f, %d picture(s), %d not found", r.bones, r.rounds, r.turn,
                       r.scale, r.pictures, r.missing));
            check(r.rounds <= 64, "the turns settled");
            if (!rt_read(out, got, e)) { check(false, "read back: " + e); return false; }
            float lo[3], hi[3];
            rt_box(got, lo, hi);
            log(strfmt("  its box: x %.3f..%.3f, y %.3f..%.3f, z %.3f..%.3f m", lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]));
            const ModelCheck c = run(out, path_u8(out.filename()));
            check(c.read && c.warns == 0 && rt_has(c, "Bones by name: 15 of 15") && rt_has(c, "Rest pose: as the game's") && !c.retarget,
                  "what it made: 15 of 15 bones, the rest pose as the game's, nothing to warn about");
            return true;
        };
        auto joints_apart = [&](const RtModel& a, const RtModel& b) {   // the game's bones of two files (mm)
            float most = 0.f;
            for (const std::string& n : ref.bone_names) {
                const RtJoint* x = rt_joint(a, n);
                const RtJoint* y = rt_joint(b, n);
                if (!x || !y) return 1e9f;
                const float dx = x->p[0] - y->p[0], dy = x->p[1] - y->p[1], dz = x->p[2] - y->p[2];
                most = std::max(most, sqrtf(dx * dx + dy * dy + dz * dz) * 1000.f);
            }
            return most;
        };
        // A: her own glTF - the same model back
        RtModel got;
        RtResult r;
        float most = 0, mean = 0;
        // (each measure before its check: MSVC makes a call's arguments right to left, the line would say the last one's)
        if (put(f2[0], "a_gltf", true, got, r)) {
            const bool same = rt_apart(og, got, most, mean);
            check(same && most < 0.01f, strfmt("her glTF back: vertices apart %.4f mm at most, %.4f mm mean", most, mean));
            const float jd = joints_apart(og, got);
            check(jd < 0.01f, strfmt("her glTF back: bones apart %.4f mm at most", jd));
            check(r.turn < 0.5f && fabsf(r.scale - 1.f) < 0.001f, strfmt("her glTF back: turned %.2f degrees, x%.5f", r.turn, r.scale));
        }
        // B: her FBX
        if (put(f2[1], "b_fbx", true, got, r)) {
            float lo1[3], hi1[3], lo2[3], hi2[3], d = 0.f;
            rt_box(og, lo1, hi1);
            rt_box(got, lo2, hi2);
            for (int c = 0; c < 3; c++) d = std::max(d, std::max(fabsf(lo1[c] - lo2[c]), fabsf(hi1[c] - hi2[c])) * 1000.f);
            check(d < 0.05f, strfmt("her FBX back: its box %.4f mm from her glTF's", d));
            const float jd = joints_apart(og, got);
            check(jd < 0.05f, strfmt("her FBX back: bones apart %.4f mm at most", jd));
            check(got.verts <= og.verts && got.tris == og.tris, strfmt("her FBX back: %d vertices (the equal ones made one), %d triangles (glTF: %d, %d)",
                                                                       (int)got.verts, (int)got.tris, (int)og.verts, (int)og.tris));
        }
        // C: a rig of its own made of her glTF
        json j;
        Bytes bin;
        const bool js = rt_json(f2[0], j) && j.count("buffers") && j["buffers"].size() == 1 && j.count("skins") && j["skins"].size() == 1;
        check(js, "her glTF as JSON: one buffer, one skin");
        if (!js) { finish(); return; }
        check(read_file(f2[0].parent_path() / u8path(j["buffers"][0].value("uri", std::string())), bin), "her .bin");
        std::vector<float> ibm;
        {
            GDoc d;
            std::string e;
            int nc = 0;
            if (d.load(f2[0], e)) d.floats(j["skins"][0]["inverseBindMatrices"].get<int>(), ibm, nc);
        }
        check(ibm.size() == j["skins"][0]["joints"].size() * 16, strfmt("her bind matrices: %d", (int)(ibm.size() / 16)));
        auto add = [&](const char* name, const char* under, float x, float y, float z) {   // a joint more (no weight on it)
            const int p = rt_node(j, under);
            const RtJoint* w = rt_joint(og, under);
            if (p < 0 || !w) { check(false, std::string("a joint under ") + under); return; }
            j["nodes"].push_back({{"name", name}, {"translation", json::array({x, y, z})}});
            const int k = (int)j["nodes"].size() - 1;
            if (!j["nodes"][(size_t)p].count("children")) j["nodes"][(size_t)p]["children"] = json::array();
            j["nodes"][(size_t)p]["children"].push_back(k);
            j["skins"][0]["joints"].push_back(k);
            const float m16[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -(w->p[0] + x), -(w->p[1] + y), -(w->p[2] + z), 1};
            ibm.insert(ibm.end(), m16, m16 + 16);
        };
        add("mixamorig:RightHandIndex1", "hand_r", 0.02f, -0.08f, 0.f);
        add("mixamorig:LeftHandIndex1", "hand_l", -0.02f, -0.08f, 0.f);
        add("mixamorig:HeadTop_End", "head", 0.f, 0.2f, 0.f);
        const char* ren[16][2] = {{"spine", "mixamorig:Spine"}, {"pelvis", "mixamorig:Hips"}, {"head", "mixamorig:Neck"},
                                  {"arm_r_upper", "mixamorig:RightArm"}, {"arm_r_lower", "mixamorig:RightForeArm"}, {"hand_r", "mixamorig:RightHand"},
                                  {"arm_l_upper", "mixamorig:LeftArm"}, {"arm_l_lower", "mixamorig:LeftForeArm"}, {"hand_l", "mixamorig:LeftHand"},
                                  {"leg_r_upper", "mixamorig:RightUpLeg"}, {"leg_r_lower", "mixamorig:RightLeg"}, {"foot_r", "mixamorig:RightFoot"},
                                  {"leg_l_upper", "mixamorig:LeftUpLeg"}, {"leg_l_lower", "mixamorig:LeftLeg"}, {"foot_l", "mixamorig:LeftFoot"},
                                  {"root", "Armature"}};
        int renamed = 0;
        for (auto& rn : ren) {
            const int k = rt_node(j, rn[0]);
            if (k >= 0) { j["nodes"][(size_t)k]["name"] = rn[1]; renamed++; }
        }
        check(renamed == 16, strfmt("Mixamo's names on her nodes (%d of 16)", renamed));
        const float a = 78.7f * 3.14159265f / 180.f;   // the arms out: about Z at the shoulders
        const int kr = rt_node(j, "mixamorig:RightArm"), kl = rt_node(j, "mixamorig:LeftArm");
        if (kr >= 0) j["nodes"][(size_t)kr]["rotation"] = json::array({0.f, 0.f, sinf(a / 2), cosf(a / 2)});
        if (kl >= 0) j["nodes"][(size_t)kl]["rotation"] = json::array({0.f, 0.f, -sinf(a / 2), cosf(a / 2)});
        {   // the whole of it under one node: turned 120 degrees about Y, 1.1 times bigger, moved
            json n = {{"name", "probe_root"}, {"rotation", json::array({0.f, 0.8660254f, 0.f, 0.5f})}, {"scale", json::array({1.1f, 1.1f, 1.1f})},
                      {"translation", json::array({0.3f, 0.05f, -0.2f})}};
            n["children"] = j["scenes"][0]["nodes"];
            j["nodes"].push_back(n);
            j["scenes"][0]["nodes"] = json::array({(int)j["nodes"].size() - 1});
        }
        while (bin.size() % 4) bin.push_back(0);
        const size_t off = bin.size();
        bin.insert(bin.end(), (const uint8_t*)ibm.data(), (const uint8_t*)ibm.data() + ibm.size() * 4);
        j["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", off}, {"byteLength", ibm.size() * 4}});
        j["accessors"].push_back({{"bufferView", (int)j["bufferViews"].size() - 1}, {"componentType", 5126}, {"count", ibm.size() / 16}, {"type", "MAT4"}});
        j["skins"][0]["inverseBindMatrices"] = (int)j["accessors"].size() - 1;
        j["buffers"][0] = {{"uri", "probe_mixamo.bin"}, {"byteLength", bin.size()}};
        mix = f2[0].parent_path() / "probe_mixamo.gltf";
        check(write_file(f2[0].parent_path() / "probe_mixamo.bin", bin.data(), bin.size()) && write_text(mix, j.dump(1)), "probe_mixamo.gltf written");
        {
            const ModelCheck c = run(mix, "probe_mixamo.gltf");
            check(c.warns > 0 && c.retarget, "probe_mixamo.gltf: the check warns and offers to put it on the game's bones");
        }
        if (put(mix, "c_mixamo", true, got, r)) {
            // the arms were turned about Z, back by the shortest arc: their twist about their own line is not in the joints
            // (her arm is 0.2 degrees off square to Z: some 0.24 mm at the hands)
            const bool same = rt_apart(og, got, most, mean);
            check(same && most < 0.5f && mean < 0.1f, strfmt("a rig of its own back: vertices apart from hers %.4f mm at most, %.4f mm mean", most, mean));
            const float jd = joints_apart(og, got);
            check(jd < 0.1f, strfmt("a rig of its own back: bones apart %.4f mm at most", jd));
            check(fabsf(r.turn - 120.f) < 0.05f && fabsf(r.scale - 1.f / 1.1f) < 1e-5f,
                  strfmt("a rig of its own back: turned %.3f degrees (120), x%.6f (%.6f)", r.turn, r.scale, 1.f / 1.1f));
        }
        if (put(mix, "d_mixamo_nofit", false, got, r)) {
            float lo[3], hi[3];
            rt_box(got, lo, hi);
            check(fabsf(r.scale - 1.f) < 1e-6f && fabsf((hi[1] - lo[1]) / gh - 1.1f) < 0.01f,
                  strfmt("not scaled: x%.4f, %.3f m high (1.1 times %.3f)", r.scale, hi[1] - lo[1], gh));
        }
        {   // no skin: the mesh alone
            json n;
            if (rt_json(f2[0], n) && n["nodes"].size() && n["nodes"][0].count("skin")) {
                n["nodes"][0].erase("skin");
                noskin = f2[0].parent_path() / "probe_noskin.gltf";
                write_text(noskin, n.dump(1));
            }
            check(!noskin.empty(), "probe_noskin.gltf written");
        }
        log("Replace... " + path_u8(mix.filename()));
        replace_start(path_u8(mix));
        if (mod_after_ == MOD_REPLACE) {
            log("the box asks the name of the mod (Create and replace)");
            snprintf(mod_name_, sizeof mod_name_, "%s", "Probe Retarget");
            mod_probe_press_ = 1;
        }
        waited = 0;
        rt_probe_step_ = 1;
        rt_probe_wait_ = 4;
        return;
    }
    case 1: {   // the check's box offers it
        waited++;
        if (!rep_ask_up_ && waited < 300) return;
        check(rep_ask_up_ && rep_ask_ == path_u8(mix), "the check's box asks: " + rep_chk_.summary);
        check(rep_chk_.retarget, "the box offers Put it on the game's bones");
        check(mv_model_in(rep_.dir, rep_.id).empty(), "nothing in place while it asks");
        snap_path = path_u8(dir / "1_ask.png");
        rt_probe_step_ = 2;
        rt_probe_wait_ = 3;
        return;
    }
    case 2:
        rep_ask_press_ = 3;
        waited = 0;
        rt_probe_step_ = 3;
        rt_probe_wait_ = 3;
        return;
    case 3: {   // the window
        waited++;
        if (!rt_up_ && waited < 300) return;
        int taken = 0;
        for (int v : rt_map_) taken += v >= 0 ? 1 : 0;
        check(rt_up_, "the window Put it on the game's bones is up");
        check(taken == 15, strfmt("the window: 15 of 15 bones with a joint (%d)", taken));
        snap_path = path_u8(dir / "2_window.png");
        rt_probe_step_ = 4;
        rt_probe_wait_ = 3;
        return;
    }
    case 4:
        rt_press_ = 1;
        rt_probe_step_ = 5;
        rt_probe_wait_ = 3;
        return;
    case 5: {
        if (!settled()) return;
        const fs::path want = rep_.dir / u8path(rep_.id + ".gltf");
        const fs::path made = u8path(rt_out_);
        check(!rt_out_.empty() && fs::is_regular_file(want, ec) && fs::file_size(want, ec) == fs::file_size(made, ec),
              "what it made is in place: " + path_u8(want));
        fs::path bin = made;
        bin.replace_extension(".bin");
        check(fs::is_regular_file(rep_.dir / bin.filename(), ec), "its .bin next to it: " + path_u8(bin.filename()));
        check(status_.find("Put on the game's bones") != std::string::npos && status_.find("Replaced") != std::string::npos &&
                  status_.find("nothing to warn about") != std::string::npos,
              "the status bar: " + status_);
        snap_path = path_u8(dir / "3_in.png");
        log("Replace... " + path_u8(noskin.filename()) + " (no skin)");
        replace_start(path_u8(noskin));
        waited = 0;
        rt_probe_step_ = 6;
        rt_probe_wait_ = 3;
        return;
    }
    case 6: {   // no skin: the box, no offer
        waited++;
        if (!rep_ask_up_ && waited < 300) return;
        check(rep_ask_up_ && rep_ask_ == path_u8(noskin) && !rep_chk_.retarget, "no skin: the box asks, with no offer to put it on the bones");
        rep_ask_press_ = 2;
        rt_probe_step_ = 7;
        rt_probe_wait_ = 3;
        return;
    }
    case 7:
        if (!settled()) return;
        check(status_.find("cancelled") != std::string::npos, "the status bar: " + status_);
        finish();
        return;
    default:
        finish();
        return;
    }
}

}  // namespace dc
