// Textures in cells (31.10.2026; player 10.10.2026: "a texture folder picked - on the right a grid of thumbnails (of the room /
// the character), one texture - on the right it alone; the 3D view in the middle does not close"). The grid and one texture are
// the right panel of the 3D view (ui_view.cpp view_3d). A PNG of the texture in the work folder (any size: the game shows it
// instead, convert.cpp convert_textures) is shown in place of the game's picture, with an orange frame.
#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "../deps/stb/stb_image.h"
#include "i18n.h"
#include "ui.h"

namespace dc {

static const ImU32 kModFrame = IM_COL32(232, 128, 48, 255);

// 31.10.2026: up to 8x when the driver has it - walls and floors of the 3D view seen at a slant stay sharp
static float max_aniso() {
    static float a = -1;
    if (a < 0) {
        a = 0;
        if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic")) glGetFloatv(0x84FF, &a);   // MAX_TEXTURE_MAX_ANISOTROPY
        a = std::min(a, 8.0f);
    }
    return a;
}

// smooth - a picture of mods: mip levels (a big picture made small in a cell or far in the 3D view does not shimmer)
static unsigned gl_picture(int w, int h, const void* rgba, bool smooth) {
    unsigned t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (smooth) {
        gl::GenerateMipmap(GL_TEXTURE_2D);
        if (max_aniso() > 1) glTexParameterf(GL_TEXTURE_2D, 0x84FE, max_aniso());   // TEXTURE_MAX_ANISOTROPY
    }
    return t;
}

// the picture is the game's one (size and pixels; transparent ones only by transparency) - as convert.cpp png_same_as_crop
static bool same_as_crop(const unsigned char* px, int w, int h, const TexCrop& c) {
    if (w != c.w() || h != c.h() || c.rgba.size() != (size_t)w * (size_t)h) return false;
    for (size_t i = 0; i < c.rgba.size(); i++) {
        const unsigned char* q = px + i * 4;
        const uint32_t a = c.rgba[i];
        const uint8_t aa = (uint8_t)(a >> 24);
        if (aa == 0 && q[3] == 0) continue;
        if (q[0] != (uint8_t)a || q[1] != (uint8_t)(a >> 8) || q[2] != (uint8_t)(a >> 16) || q[3] != aa) return false;
    }
    return true;
}

static void checker(ImDrawList* dl, ImVec2 a, ImVec2 b, float cell) {
    for (float y = a.y; y < b.y; y += cell)
        for (float x = a.x; x < b.x; x += cell) {
            const int ix = (int)((x - a.x) / cell), iy = (int)((y - a.y) / cell);
            dl->AddRectFilled(ImVec2(x, y), ImVec2(std::min(x + cell, b.x), std::min(y + cell, b.y)),
                              ((ix + iy) & 1) ? IM_COL32(58, 60, 64, 255) : IM_COL32(44, 46, 50, 255));
        }
}

void App::tex_pics_free() {
    v3d_.set_mod_tex({});   // the 3D view lets go of them first
    view_mod_key_.clear();
    for (auto& kv : tex_pics_) if (kv.second.tex) glDeleteTextures(1, &kv.second.tex);
    tex_pics_.clear();
    tex_img_key_.clear();
}

// pictures not shown for a while go (big PNGs of mods would pile up in video memory over many rooms); the 3D view and the
// grid mark theirs used each time they look
void App::tex_pics_gc() {
    if (frame_no % 300 != 0) return;
    for (auto it = tex_pics_.begin(); it != tex_pics_.end();) {
        if ((uint64_t)frame_no - it->second.used > 600) {
            if (it->second.tex) glDeleteTextures(1, &it->second.tex);
            it = tex_pics_.erase(it);
        } else ++it;
    }
}

const App::TexPic& App::tex_game_pic(const TexCrop& c) {
    TexPic& p = tex_pics_["g" + c.hash];
    p.used = (uint64_t)frame_no;
    if (!p.tex && c.w() > 0 && c.h() > 0 && c.rgba.size() == (size_t)c.w() * (size_t)c.h()) {
        p.tex = gl_picture(c.w(), c.h(), c.rgba.data(), false);
        p.w = c.w();
        p.h = c.h();
    }
    return p;
}

// the PNG of this texture in the work folder: next to the owner's model (dnew) or the former place mods\textures\<FILE>\ (dold).
// Looked at again about once a second, read again when the file changed (an editor saved it). budget - pictures still allowed
// to be read in this frame (a room of big pictures comes in over a few frames instead of one long stop)
const App::TexPic* App::tex_mod_pic(const fs::path& dnew, const fs::path& dold, const TexCrop& c, int* budget, std::string* path_out,
                                    const std::string& name) {
    const std::string nm = name.empty() ? c.file_name() : name;
    std::error_code ec;
    fs::path p = dnew / u8path(nm);
    if (!fs::is_regular_file(p, ec)) {
        const fs::path o = dold / u8path(nm);
        if (fs::is_regular_file(o, ec)) p = o;
    }
    if (path_out) *path_out = path_u8(p);
    TexPic& e = tex_pics_["m" + path_u8(p)];
    e.used = (uint64_t)frame_no;
    if (e.checked && (uint64_t)frame_no + 1 - e.checked < 60) return e.changed ? &e : nullptr;
    const auto t = fs::last_write_time(p, ec);
    if (ec) {   // no such file
        if (e.tex) glDeleteTextures(1, &e.tex);
        e = TexPic();
        e.checked = (uint64_t)frame_no + 1;
        e.used = (uint64_t)frame_no;
        return nullptr;
    }
    if (e.checked && t == e.t) { e.checked = (uint64_t)frame_no + 1; return e.changed ? &e : nullptr; }
    if (budget && *budget <= 0) return e.changed ? &e : nullptr;   // later (the old picture, if any, meanwhile)
    if (budget) (*budget)--;
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(path_u8(p).c_str(), &w, &h, &n, 4);
    if (e.tex) glDeleteTextures(1, &e.tex);
    e.tex = 0;
    e.t = t;
    e.checked = (uint64_t)frame_no + 1;
    e.changed = px && !same_as_crop(px, w, h, c);
    if (e.changed) {
        e.tex = gl_picture(w, h, px, true);
        e.w = w;
        e.h = h;
    }
    if (px) stbi_image_free(px);
    return e.changed ? &e : nullptr;
}

// 15.12.2026 (S140, the audit 15.12 A3): an HD pack's folder or archive - over the textures' grid (Import HD pack...) and in the
// Mod menu (Import HD pack), one list
void App::hd_pack_items() {
    const std::string start = hd_pack_.empty() ? set_.base : hd_pack_;
    if (ImGui::MenuItem(T("A folder...", "Папка..."))) {
        std::string p = pick_folder_dialog(win_, T("The HD texture pack's folder", "Папка HD-пака текстур"), start);
        if (!p.empty()) start_hd_import(p, false);
    }
    if (ImGui::MenuItem(T("An archive (zip, rar, 7z)...", "Архив (zip, rar, 7z)..."))) {
        std::string p = pick_archive_dialog(win_, start);
        if (!p.empty()) start_hd_import(p, false);
    }
}

void App::tex_panel(Loaded& L) {
    const DiscFile* f = sel_.f;
    const int part = sel_.a;
    const auto& cr = part_crops(L, part);
    const std::vector<int> own = owned_crops(L, f, part);
    const std::string dir = tex_dir(f, part);
    const bool can_mods = !(set_.mods.empty() && set_.base.empty());
    int budget = shot_path.empty() ? 4 : 1 << 20;   // a checking shot waits for nothing: all at once
    // 07.12.2026 (S108, the player: "the studio should recognize it too, so this pack's display can be turned on in the studio
    // itself"): the picture of mods as the game takes it - the folders of mods, the first that has one wins (tex_layers: the
    // packages that are on - Texture Packs while it is on in Mod packages - and the work folder, then the own files of mods); in
    // each the PNG next to the part's owner or in textures\<FILE>, else under the owner the game finds it by (a texture shared
    // with a model earlier in the tree: Replace puts it there); a folder looked at once a frame, not for every texture
    const std::vector<fs::path> layers = can_mods ? tex_layers() : std::vector<fs::path>();
    std::map<fs::path, bool> dirs;
    auto has_dir = [&](const fs::path& p) {
        auto it = dirs.find(p);
        if (it != dirs.end()) return it->second;
        std::error_code ec;
        return dirs[p] = fs::is_directory(p, ec);
    };
    auto mods_pic = [&](const TexCrop& c, std::string* path_out) -> const TexPic* {
        const OwnerWin* ow = owner_win(c.hash);
        for (const fs::path& r : layers) {
            const fs::path a = r / u8path(tex_home(dir, f, c)), b = r / "textures" / u8path(f->stem);
            if (has_dir(a) || has_dir(b))
                if (const TexPic* p = tex_mod_pic(a, b, c, &budget, path_out)) return p;
            if (!ow || ow->dir.empty() || (ow->dir == dir && ow->name == c.file_name())) continue;
            const fs::path od = r / u8path(ow->dir);
            if (has_dir(od))
                if (const TexPic* p = tex_mod_pic(od, od, c, &budget, path_out, ow->name)) return p;
        }
        return nullptr;
    };
    auto all_req = [&] {
        ExportReq r;
        r.label = T("Textures", "Текстуры");
        for (int k : own) r.textures.push_back({tex_home(dir, f, cr[k]), cr[k]});
        return r;
    };
    auto one_req = [&](int k) {
        ExportReq r;
        r.label = cr[k].file_name();
        r.textures.push_back({tex_home(dir, f, cr[k]), cr[k]});
        return r;
    };
    // 13.11.2026 (S58, the player: "in the room's textures - to set whether a texture is two-sided or not"): a texture of the
    // room's own mesh - Two-sided in this room (roombake.h two_sided_tex: the room's display, in the history, saved by Save into
    // its bake; the game draws the back of every textured polygon of the room with that page and palette, both modes, cutscenes)
    const bool room_tex = L.c.is_room && f && part >= 10000 && part - 10000 < (int)L.c.meshes.size() &&
                          L.c.meshes[part - 10000].kind == "room" && !room_st(f->stem).empty();
    if (room_tex) disp_open(L);
    // 20.11.2026 (S79, the player: "to set apart that in the cutscenes a texture, or all the textures in this room, are one-sided
    // or two-sided... or a particular cutscene picked, and I can say that in this cutscene the textures are see-through, one-sided
    // or two-sided"): whose sides the menu and the boxes set (Sides for) - the room's (play and cutscenes, as before), every
    // cutscene's of the room or one cutscene's of the script (the census, each once; its copies in the script take the same); a
    // cutscene's over every cutscene's, over the room's (roombake.h scene_sides). For a cutscene also All two-sided / All
    // one-sided - every polygon of the room while it runs; the view beside shows the room as in the sides picked
    if (tex_scope_f_ != f) {
        tex_scope_f_ = f;
        tex_scope_.clear();
    }
    if (room_tex && !sfor_probe_.empty() && sfor_probe_n_ >= 0) sidesfor_probe(L);   // --sidesfor-probe <dir> (checks, S106)
    const ScrCensus* C = nullptr;
    if (room_tex && L.c.room.script_size) {
        ensure_edit(L);
        RoomEdit& E = L.ed;
        std::string err;
        if (!E.scn_im_ok && script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, E.scn_im, err)) E.scn_im_ok = true;
        if (scr_census(L) && scr_cen_ && scr_cen_->err.empty()) C = scr_cen_.get();
    }
    const json* SD = !room_tex ? nullptr : tex_scope_.empty() ? &L.ed.disp
                                         : tex_scope_ == "*" ? all_scenes_find(L.ed.disp) : scene_entry_find(L.ed.disp, tex_scope_);
    const std::set<std::pair<uint16_t, uint16_t>> ttex = SD ? two_sided_tex(*SD) : std::set<std::pair<uint16_t, uint16_t>>();
    // 20.11.2026 (S78, the player: "why did you not make in the textures' editor the same switch two-sided and one-sided"): One-sided
    // in this room (roombake.h one_sided_tex) - a texture in one of the two lists at most
    const std::set<std::pair<uint16_t, uint16_t>> otex = SD ? one_sided_tex(*SD) : std::set<std::pair<uint16_t, uint16_t>>();
    const int tall = SD && !tex_scope_.empty() ? tex_all_side(*SD) : 0;   // (S79) a cutscene's All: 1 one-sided, 2 two-sided
    auto scope_in = [&]() {   // (S79) " in this room", " in every cutscene", " in cutscene S0CE4"
        return tex_scope_.empty() ? std::string(" in this room") : tex_scope_ == "*" ? std::string(" in every cutscene") : " in cutscene " + tex_scope_;
    };
    auto scope_tip = [&]() -> std::string {   // (S79) the tips' last lines: whose sides
        if (tex_scope_.empty()) return std::string();
        return tex_scope_ == "*" ? std::string("\n\nNow for every cutscene of the room: while one runs, over the room's and over a polygon's own\n"
                                               "marks (a cutscene's own over it)")
                                 : "\n\nNow for cutscene " + tex_scope_ + " only: while it runs, over every cutscene's, the room's and a polygon's\nown marks";
    };
    auto scene_by = [&](const ScrCensus::Scene& x) {   // what runs it: the room start or its routine (its name - of a run of this room)
        if (x.sub == 0) return std::string("Room start");
        const auto it = scr_.f == f ? scr_.titles.find(x.sub) : scr_.titles.end();
        return strfmt("routine %d", x.sub) + (it != scr_.titles.end() ? "  " + it->second : std::string());
    };
    auto scope_label = [&](const std::string& s) {
        if (s.empty()) return std::string("This room (play and cutscenes)");
        if (s == "*") return std::string("Every cutscene of the room");
        if (C)
            for (const ScrCensus::Scene& x : C->scenes)
                if (x.id == s) return "Cutscene " + x.id + "  " + scene_by(x);
        return "Cutscene " + s;
    };
    auto has_sides = [](const json* e) { return e && (e->contains("two_sided_tex") || e->contains("one_sided_tex") || e->contains("tex_all")); };
    auto scope_ids = [&]() {   // (S79) the cutscene and its copies in the script (the census: the same look, left out of its list)
        std::vector<std::string> v{tex_scope_};
        if (C)
            for (const ScrCensus::Scene& x : C->scenes)
                if (x.id == tex_scope_)
                    for (const auto& t : x.twins) v.push_back(t.first);
        return v;
    };
    auto scope_edit = [&](const std::string& what, auto fn) {   // (S79) an edit of the sides picked
        if (!room_tex) return;
        ensure_edit(L);   // a step of the room's history
        disp_open(L);
        json& D = L.ed.disp;
        if (tex_scope_.empty()) fn(D);
        else if (tex_scope_ == "*") {
            if (json* a = all_scenes_make(D)) fn(*a);
        } else
            for (const std::string& id : scope_ids())
                if (json* e = scene_entry_make(D, id)) fn(*e);
        scene_sides_tidy(D);
        L.ed.hist_next = what + scope_in();
        room_mesh(L, true);   // the view draws its backs at once
    };
    static const char* const kScopeTip =
        "Whose sides the right button's menu and the texture's boxes set:\n"
        "This room - in play and in its cutscenes (as before);\n"
        "Every cutscene of the room - while any of its cutscenes runs;\n"
        "A cutscene - while it runs (its copies in the script too).\n"
        "A cutscene's over every cutscene's, over the room's and over a polygon's own Two-sided or One-sided mark while it runs\n"
        "(the marks are the room's default); only a group's One-sided key in the cutscene is over it. A cutscene also has\n"
        "All two-sided / All one-sided - every polygon of the room while it runs (a texture set for it over its All).\n"
        "None set - the game's own: in Original and in a cutscene with the bars every texture one-sided, only your\n"
        "marks and sides keep a back; elsewhere in Modern see-through, transparent texels, the marking and the list two-sided.\n"
        "The view beside shows the room as in the sides picked (for a cutscene one-sided, as the game draws one with the bars);\n"
        "Edit Mesh with Page through - at a tick of the cutscene. Saved with the room's display (Save); Undo takes it back";
    auto scope_ui = [&]() {   // (S79) Sides for; a cutscene's All
        if (!room_tex) return;
        const std::string was = tex_scope_;
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Sides for");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kScopeTip);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x, 120.0f, 420.0f));
        if (ImGui::BeginCombo("###tscope", scope_label(tex_scope_).c_str(), ImGuiComboFlags_HeightLargest)) {
            const json& D = L.ed.disp;
            if (ImGui::Selectable("This room (play and cutscenes)###tsc_room", tex_scope_.empty())) tex_scope_.clear();
            const std::string ev = std::string("Every cutscene of the room") + (has_sides(all_scenes_find(D)) ? "  - set" : "");
            if (ImGui::Selectable((ev + "###tsc_all").c_str(), tex_scope_ == "*")) tex_scope_ = "*";
            if (C) {
                for (const ScrCensus::Scene& x : C->scenes) {
                    if (x.other) continue;   // (S101) another run of an id listed: the sides are the id's, one item
                    const std::string lb = "Cutscene " + x.id + "  " + scene_by(x) + (has_sides(scene_entry_find(D, x.id)) ? "  - set" : "");
                    if (ImGui::Selectable((lb + "###tsc_" + x.id).c_str(), tex_scope_ == x.id)) tex_scope_ = x.id;
                }
                if (C->scenes.empty()) ImGui::TextDisabled("The script has no cutscene");
            } else
                ImGui::TextDisabled("%s", L.c.room.script_size ? "Counting the cutscenes..." : "The room has no script: no cutscene");
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kScopeTip);
        if (tex_scope_ != was) room_mesh(L, true);   // the view as in the sides picked
        if (tex_scope_.empty()) return;
        const std::string runs = tex_scope_ == "*" ? std::string("any cutscene of the room runs") : "cutscene " + tex_scope_ + " runs";
        bool a2 = tall == 2;   // (on a line of their own: the panel is narrow)
        if (ImGui::Checkbox("All two-sided###tall2", &a2))
            scope_edit(std::string("All textures two-sided ") + (a2 ? "on" : "off"), [&](json& d) { tex_all_side_set(d, a2 ? 2 : 0); });
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("While %s, every polygon of the room has its back drawn - textured or not, the room's, its pieces',\n"
                              "your own, your One-sided marks too; a texture set otherwise for it and a group's One-sided key stay\n"
                              "over it. Clicked again - off",
                              runs.c_str());
        ImGui::SameLine();
        bool a1 = tall == 1;
        if (ImGui::Checkbox("All one-sided###tall1", &a1))
            scope_edit(std::string("All textures one-sided ") + (a1 ? "on" : "off"), [&](json& d) { tex_all_side_set(d, a1 ? 1 : 0); });
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("While %s, every polygon of the room has only its front drawn - textured or not, whatever the game's own\n"
                              "rule makes two-sided, your Two-sided marks too; a texture set otherwise for it stays over it.\n"
                              "Clicked again - off",
                              runs.c_str());
    };
    static const char* const kTwoTip =
        "Every polygon of this room with this texture has its back drawn too - the room's, its pieces', your own:\n"
        "in the studio's views and in the game, both modes and cutscenes. Saved with the room's display (Save);\n"
        "Undo takes it back";
    auto set_two = [&](const TexCrop& c, bool on) {   // (S79) of the sides picked
        scope_edit(strfmt("Texture %s two-sided %s", c.file_name().c_str(), on ? "on" : "off"),
                   [&](json& d) { two_sided_tex_set(d, c.tpage, c.clut, on); });
    };
    static const char* const kOneTip =
        "Every polygon of this room with this texture has only its front drawn - whatever the game's own rule makes two-sided\n"
        "(see-through, transparent texels, the marking, the list): in the studio's views and in the game, both modes and\n"
        "cutscenes. A polygon's own Two-sided mark still draws its back. Saved with the room's display (Save); Undo takes it back";
    auto set_one = [&](const TexCrop& c, bool on) {   // (S78; S79 - of the sides picked)
        scope_edit(strfmt("Texture %s one-sided %s", c.file_name().c_str(), on ? "on" : "off"),
                   [&](json& d) { one_sided_tex_set(d, c.tpage, c.clut, on); });
    };
    // 02.11.2026 (4.2 rest, F12): the face Texture here was asked on - its corners on the page (texel centres) over texture ci
    // shown with its top left at a, sx / sy px a texel of the game; yellow over a dark stroke, inside the clip
    auto face_marks = [&](ImDrawList* dl, const TexCrop& c, int ci, ImVec2 a, float sx, float sy, ImVec2 c0, ImVec2 c1) {
        if (tex_face_.f != f || tex_face_.part != part || tex_face_.crop != ci || tex_face_.n < 3) return;
        ImVec2 pts[4];
        for (int k = 0; k < tex_face_.n && k < 4; k++)
            pts[k] = ImVec2(a.x + (tex_face_.uv[k * 2] - c.u0 + 0.5f) * sx, a.y + (tex_face_.uv[k * 2 + 1] - c.v0 + 0.5f) * sy);
        dl->PushClipRect(c0, c1, true);
        dl->AddPolyline(pts, std::min(tex_face_.n, 4), IM_COL32(10, 11, 14, 220), ImDrawFlags_Closed, 4.0f);
        dl->AddPolyline(pts, std::min(tex_face_.n, 4), IM_COL32(255, 220, 70, 255), ImDrawFlags_Closed, 2.0f);
        dl->PopClipRect();
    };
    // 01.11.2026 (batch1, review: Texture here was one way): back to the room editor it came from - its pick, its line, the
    // camera as it is (Alt+Left, the mouse's back button)
    if (tex_back_.to.f == f && tex_back_.part == part) {
        const bool key = !ImGui::GetIO().WantTextInput && (ImGui::IsKeyChordPressed(ImGuiMod_Alt | ImGuiKey_LeftArrow) || ImGui::IsMouseClicked(3));
        if (ImGui::Button(strfmt(T("< Back to %s###texback", "< Назад в %s###texback"), f->stem.c_str()).c_str()) || key) {
            const TexBack b = tex_back_;
            tex_back_ = TexBack();
            tex_face_ = TexFace();   // 02.11.2026 (4.2 rest, F12): the face's outline goes with Back
            keep_view_next_ = true;
            select(b.to);
            script_sel_ = b.line;
            return;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The room editor, its pick and view (Alt+Left)", "Редактор комнаты, выбранное и вид (Alt+Влево)"));
    }

    // 15.12.2026 (S147, the player: "if the folder has one texture, open it at once, as if the user clicked it - up to this
    // state"): a part with one texture of its own shows it alone straight away, as a click on it does (Replace... and the header's
    // Export then take the texture; the part's own - after < Textures, or the right button on its row in Library). < Textures
    // goes to the grid and it stays there while that grid is picked (tex_grid_keep_: another pick, and it opens again)
    if (sel_.b < 0 && own.size() == 1 && own[0] < (int)cr.size() && lib_.ready.load() && !(sel_ == tex_grid_keep_)) {
        select(Sel{f, K_PTEX, part, own[0]});
        pick_req_ = one_req(own[0]);
        return;
    }
    if (sel_.b >= 0 && sel_.b < (int)cr.size()) {   // one texture
        const TexCrop& c = cr[sel_.b];
        std::string mpath;
        const TexPic* mp = can_mods ? mods_pic(c, &mpath) : nullptr;
        const int at = (int)(std::find(own.begin(), own.end(), sel_.b) - own.begin());
        int go = -1;   // another texture of the grid
        if (ImGui::Button(T("< Textures", "< Текстуры"))) {
            tex_grid_keep_ = Sel{f, K_PTEX, part, -1};   // (S147) its grid stays, one texture or more
            select(Sel{f, K_PTEX, part, -1});
            pick_req_ = all_req();
            return;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("All textures of this model", "Все текстуры этой модели"));
        ImGui::SameLine();
        if (at < (int)own.size()) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%02d / %d", at, (int)own.size());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Left / Right arrow - the previous / next texture", "Стрелки влево / вправо - предыдущая / следующая текстура"));
            ImGui::SameLine();
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !ImGui::GetIO().WantTextInput) {
                if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) && at > 0) go = own[at - 1];
                if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) && at + 1 < (int)own.size()) go = own[at + 1];
            }
        }
        if (mp) {   // the game's picture or the one of mods (what the game shows)
            // 22.12.2026 (S187, the audit: "three switches of the game's and the mod's - one"): the Mods tick of the views (key M)
            mods_switch();
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted((view_mods_ ? strfmt("%dx%d", mp->w, mp->h) : strfmt("%dx%d", c.w(), c.h())).c_str());
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", strfmt("The game's: %dx%d\nThe mod's: %dx%d\n%s", c.w(), c.h(), mp->w, mp->h, mpath.c_str()).c_str());
        } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(strfmt("%dx%d", c.w(), c.h()).c_str());
        }
        if (room_tex) {   // (S58) Two-sided in this room
            ImGui::SameLine();
            bool two = ttex.count({c.tpage, c.clut}) > 0;
            if (ImGui::Checkbox("Two-sided###ttwo", &two)) set_two(c, two);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (kTwoTip + scope_tip()).c_str());
            ImGui::SameLine();   // (S78) One-sided in this room: either box takes the other off
            bool one = otex.count({c.tpage, c.clut}) > 0;
            if (ImGui::Checkbox("One-sided###tone", &one)) set_one(c, one);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (kOneTip + scope_tip()).c_str());
        }
        scope_ui();   // (S79) whose sides the boxes set
        if (go >= 0) {
            select(Sel{f, K_PTEX, part, go});
            pick_req_ = one_req(go);
            return;
        }
        const bool want_mod = mp && view_mods_;
        const std::string want = want_mod ? "m" + mpath + strfmt("|%lld", (long long)mp->t.time_since_epoch().count()) : "g" + c.hash;
        if (want != tex_img_key_) {
            bool ok = false;
            if (want_mod) {
                int w = 0, h = 0, n = 0;
                if (unsigned char* px = stbi_load(mpath.c_str(), &w, &h, &n, 4)) {
                    set_image(w, h, reinterpret_cast<const uint32_t*>(px));
                    stbi_image_free(px);
                    ok = true;
                }
            }
            if (!ok) set_image(c.w(), c.h(), c.rgba.data());
            tex_img_key_ = want;
            img_zoom_ = 0;
        }
        if (want_mod) {   // the frame of a picture of mods around the view
            const ImVec2 a = ImGui::GetCursorScreenPos(), s = ImGui::GetContentRegionAvail();
            ImGui::GetWindowDrawList()->AddRect(a, ImVec2(a.x + s.x, a.y + s.y), kModFrame, 0.0f, 0, 2.0f);
        }
        const ImVec2 v0 = ImGui::GetCursorScreenPos(), vs = ImGui::GetContentRegionAvail();   // where view_image draws
        view_image();
        if (img_w_ > 0 && img_h_ > 0 && img_zoom_ > 0) {   // 02.11.2026 (4.2 rest, F12): its picture as view_image placed it
            const ImVec2 a(v0.x + vs.x * 0.5f + img_x_ - img_w_ * img_zoom_ * 0.5f, v0.y + vs.y * 0.5f + img_y_ - img_h_ * img_zoom_ * 0.5f);
            face_marks(ImGui::GetWindowDrawList(), c, sel_.b, a, img_zoom_ * img_w_ / std::max(1, c.w()), img_zoom_ * img_h_ / std::max(1, c.h()),
                       v0, ImVec2(v0.x + vs.x, v0.y + vs.y));
        }
        return;
    }

    // the grid
    ImGuiIO& io = ImGui::GetIO();
    ImGui::TextDisabled("%s", strfmt(T("%d textures", "Текстур: %d"), (int)own.size()).c_str());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("A click - the texture alone, the right button - Export. Ctrl + wheel - the size of the cells.\n"
                                  "An orange frame - the texture is changed in mods (the game shows that picture).",
                                  "Щелчок - текстура отдельно, правая кнопка - выгрузка. Ctrl + колесо - размер клеток.\n"
                                  "Оранжевая рамка - текстура изменена в mods (игра показывает ту картинку)."));
    if (room_tex) {   // (S58)
        ImGui::SameLine();
        std::string hs = ttex.empty() && otex.empty() && !tall ? std::string("- right button: Two-sided, One-sided") : std::string("-");   // (S78)
        if (!ttex.empty()) hs += strfmt(" two-sided: %d (2S)", (int)ttex.size());
        if (!otex.empty()) hs += strfmt("%s one-sided: %d (1S)", ttex.empty() ? "" : ",", (int)otex.size());
        if (tall) hs += strfmt("%s all %s", ttex.empty() && otex.empty() ? "" : ",", tall == 1 ? "one-sided" : "two-sided");   // (S79)
        if (!tex_scope_.empty()) hs += scope_in();   // (S79)
        ImGui::TextDisabled("%s", hs.c_str());
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The right button on a texture - Two-sided in this room (2S on its cell) or One-sided (1S); the checked\n"
                                    "one again - as the game has it (one-sided in Original and in a cutscene with the bars; elsewhere\n"
                                    "see-through and the like two-sided); the texture alone - its two boxes. Two-sided: its back drawn on every\n"
                                    "polygon of this room with it; One-sided: only their front, whatever the game's own rule makes two-sided\n"
                                    "(a polygon's own Two-sided mark still draws its back); in the studio and in the game");
    }
    {   // 31.10.2026: an HD texture pack of the whole game (hd_import.h) - the same as a folder or an archive dropped on the window
        const char* bh = T("Import HD pack...", "Импорт HD-пака...");
        ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowContentRegionMax().x - ImGui::CalcTextSize(bh).x -
                                                             ImGui::GetStyle().FramePadding.x * 2));
        ImGui::BeginDisabled(job_ != nullptr || !lib_.ready.load());
        if (ImGui::Button(bh)) ImGui::OpenPopup("hd_from");
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", T("Textures of the whole game from an HD pack into the package Third-Party Texture Packs (made\n"
                                      "when missing, turned on), then it is built: the game shows them at once. Mods turns it\n"
                                      "off and on, in the game and in the views here.\n"
                                      "A folder of pictures or its archive (zip, rar, 7z); PNG, JPG, WEBP, DDS, BMP, TGA. The\n"
                                      "studio's names, DuckStation's dumps (texupload-..., texpage-...), pages of the PC version\n"
                                      "(HD\\ST100\\p05.png) or any names - found by the picture. A folder or an archive dropped on\n"
                                      "the window does the same. A newer pack goes over an older one; pictures lying in mods\n"
                                      "itself stay unless you replace them.",
                                      "Текстуры всей игры из HD-пака в пакет Third-Party Texture Packs (создаётся, если его нет,\n"
                                      "и включается), затем сборка: игра сразу их показывает. В окне Пакеты модов он выключается\n"
                                      "и включается - в игре и в видах здесь.\n"
                                      "Папка картинок или её архив (zip, rar, 7z); PNG, JPG, WEBP, DDS, BMP, TGA. Имена\n"
                                      "студии, дампы DuckStation (texupload-..., texpage-...), страницы версии для ПК\n"
                                      "(HD\\ST100\\p05.png) или любые имена - по картинке. Папка или архив, брошенные на окно,\n"
                                      "делают то же. Новый пак ложится поверх прежнего; картинки, что лежат прямо\n"
                                      "в mods, остаются, пока не заменишь."));
        if (ImGui::BeginPopup("hd_from")) {
            hd_pack_items();   // (S140) the same two in the Mod menu
            ImGui::EndPopup();
        }
    }
    scope_ui();   // (S79) whose sides the right button sets
    ImGui::BeginChild("cells",ImVec2(0, 0), ImGuiChildFlags_None, io.KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : 0);
    if (io.KeyCtrl && io.MouseWheel != 0 && ImGui::IsWindowHovered())
        tex_cell_ = std::clamp(tex_cell_ * powf(1.15f, io.MouseWheel), 40.0f, 320.0f);
    const float gap = 6, cs = floorf(tex_cell_);
    const int cols = std::max(1, (int)((ImGui::GetContentRegionAvail().x + gap) / (cs + gap)));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (size_t n = 0; n < own.size(); n++) {
        const int ci = own[n];
        const TexCrop& c = cr[ci];
        if (n % cols) ImGui::SameLine(0, gap);
        ImGui::PushID(ci);
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool click = ImGui::InvisibleButton("cell", ImVec2(cs, cs));
        const bool hov = ImGui::IsItemHovered();
        // 01.11.2026 (STUDIO_REVIEW_1101 4.2.10): the texture Texture here opened the grid on - framed white, scrolled to once
        const bool marked = f == tex_mark_f_ && part == tex_mark_part_ && ci == tex_mark_;
        if (marked && tex_mark_scroll_) { ImGui::SetScrollHereY(0.5f); tex_mark_scroll_ = false; }
        const TexPic* mp = nullptr;
        if (ImGui::IsItemVisible()) {
            mp = can_mods ? mods_pic(c, nullptr) : nullptr;
            const TexPic& gp = tex_game_pic(c);
            const TexPic& show = mp ? *mp : gp;
            // the game's proportions; a small picture of the game by whole pixels
            float s = std::min(cs / std::max(1, c.w()), cs / std::max(1, c.h()));
            if (!mp && s >= 1) s = floorf(s);
            const float w = c.w() * s, h = c.h() * s;
            const ImVec2 a(p0.x + floorf((cs - w) * 0.5f), p0.y + floorf((cs - h) * 0.5f)), b(a.x + w, a.y + h);
            dl->AddRectFilled(p0, ImVec2(p0.x + cs, p0.y + cs), IM_COL32(30, 32, 35, 255));
            checker(dl, a, b, 8);
            if (show.tex) dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)show.tex), a, b);
            if (mp) dl->AddRect(p0, ImVec2(p0.x + cs, p0.y + cs), kModFrame, 0.0f, 0, 2.0f);
            else if (hov) dl->AddRect(p0, ImVec2(p0.x + cs, p0.y + cs), IM_COL32(200, 200, 200, 160));
            if (marked) {   // inside the mods' frame, over a dark stroke (a bright texture)
                dl->AddRect(ImVec2(p0.x + 3, p0.y + 3), ImVec2(p0.x + cs - 3, p0.y + cs - 3), IM_COL32(10, 11, 14, 220), 0.0f, 0, 4.0f);
                dl->AddRect(ImVec2(p0.x + 3, p0.y + 3), ImVec2(p0.x + cs - 3, p0.y + cs - 3), IM_COL32(255, 255, 255, 255), 0.0f, 0, 2.0f);
            }
            face_marks(dl, c, ci, a, s, s, p0, ImVec2(p0.x + cs, p0.y + cs));   // 02.11.2026 (4.2 rest, F12)
            const bool t2 = room_tex && ttex.count({c.tpage, c.clut}) > 0, t1 = room_tex && otex.count({c.tpage, c.clut}) > 0;
            const bool ta = room_tex && !t1 && !t2 && tall > 0;   // (S79) by the cutscene's All: dimmer
            if (t2 || t1 || ta) {   // (S58) two-sided in this room: 2S at the bottom left; (S78) one-sided: 1S, amber
                const bool o = t1 || (ta && tall == 1);
                const char* lb = o ? "1S" : "2S";
                const int al = ta ? 150 : 255;
                const ImVec2 ts = ImGui::CalcTextSize(lb), t0(p0.x + 5, p0.y + cs - 5 - ts.y);
                dl->AddRectFilled(ImVec2(t0.x - 3, t0.y - 1), ImVec2(t0.x + ts.x + 3, t0.y + ts.y + 1), IM_COL32(10, 11, 14, 225), 2.0f);
                dl->AddText(t0, o ? IM_COL32(255, 190, 70, al) : IM_COL32(90, 220, 255, al), lb);
            }
        }
        if (click) {
            select(Sel{f, K_PTEX, part, ci});
            pick_req_ = one_req(ci);
        }
        if (ImGui::BeginPopupContextItem("ctx")) {
            if (room_tex) {   // (S58)
                const bool two = ttex.count({c.tpage, c.clut}) > 0, one = otex.count({c.tpage, c.clut}) > 0;
                if (ImGui::MenuItem(("Two-sided" + scope_in()).c_str(), nullptr, two)) set_two(c, !two);   // (S79) of the sides picked
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (kTwoTip + scope_tip()).c_str());
                if (ImGui::MenuItem(("One-sided" + scope_in()).c_str(), nullptr, one)) set_one(c, !one);   // (S78) either takes the other off
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (kOneTip + scope_tip()).c_str());
                ImGui::Separator();
            }
            export_menu(one_req(ci));
            ImGui::EndPopup();
        }
        if (hov) {
            std::string tip = strfmt("%02d  %dx%d\n%s", (int)n, c.w(), c.h(), c.file_name().c_str());
            if (mp) tip += strfmt(g_lang == LANG_RU ? "\nв mods: %dx%d" : "\nin mods: %dx%d", mp->w, mp->h);
            if (room_tex && ttex.count({c.tpage, c.clut})) tip += "\nTwo-sided" + scope_in();
            if (room_tex && otex.count({c.tpage, c.clut})) tip += "\nOne-sided" + scope_in();   // (S78)
            if (room_tex && tall && !ttex.count({c.tpage, c.clut}) && !otex.count({c.tpage, c.clut}))   // (S79)
                tip += (tall == 1 ? "\nOne-sided by All" : "\nTwo-sided by All") + scope_in();
            ImGui::SetTooltip("%s", tip.c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
}

// ---------------------------------------------------------------- the 3D view with the pictures of mods (31.10.2026)
// the parts the 3D view draws for the selection (build_selection): the picked model or mesh; a room view - the room first,
// then every other mesh and model of the file (its pieces and enemies stand in it)
std::vector<int> App::view_parts(Loaded& L) {
    const FileContent& c = L.c;
    const int nm = (int)c.meshes.size(), na = (int)c.actors.size();
    std::vector<int> v;
    bool room = false;
    switch (sel_.k) {
    case K_MODEL: case K_MOTION:
        if (sel_.a >= 0 && sel_.a < na) v.push_back(sel_.a);
        break;
    case K_MESH: case K_PTEX: {
        const int part = sel_.k == K_MESH ? 10000 + sel_.a : sel_.a;
        if (part >= 0 && part < 10000) { if (part < na) v.push_back(part); }
        else if (part >= 10000 && part - 10000 < nm) {
            if (c.meshes[part - 10000].kind == "room" && c.is_room) room = true;
            else v.push_back(part);
        }
        break;
    }
    case K_COLL: case K_CAMS: case K_TRIGS: case K_CCOLL: case K_LIGHTS:
        if (c.is_room) room = true;
        else if (nm) v.push_back(10000);
        break;
    case K_ENEMIES: case K_ITEMS: case K_DOORS: case K_ZONES: case K_PIECES: case K_SCRIPT:
        room = c.is_room;
        break;
    default:
        break;
    }
    if (room) {
        for (int i = 0; i < nm; i++) if (c.meshes[i].kind == "room") v.push_back(10000 + i);
        for (int i = 0; i < nm; i++) if (c.meshes[i].kind != "room") v.push_back(10000 + i);
        for (int i = 0; i < na; i++) v.push_back(i);
    }
    return v;
}

// where a picture shared with an owner earlier in the tree lies (hd_import.cpp out_place; Export puts it there, Convert all
// finds it by it): the owner's folder and the window as it is in the owner's own file; (S192) another look of a model - its window in its
// own file, under a name taken there - in textures\<FILE>. By the catalog. dir empty - none; nullptr - no catalog yet
const App::OwnerWin* App::owner_win(const std::string& hash) {
    auto it = owner_win_.find(hash);
    if (it != owner_win_.end()) return &it->second;
    if (!lib_.ready.load()) return nullptr;
    OwnerWin w;
    const auto ot = lib_.tex_owner.find(hash);
    if (ot != lib_.tex_owner.end())
        if (const std::vector<LibTex>* tex = lib_.tex_of(ot->second))
            for (const LibTex& t : *tex)
                if (t.hash == hash) {
                    w.dir = t.away ? "textures/" + t.f->stem : owner_dir(lib_, ot->second);
                    w.name = t.name;
                    break;
                }
    return &(owner_win_[hash] = w);
}

// 31.10.2026 (player: "the 3D view with the textures of mods"): the pictures of mods over the windows of the parts the view
// draws, as the game takes them (convert.cpp convert_textures): the PNG next to the part's owner or in textures\<FILE>
// (tex_mod_pic), a picture shared with an owner earlier in the tree - under that owner by its window. Looked at again about
// twice a second and when the view changes; one picture and one owner's file read per frame (a room of big pictures comes in
// over a few frames instead of one long stop)
void App::view_mod_tex(Loaded& L) {
    if (!view_mods_ || (set_.mods.empty() && set_.base.empty())) {
        v3d_.set_mod_tex({});
        view_mod_key_.clear();
        view_mod_n_ = 0;
        return;
    }
    const std::vector<int> parts = view_parts(L);
    std::string key = strfmt("%p", (const void*)sel_.f);
    for (int p : parts) key += strfmt(",%d", p);
    if (key == view_mod_key_ && !view_mod_pending_ && frame_no - view_mod_at_ < 30) return;
    view_mod_key_ = key;
    view_mod_at_ = frame_no;
    view_mod_pending_ = false;
    const bool all = !shot_path.empty() && !slow_mods_;   // a checking shot: all at once
    int budget = all ? 1 << 20 : 1;
    std::vector<View3D::ModTex> mt;
    std::set<std::string> seen;   // a window once (the same one in several parts)
    // 07.12.2026 (S108): the folders of mods as the game takes them, the first that has the picture wins (tex_layers: the
    // packages that are on - Texture Packs too - and the work folder, then the own files of mods); a folder looked at once
    const std::vector<fs::path> layers = tex_layers();
    std::map<fs::path, bool> dirs;
    auto has_dir = [&](const fs::path& p) {
        auto it = dirs.find(p);
        if (it != dirs.end()) return it->second;
        std::error_code ec;
        return dirs[p] = fs::is_directory(p, ec);
    };
    const int n0 = view_mod_n_;
    for (int part : parts) {
        const auto& cr = part_crops(L, part);
        if (cr.empty()) continue;
        const std::string dir = tex_dir(sel_.f, part);
        for (const TexCrop& c : cr) {
            const std::string nm = c.file_name();
            if (c.tpage == 0xFFFF || !seen.insert(nm).second) continue;
            const TexPic* mp = nullptr;
            const OwnerWin* ow = owner_win(c.hash);
            if (!ow) view_mod_pending_ = true;   // no catalog yet: looked at again
            for (const fs::path& r : layers) {
                const fs::path a = r / u8path(tex_home(dir, sel_.f, c)), b = r / "textures" / u8path(sel_.f->stem);
                if (has_dir(a) || has_dir(b)) mp = tex_mod_pic(a, b, c, &budget);
                if (mp) break;
                if (!ow || ow->dir.empty() || (ow->dir == dir && ow->name == nm)) continue;
                const fs::path od = r / u8path(ow->dir);
                if (has_dir(od)) mp = tex_mod_pic(od, od, c, &budget, nullptr, ow->name);
                if (mp) break;
            }
            if (mp && mp->tex) mt.push_back({c.tpage, c.clut, (uint8_t)c.u0, (uint8_t)c.v0, (uint8_t)c.u1, (uint8_t)c.v1, mp->tex});
        }
    }
    if (budget <= 0) view_mod_pending_ = true;
    view_mod_n_ = (int)mt.size();
    v3d_.set_mod_tex(mt);
    if (mods_probe_ && view_mod_n_ != n0) mods_probe_write();   // (S108) the probe's count of pictures follows it
}

// --sidesfor-probe <dir> (checks, S106, 06.12.2026, the review; --select ST10D --item ptex:10000+<the room's mesh>; <dir>\RoomBake -
// the probe's own copy of a RoomBake): the room's Textures in Modern, the views culling and solid - Sides for This room: the view
// beside with the backs of Modern as before (the game's own rule drawn); Sides for Every cutscene of the room: the view beside as
// the game draws a cutscene with the bars (View3D::gamecam_cull: no back of the game's own rule drawn, the Studio's kept).
// sidesfor_probe.txt in <dir> (its lines "S106: ... - ok / BAD"), pictures of the studio (sidesfor_1_room.png,
// sidesfor_2_every_cutscene.png); the sides picked, the view's culling, look and camera back as they were
void App::sidesfor_probe(Loaded& L) {
    const fs::path dir = u8path(sfor_probe_);
    static std::string scope0;
    static bool cull0 = false;
    static int look0 = 0, view0 = -1;
    auto line = [&](const std::string& s) { sfor_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) { line(strfmt("S106: %s - %s", what.c_str(), ok ? "ok" : "BAD")); };
    auto backs = [&](int* r) {   // the backs in the view: r[0] of the game's own rule (r[1] drawn), r[2] of the Studio's (r[3] drawn)
        r[0] = r[1] = r[2] = r[3] = 0;
        const size_t n = std::min(view_tris_.size(), view_fx_.size());
        const std::vector<int8_t> bs = v3d_.back_states(n);
        for (size_t i = 0; i < n; i++) {
            const View3D::TriFx& x = view_fx_[i];
            if (x.ghost || x.one || !(x.two_sided || x.tex_two)) continue;
            const int o = x.two_sided ? 2 : 0;
            r[o]++;
            r[o + 1] += bs[i] == 1 ? 1 : 0;
        }
    };
    auto say = [&](const char* what, const int* r) {
        line(strfmt("%s: the camera %d, culling %s, culls one-sided %s; backs of the game's own rule %d (drawn %d), of the Studio's %d "
                    "(drawn %d)", what, view_cam_, v3d_.culls() ? "on" : "off", v3d_.gamecam_cull ? "yes" : "no", r[0], r[1], r[2], r[3]));
    };
    const int raw = ++sfor_probe_n_;
    if (raw == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        scope0 = tex_scope_;
        cull0 = v3d_.cull;
        look0 = v3d_.look_mode;
        view0 = view_cam_;
        line(strfmt("room %s: the room's Textures (part %d); Sides for at the start: %s; the camera %d", L.c.file ? L.c.file->stem.c_str() : "?",
                    sel_.a, scope0.empty() ? "This room" : scope0.c_str(), view0));
        v3d_.cull = true;   // the backs as the view draws them while it culls
        v3d_.look_mode = View3D::LOOK_SOLID;
        view_cam_ = -1;     // Modern: the studio's own view
        tex_scope_.clear();
        room_mesh(L, true);
        return;
    }
    if (raw == 40) {
        int r[4];
        backs(r);
        say("Sides for This room", r);
        check(sel_.k == K_PTEX && !v3d_.gamecam_cull && r[0] > 0 && r[1] == r[0] && r[3] == r[2],
              "Sides for This room in Modern: the view beside with the backs of Modern as before (the game's own rule drawn)");
        snap_path = path_u8(dir / "sidesfor_1_room.png");
        return;
    }
    if (raw == 42) {
        tex_scope_ = "*";
        room_mesh(L, true);
        return;
    }
    if (raw == 80) {
        int r[4];
        backs(r);
        say("Sides for Every cutscene of the room", r);
        check(sel_.k == K_PTEX && v3d_.gamecam_cull && r[0] > 0 && r[1] == 0 && r[3] == r[2],
              "Sides for Every cutscene: the view beside as the game draws a cutscene with the bars (no back of the game's own rule "
              "drawn, the Studio's kept)");
        snap_path = path_u8(dir / "sidesfor_2_every_cutscene.png");
        return;
    }
    if (raw == 82) {
        tex_scope_ = scope0;
        v3d_.cull = cull0;
        v3d_.look_mode = look0;
        view_cam_ = view0;
        room_mesh(L, true);
        return;
    }
    if (raw == 90) {
        check(tex_scope_ == scope0 && v3d_.cull == cull0 && v3d_.look_mode == look0 && view_cam_ == view0,
              "Sides for, the view's culling, look and camera back as they were");
        if (FILE* fo = fopen(path_u8(dir / "sidesfor_probe.txt").c_str(), "w")) {
            fputs(sfor_log_.c_str(), fo);
            fclose(fo);
        }
        sfor_probe_n_ = -1000;
    }
}

// ---------------------------------------------------------------- 15.12.2026 (S142): All textures
// The player 15.12.2026: "I would like all the textures to be looked at in one place, clicked, and nothing would take me anywhere:
// a library of the textures by filters - the characters, the rooms' textures, all the UI textures and so on". Library > textures:
// the filters above (All and each group with its count), a find (a name, a room, a size); the cells under their owners' names; a
// click picks one here - its picture big on the right with its size and owner, Export and Show in its place beside it, Replace...
// at the top takes it (a picture dropped on the window too). A picture of mods in place of the game's - an orange frame, as the
// grid's. Ctrl + wheel - the size of the cells
static const char* const kTlNames[TL_N][2] = {{"Characters", "Персонажи"}, {"Weapons", "Оружие"}, {"Items", "Предметы"},
                                              {"Rooms", "Комнаты"},         {"Doors", "Переходы"}, {"Screens", "Экраны"},
                                              {"Interface", "Интерфейс"}};

static void tl_center(const char* s) {
    const ImVec2 av = ImGui::GetContentRegionAvail(), ts = ImGui::CalcTextSize(s);
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + std::max(0.0f, (av.x - ts.x) * 0.5f), ImGui::GetCursorPosY() + av.y * 0.45f));
    ImGui::TextDisabled("%s", s);
}

// 15.12.2026 (S144): s cut to w pixels with "..." (the words under a tile, a column of a row)
static std::string tl_fit(const std::string& s, float w) {
    if (w <= 8) return std::string();
    if (ImGui::CalcTextSize(s.c_str()).x <= w) return s;
    const float dots = ImGui::CalcTextSize("...").x;
    size_t lo = 0, hi = s.size();
    while (lo < hi) {   // the longest start that fits before the dots
        const size_t mid = (lo + hi + 1) / 2;
        if (ImGui::CalcTextSize(s.c_str(), s.c_str() + mid).x + dots <= w) lo = mid;
        else hi = mid - 1;
    }
    while (lo > 0 && ((unsigned char)s[lo] & 0xC0) == 0x80) lo--;   // not inside a letter (UTF-8)
    return s.substr(0, lo) + "...";
}

void App::texlib_stop() {
    tl_stop_ = true;
    if (tl_job_ && tl_job_->joinable()) tl_job_->join();
    tl_job_.reset();
    tl_ready_ = false;
    tl_items_.clear();
    tl_pick_ = -1;
    tl_req_of_ = -2;
    tl_req_ = ExportReq();
    if (tl_big_) glDeleteTextures(1, &tl_big_);
    tl_big_ = 0;
    tl_big_of_ = -1;
}

std::string App::texlib_title() {
    if (!tl_ready_.load()) return T("All textures: reading", "Все текстуры: читаю");
    std::string s = strfmt(T("All textures: %d", "Все текстуры: %d"), (int)tl_items_.size());
    if (tl_pick_ >= 0 && tl_pick_ < (int)tl_items_.size()) {
        const TlItem& it = tl_items_[(size_t)tl_pick_];
        s += "  ·  " + it.where + "  ·  " + it.label + strfmt("  ·  %d x %d", it.w, it.h);
    }
    return s;
}

// a texture: its window in its owner's part (the grid's Sel, Replace... and Show in its place take it); a picture of an item or a
// screen: its image; an Interface picture: none (iface_pic_picked says it)
Sel App::texlib_sel() {
    if (!tl_ready_.load() || tl_pick_ < 0 || tl_pick_ >= (int)tl_items_.size()) return Sel();
    const TlItem& it = tl_items_[(size_t)tl_pick_];
    if (!it.ui.empty() || !it.f) return Sel();
    if (it.owner.empty()) return Sel{it.f, K_IMAGE, it.part, -1};
    Loaded* L = load(it.f);
    if (!L) return Sel();
    const auto& cr = part_crops(*L, it.part);
    for (size_t k = 0; k < cr.size(); k++)
        if (cr[k].hash == it.c.hash) return Sel{it.f, K_PTEX, it.part, (int)k};
    return Sel();
}

// 15.12.2026 (S147, the player: the items' and the screens' pictures - "all of it kept in textures"): they are in All textures
// only (Library has no items' files and no screens now); My mod's Show of one of them comes here - the page, that picture picked
// when the list is read (view_texlib)
void App::texlib_show(const DiscFile* f, int part) {
    room_tab_ = false;
    pick_folder(kPageTexLib);
    tl_want_f_ = f;
    tl_want_part_ = part;
}

// 15.12.2026 (S144, the player: "the right button on the textures row - export all the textures; all the weapons' textures, all
// the items'"): what Export takes for these pictures - a texture into its owner's folder under source (as one picked), the items'
// and the screens' pictures with their files (each file once), an Interface picture into source\textures\ui\map (as its Export
// PNG); a PNG there already is kept (yours stays)
ExportReq App::tl_req_of(const std::vector<int>& idx, const std::string& label) {
    ExportReq r;
    r.label = label;
    std::set<const DiscFile*> files;
    for (int i : idx) {
        if (i < 0 || i >= (int)tl_items_.size()) continue;
        const TlItem& it = tl_items_[(size_t)i];
        if (!it.ui.empty()) r.named.push_back({iface_is_icon(it.ui) ? "textures/ui/icons" : "textures/ui/map", it.ui + ".png", it.c});
        else if (!it.owner.empty()) r.textures.push_back({tex_home(owner_dir(lib_, it.owner), it.f, it.c), it.c});
        else if (it.f && files.insert(it.f).second) r.files.push_back(it.f);
    }
    return r;
}

// (S144) the menu of the textures row of Library and of a filter of All textures: Export them all and each filter's (g -1), or
// one filter's (g); the list is read the first time it is asked for (as when the page is opened)
void App::texlib_export_menu(int g) {
    if (!lib_.ready.load()) {
        ImGui::TextDisabled("%s", T("Cataloguing the disc...", "Каталог диска..."));
        return;
    }
    if (!tl_job_) texlib_start();
    if (!tl_ready_.load()) {
        ImGui::TextDisabled("%s", strfmt(T("Reading the textures: %d of %d files", "Читаю текстуры: файлов %d из %d"), tl_done_.load(), tl_total_.load()).c_str());
        return;
    }
    int cnt[TL_N] = {};
    for (const TlItem& it : tl_items_) cnt[it.group]++;
    auto go = [&](int grp, const std::string& label) {
        std::vector<int> idx;
        for (int i = 0; i < (int)tl_items_.size(); i++)
            if (grp < 0 || tl_items_[(size_t)i].group == grp) idx.push_back(i);
        start_export_req(tl_req_of(idx, label));
    };
    const char* tip = "Into source: each texture into its owner's folder, the items' and the screens' pictures with their files, "
                      "the Interface's into textures\\ui\\map. A PNG there already is kept (yours stays)";
    const bool can = job_ == nullptr;
    if (g < 0) {
        if (ImGui::MenuItem(strfmt(T("Export all textures (%d)", "Выгрузить все текстуры (%d)"), (int)tl_items_.size()).c_str(), nullptr, false, can))
            go(-1, "all textures");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        ImGui::Separator();
    }
    for (int k = 0; k < TL_N; k++) {
        if ((g >= 0 && k != g) || !cnt[k]) continue;
        if (ImGui::MenuItem(strfmt(T("Export the %s textures (%d)", "Выгрузить текстуры: %s (%d)"), T(kTlNames[k][0], kTlNames[k][1]), cnt[k]).c_str(),
                            nullptr, false, can))
            go(k, std::string(kTlNames[k][0]) + " textures");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    }
}

void App::view_texlib() {
    if (!lib_.ready.load()) {
        tl_center(T("Cataloguing the disc...", "Каталог диска..."));
        return;
    }
    if (!tl_job_) texlib_start();
    if (!tl_ready_.load()) {
        tl_center(strfmt(T("Reading the textures: %d of %d files", "Читаю текстуры: файлов %d из %d"), tl_done_.load(), tl_total_.load()).c_str());
        return;
    }
    const int n_all = (int)tl_items_.size();
    if (!tl_start_done_) {   // --select page:textures --item tl:<owner>:<n> (checks): the n-th picture of that owner picked
        tl_start_done_ = true;
        const size_t c2 = start_item_.rfind(':');
        if (start_select_ == kPageTexLib && start_item_.rfind("tl:", 0) == 0 && c2 > 3) {
            const std::string w = start_item_.substr(3, c2 - 3);
            int n = atoi(start_item_.c_str() + c2 + 1);
            for (int i = 0; i < n_all; i++)
                if (tl_items_[(size_t)i].where == w && n-- == 0) {
                    tl_pick_ = tl_scroll_to_ = i;
                    break;
                }
        }
    }
    if (tl_want_f_) {   // (S147) texlib_show: that picture picked and in sight - its filter (if one is on), no find hiding it
        for (int i = 0; i < n_all; i++) {
            const TlItem& w = tl_items_[(size_t)i];
            if (w.f != tl_want_f_ || w.part != tl_want_part_ || !w.owner.empty() || !w.ui.empty()) continue;
            tl_pick_ = tl_scroll_to_ = i;
            if (tl_group_ >= 0) tl_group_ = w.group;
            tl_find_[0] = 0;
            tl_top_ = false;
            break;
        }
        tl_want_f_ = nullptr;
    }
    if (tl_pick_ >= n_all) tl_pick_ = -1;
    // what the header's Export takes: the one picked (a texture into its owner's folder under source, a picture - its file)
    auto item_export = [&](const TlItem& it, ExportReq& r) {
        r = ExportReq();
        if (!it.ui.empty()) {   // (S144) an Interface picture: as its Export PNG (source\textures\ui\map\<id>.png)
            r.label = it.ui + ".png";
            r.named.push_back({iface_is_icon(it.ui) ? "textures/ui/icons" : "textures/ui/map", it.ui + ".png", it.c});
        } else if (!it.owner.empty()) {
            r.label = it.c.file_name();
            r.textures.push_back({tex_home(owner_dir(lib_, it.owner), it.f, it.c), it.c});
        } else if (it.ui.empty() && it.f)
            r = item_req(Sel{it.f, K_IMAGE, it.part, -1});
        return r.count() > 0;
    };
    if (tl_req_of_ != tl_pick_) {
        tl_req_of_ = tl_pick_;
        tl_req_ = ExportReq();
        if (tl_pick_ >= 0) item_export(tl_items_[(size_t)tl_pick_], tl_req_);
    }
    int cnt[TL_N] = {};
    for (const TlItem& it : tl_items_) cnt[it.group]++;
    // 15.12.2026 (S144, the player: "make the gallery tiled after all, no strip of tiny pictures; and switchable - a list, tiles";
    // "the tiles' size adjustable, a slider from x1, as now, up to x10"): the view of the page and the size in each, as the player
    // left them (settings.json ui "tl_view", "tl_scale"; checks: DCME_PROBE_TL_VIEW, DCME_PROBE_TL_SCALE)
    static const float kTlBase[2] = {44, 88};   // x1: List's picture, Tiles' cell (S142's)
    if (!tl_view_read_) {
        tl_view_read_ = true;
        if (set_.ui.is_object()) {
            const json& u = set_.ui;
            if (u.contains("tl_view") && u.at("tl_view").is_number_integer()) tl_view_ = u.at("tl_view").get<int>();
            if (u.contains("tl_scale") && u.at("tl_scale").is_array())
                for (size_t k = 0; k < 2 && k < u.at("tl_scale").size(); k++)
                    if (u.at("tl_scale")[k].is_number()) tl_scale_[k] = u.at("tl_scale")[k].get<float>();
        }
        if (const char* pv = shot_path.empty() ? nullptr : getenv("DCME_PROBE_TL_VIEW"))
            if (*pv) tl_view_ = atoi(pv);
        tl_view_ = std::clamp(tl_view_, 0, 1);
        if (const char* ps = shot_path.empty() ? nullptr : getenv("DCME_PROBE_TL_SCALE"))
            if (*ps) tl_scale_[tl_view_] = (float)atof(ps);
        for (int k = 0; k < 2; k++) tl_scale_[k] = std::clamp(tl_scale_[k], 1.0f, 10.0f);
    }
    auto tl_keep = [&] {
        if (!set_.ui.is_object()) set_.ui = json::object();
        set_.ui["tl_view"] = tl_view_;
        set_.ui["tl_scale"] = json::array({tl_scale_[0], tl_scale_[1]});
    };
    // the filters and the find; (S144) the right button on a filter: Export its textures (on All: all of them, or a filter's)
    auto chip = [&](int g, const std::string& label) {
        const bool on = tl_group_ == g;
        const float w = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2 + 6;
        if (ImGui::Selectable((label + strfmt("###tlg%d", g + 1)).c_str(), on, 0, ImVec2(w, 0)) && !on) {
            tl_group_ = g;
            tl_top_ = true;
        }
        // 15.12.2026 (S147, the player: "I never saw in the studio the icons of the weapons, of the ammo - where are they?")
        if (g == TL_ITEMS && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The inventory's pictures of the items - the weapons, the ammo and the rest (ITEM; ITEM2: the\n"
                                      "Ancient costume's weapons and parts), each by its name in the game (Find takes it); the\n"
                                      "item box's textures; (S150) the 12 small icons of the inventory's lists and the weapon switch",
                                      "Картинки предметов инвентаря - оружие, патроны и остальное (ITEM; ITEM2: оружие и детали\n"
                                      "костюма Ancient), у каждой её имя в игре (Найти берёт его); текстуры ящика предмета; 12 малых\n"
                                      "иконок списков инвентаря и смены оружия"));
        else if (g == TL_SCREENS && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The screens' pictures, each by its file (CAPLOGO, LOAD, OMAKE...): Replace takes a PNG of any size",
                                      "Картинки экранов, у каждой её файл (CAPLOGO, LOAD, OMAKE...): Replace берёт PNG любого размера"));
        if (ImGui::BeginPopupContextItem(strfmt("tlgx%d", g + 1).c_str())) {
            texlib_export_menu(g);
            ImGui::EndPopup();
        }
        ImGui::SameLine();
    };
    chip(-1, strfmt("%s %d", T("All", "Все"), n_all));
    for (int g = 0; g < TL_N; g++)
        if (cnt[g]) chip(g, strfmt("%s %d", T(kTlNames[g][0], kTlNames[g][1]), cnt[g]));
    const char* vn[2] = {T("List", "Список"), T("Tiles", "Плитка")};
    const char* szl = T("Size", "Размер");
    const ImGuiStyle& gs = ImGui::GetStyle();
    const float sl_w = 170;
    float vw[2], wr = ImGui::CalcTextSize(szl).x + gs.ItemSpacing.x + sl_w;
    for (int v = 0; v < 2; v++) {
        vw[v] = ImGui::CalcTextSize(vn[v]).x + gs.FramePadding.x * 2 + 6;
        wr += vw[v] + gs.ItemSpacing.x;
    }
    ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x - wr - 16, 120.0f, 280.0f));
    if (ImGui::InputTextWithHint("##tlfind", T("Find: a name, a room, a size", "Найти: имя, комната, размер"), tl_find_, sizeof tl_find_))
        tl_top_ = true;
    // (S144) List, Tiles and the size (x1 .. x10) - at the row's right end
    ImGui::SameLine();
    {
        const float x = ImGui::GetCursorPosX(), x1 = x + ImGui::GetContentRegionAvail().x - wr;
        if (x1 > x) ImGui::SetCursorPosX(x1);
    }
    static const char* const kTlViewTip[2] = {
        "A row a picture: the picture, its owner, its name, its size (on All its filter too)",
        "Tiles across the page, the owner and the size under each"};
    for (int v = 0; v < 2; v++) {
        if (ImGui::Selectable(strfmt("%s###tlv%d", vn[v], v).c_str(), tl_view_ == v, 0, ImVec2(vw[v], 0)) && tl_view_ != v) {
            tl_view_ = v;
            tl_keep();
            if (tl_pick_ >= 0) tl_scroll_to_ = tl_pick_;   // the picked one stays in sight
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kTlViewTip[v]);
        ImGui::SameLine();
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", szl);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(sl_w);
    if (ImGui::SliderFloat("##tlscale", &tl_scale_[tl_view_], 1.0f, 10.0f, "x%.1f")) {
        tl_scale_[tl_view_] = std::clamp(tl_scale_[tl_view_], 1.0f, 10.0f);
        tl_keep();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", tl_view_ ? "The tiles' size: x1 - as before (88 px), up to x10. Ctrl + wheel over them too; Ctrl + click - type it"
                                         : "The pictures' size: x1 - 44 px, up to x10. Ctrl + wheel over them too; Ctrl + click - type it");
    std::string q = tl_find_;
    for (char& ch : q) ch = (char)tolower((unsigned char)ch);
    std::vector<int> shown;
    shown.reserve(tl_items_.size());
    for (int i = 0; i < n_all; i++) {
        const TlItem& it = tl_items_[(size_t)i];
        if (tl_group_ >= 0 && it.group != tl_group_) continue;
        if (!q.empty()) {
            std::string l = it.where + " " + it.label + strfmt(" %dx%d", it.w, it.h);
            for (char& ch : l) ch = (char)tolower((unsigned char)ch);
            if (l.find(q) == std::string::npos) continue;
        }
        shown.push_back(i);
    }
    // a picture of mods for it (a texture of a model, a mesh, a room: next to its owner, as the grid finds it)
    const bool can_mods = !(set_.mods.empty() && set_.base.empty());
    const std::vector<fs::path> layers = can_mods ? tex_layers() : std::vector<fs::path>();
    int budget = shot_path.empty() ? 4 : 1 << 20;
    std::map<fs::path, bool> dirs;
    auto has_dir = [&](const fs::path& p) {
        auto it = dirs.find(p);
        if (it != dirs.end()) return it->second;
        std::error_code ec;
        return dirs[p] = fs::is_directory(p, ec);
    };
    auto mods_pic = [&](const TlItem& it) -> const TexPic* {
        if (it.owner.empty() || !it.f) return nullptr;
        const std::string dir = tex_home(owner_dir(lib_, it.owner), it.f, it.c);
        for (const fs::path& r : layers) {
            const fs::path a = r / u8path(dir), b = r / "textures" / u8path(it.f->stem);
            if (has_dir(a) || has_dir(b))
                if (const TexPic* p = tex_mod_pic(a, b, it.c, &budget)) return p;
        }
        return nullptr;
    };
    // (S144) Export by the right button: the ones found (a find typed), all of the filter (on All: all, or a filter's)
    auto shown_menu = [&] {
        if (*tl_find_) {
            if (ImGui::MenuItem(strfmt(T("Export the %d found", "Выгрузить найденные (%d)"), (int)shown.size()).c_str(), nullptr, false,
                                job_ == nullptr && !shown.empty()))
                start_export_req(tl_req_of(shown, std::string("textures found: ") + tl_find_));
            ImGui::Separator();
        }
        texlib_export_menu(tl_group_);
    };
    ImGuiIO& io = ImGui::GetIO();
    const float side = std::clamp(ImGui::GetContentRegionAvail().x * 0.3f, 260.0f, 480.0f);
    // (S144) its scroll bar always there: the cells' width does not change with it (a pick's row put in sight stays right)
    ImGui::BeginChild("tlcells", ImVec2(std::max(100.0f, ImGui::GetContentRegionAvail().x - side - ImGui::GetStyle().ItemSpacing.x), 0),
                      ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar | (io.KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : 0));
    float& scale = tl_scale_[tl_view_];
    if (io.KeyCtrl && io.MouseWheel != 0 && ImGui::IsWindowHovered()) {   // the slider's size (x1 .. x10)
        scale = std::clamp(scale * powf(1.15f, io.MouseWheel), 1.0f, 10.0f);
        tl_keep();
    }
    if (tl_top_) {
        ImGui::SetScrollY(0);
        tl_top_ = false;
    }
    // (S144) List: a row a picture - the picture, its owner, its name, its size (on All its filter); Tiles: a grid across the page,
    // each tile of the slider's size (x1 - S142's 88 px, up to x10; no wider than the page), under its picture its owner and size
    const bool list = tl_view_ == 0;
    const float lh = ImGui::GetTextLineHeight(), aw = std::max(40.0f, ImGui::GetContentRegionAvail().x);
    const float gap = list ? 2.0f : 8.0f, csz = floorf(kTlBase[tl_view_] * scale);
    const int cols = list ? 1 : std::max(1, (int)((aw + gap) / (csz + gap)));
    const float cw = list ? aw : std::min(csz, aw);                                      // a cell's width
    const float pic = list ? std::min(csz, floorf(aw * 0.6f)) : cw;                      // its picture's square
    const float ch = list ? std::max(pic + 4, lh * 2) : pic + lh * 2 + 8;                // its height
    const float rh = ch + gap;
    const int n = (int)shown.size(), rows = (n + cols - 1) / cols;
    if (tl_scroll_to_ >= 0) {   // a pick made elsewhere (--item tl:...) or the view switched: its row in sight
        for (int k = 0; k < n; k++)
            if (shown[(size_t)k] == tl_scroll_to_) ImGui::SetScrollY(std::max(0.0f, (float)(k / cols) * rh - 40));
        tl_scroll_to_ = -1;
    }
    const ImVec2 o = ImGui::GetCursorPos();
    const float top = ImGui::GetScrollY(), bot = top + ImGui::GetWindowHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 c_txt = ImGui::GetColorU32(ImGuiCol_Text), c_dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImU32 c_pick = IM_COL32(110, 58, 26, 230);   // as a filter picked
    // a list's columns: the owner, the name, the size and (All) the filter
    const float c_x = pic + 14, c_own = std::clamp(aw * 0.26f, 120.0f, 300.0f), c_size = 100, c_grp = tl_group_ < 0 ? 104.0f : 0.0f;
    const float c_name = std::max(60.0f, aw - c_x - c_own - c_size - c_grp - 8);
    for (int r = std::max(0, (int)((top - o.y) / rh)); r < rows; r++) {
        const float ry = o.y + (float)r * rh;
        if (ry > bot) break;
        for (int q = 0; q < cols; q++) {
            const int k = r * cols + q;
            if (k >= n) break;
            const int i = shown[(size_t)k];
            const TlItem& it = tl_items_[(size_t)i];
            ImGui::SetCursorPos(ImVec2(o.x + (float)q * (cw + gap), ry));
            ImGui::PushID(i);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const bool click = ImGui::InvisibleButton("cell", ImVec2(cw, ch));
            const bool hov = ImGui::IsItemHovered(), picked = i == tl_pick_;
            const TexPic* mp = can_mods ? mods_pic(it) : nullptr;
            const TexPic& gp = tex_game_pic(it.c);
            const TexPic& show = mp ? *mp : gp;
            const ImVec2 q0 = list ? ImVec2(p0.x + 2, p0.y + floorf((ch - pic) * 0.5f)) : p0, q1(q0.x + pic, q0.y + pic);
            if (list && (picked || hov)) dl->AddRectFilled(p0, ImVec2(p0.x + cw, p0.y + ch), picked ? c_pick : IM_COL32(255, 255, 255, 20));
            if (!list && picked) dl->AddRectFilled(ImVec2(p0.x, q1.y), ImVec2(p0.x + cw, p0.y + ch), c_pick);   // its words lit
            float s = std::min(pic / (float)std::max(1, it.c.w()), pic / (float)std::max(1, it.c.h()));
            if (!mp && s >= 1) s = floorf(s);
            const float w = it.c.w() * s, h = it.c.h() * s;
            const ImVec2 a(q0.x + floorf((pic - w) * 0.5f), q0.y + floorf((pic - h) * 0.5f)), e(a.x + w, a.y + h);
            dl->AddRectFilled(q0, q1, IM_COL32(30, 32, 35, 255));
            checker(dl, a, e, 8);
            if (show.tex) dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)show.tex), a, e);
            if (mp) dl->AddRect(q0, q1, kModFrame, 0.0f, 0, 2.0f);
            else if (hov && !list) dl->AddRect(q0, q1, IM_COL32(200, 200, 200, 160));
            if (picked && !list) {   // the picked one: white inside the mods' frame, over a dark stroke
                dl->AddRect(ImVec2(q0.x + 3, q0.y + 3), ImVec2(q1.x - 3, q1.y - 3), IM_COL32(10, 11, 14, 220), 0.0f, 0, 4.0f);
                dl->AddRect(ImVec2(q0.x + 3, q0.y + 3), ImVec2(q1.x - 3, q1.y - 3), IM_COL32(255, 255, 255, 255), 0.0f, 0, 2.0f);
            }
            const std::string sz = strfmt("%d x %d", it.w, it.h);
            if (list) {   // its columns on the row's middle line
                const float ty = p0.y + floorf((ch - lh) * 0.5f);
                float x = p0.x + c_x;
                dl->AddText(ImVec2(x, ty), c_txt, tl_fit(it.where, c_own - 10).c_str());
                x += c_own;
                dl->AddText(ImVec2(x, ty), c_dim, tl_fit(it.label, c_name - 10).c_str());
                x += c_name;
                dl->AddText(ImVec2(x, ty), mp ? kModFrame : c_dim, sz.c_str());
                x += c_size;
                if (c_grp > 0) dl->AddText(ImVec2(x, ty), c_dim, tl_fit(T(kTlNames[it.group][0], kTlNames[it.group][1]), c_grp - 6).c_str());
            } else {   // under its picture: its owner, its size (a wide tile: and the file's name)
                // 22.12.2026 (S183, the audit: 148 pictures of items all said "ITEM"): an item's picture - its own name
                dl->AddText(ImVec2(q0.x + 2, q1.y + 4), c_txt, tl_fit(it.group == TL_ITEMS && it.owner.empty() ? it.label : it.where, cw - 4).c_str());
                dl->AddText(ImVec2(q0.x + 2, q1.y + 4 + lh), mp ? kModFrame : c_dim, tl_fit(cw >= 200 ? sz + "  " + it.label : sz, cw - 4).c_str());
            }
            if (click) tl_pick_ = i;
            if (ImGui::BeginPopupContextItem("ctx")) {
                ExportReq r;
                if (item_export(it, r)) export_menu(r);
                else ImGui::TextDisabled("%s", "Interface > Map screen exports it (Export PNG)");
                ImGui::Separator();
                shown_menu();
                ImGui::EndPopup();
            }
            if (hov) {
                std::string tip = it.where + "\n" + it.label + strfmt("\n%d x %d", it.w, it.h);
                if (tl_group_ < 0) tip += std::string("\n") + T(kTlNames[it.group][0], kTlNames[it.group][1]);
                if (mp) tip += strfmt(g_lang == LANG_RU ? "\nв mods: %dx%d" : "\nin mods: %dx%d", mp->w, mp->h);
                ImGui::SetTooltip("%s", tip.c_str());
            }
            ImGui::PopID();
        }
    }
    ImGui::SetCursorPos(ImVec2(o.x, o.y + (float)rows * rh));
    ImGui::Dummy(ImVec2(1, 1));
    if (shown.empty()) ImGui::TextDisabled("%s", T("Nothing found", "Ничего не найдено"));
    if (ImGui::BeginPopupContextWindow("tlbg", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {   // (S144) the free space
        shown_menu();
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    // the picked one, big; its owner and size; Show in its place, Export
    ImGui::SameLine();
    ImGui::BeginChild("tlside", ImVec2(0, 0), ImGuiChildFlags_Borders);
    if (tl_pick_ < 0) {
        hint_line("Click a picture: it is shown here",   // (S187: the wall of text went into the (?))
                  "Yours instead of it: Replace... at the top, or drop a picture on the window\n"
                  "An orange frame: a picture of mods is there\n"
                  "The right button: Export this one, the ones found or a whole filter\n"
                  "Ctrl + wheel: the size");
        // (S144) the ones the page shows, into source (as the right button's)
        ImGui::Spacing();
        ImGui::BeginDisabled(shown.empty() || job_ != nullptr);
        if (ImGui::Button(strfmt(T("Export the %d shown", "Выгрузить показанные (%d)"), (int)shown.size()).c_str()))
            start_export_req(tl_req_of(shown, "textures shown"));
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", "Into source: each texture into its owner's folder, the items' and the screens' pictures with their "
                                    "files, the Interface's into textures\\ui\\map. A PNG there already is kept (yours stays)");
    } else {
        const TlItem& it = tl_items_[(size_t)tl_pick_];
        ImGui::TextUnformatted(it.where.c_str());
        ImGui::TextDisabled("%s", (std::string(T(kTlNames[it.group][0], kTlNames[it.group][1])) + strfmt("  ·  %d x %d", it.w, it.h)).c_str());
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", it.label.c_str());
        ImGui::PopTextWrapPos();
        unsigned tex = 0;
        int tw = 0, th = 0;
        if (it.group == TL_SCREENS && it.f) {   // a screen's picture at its size, read from its file when picked
            if (tl_big_of_ != tl_pick_) {
                if (tl_big_) glDeleteTextures(1, &tl_big_);
                tl_big_ = 0;
                tl_big_of_ = tl_pick_;
                if (Loaded* L = load(it.f))
                    if (it.part >= 0 && it.part < (int)L->c.images.size()) {
                        const ImagePart& im = L->c.images[(size_t)it.part];
                        if (im.w > 0 && im.h > 0 && im.rgba.size() == (size_t)im.w * (size_t)im.h) tl_big_ = gl_picture(im.w, im.h, im.rgba.data(), false);
                    }
            }
            tex = tl_big_;
            tw = it.w;
            th = it.h;
            if (!tex) {   // not read: the small one
                tex = tex_game_pic(it.c).tex;
                tw = it.c.w();
                th = it.c.h();
            }
        } else {
            tex = tex_game_pic(it.c).tex;
            tw = it.c.w();
            th = it.c.h();
        }
        const TexPic* mp = can_mods ? mods_pic(it) : nullptr;
        auto picture = [&](unsigned t, int w, int h, float maxh) {
            const float aw = ImGui::GetContentRegionAvail().x;
            float s = std::min(aw / (float)std::max(1, w), maxh / (float)std::max(1, h));
            if (s >= 1) s = floorf(s);
            const ImVec2 p0 = ImGui::GetCursorScreenPos();
            const ImVec2 a(p0.x + floorf((aw - w * s) * 0.5f), p0.y), b(a.x + w * s, a.y + h * s);
            ImDrawList* d = ImGui::GetWindowDrawList();
            checker(d, a, b, 8);
            if (t) d->AddImage(ImTextureRef((ImTextureID)(intptr_t)t), a, b);
            ImGui::Dummy(ImVec2(aw, h * s));
        };
        const float ph = std::max(120.0f, (ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 3) * (mp ? 0.45f : 0.85f));
        ImGui::Spacing();
        if (mp) ImGui::TextDisabled("%s", T("The game's", "Игры"));
        picture(tex, tw, th, ph);
        if (mp) {
            ImGui::TextColored(ImVec4(0.91f, 0.50f, 0.19f, 1), "%s", strfmt(T("Yours, in mods: %d x %d", "Ваша, в mods: %d x %d"), mp->w, mp->h).c_str());
            picture(mp->tex, mp->w, mp->h, ph);
        }
        ImGui::Spacing();
        // 15.12.2026 (S147): a screen's picture has no other place (Library has no screens) - no button; (S187) an item's: its card
        int item = -1;
        if (it.group == TL_ITEMS && it.owner.empty() && it.ui.empty() && it.f)
            if (Loaded* L = load(it.f))
                if (it.part >= 0 && it.part < (int)L->c.images.size()) item = L->c.images[(size_t)it.part].id;
        if (!it.ui.empty() || !it.owner.empty() || item >= 0) {
            if (ImGui::Button(T("Show in its place", "Показать на месте"))) {
                if (item >= 0) item_show(item);
                else if (!it.ui.empty()) pick_folder(iface_page_of(it.ui));   // (S150) an icon: the icons' page
                else {
                    const Sel s = texlib_sel();
                    select(s.f ? s : Sel{it.f, K_PTEX, it.part, -1});
                }
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", item >= 0 ? "tables - Items with it: its texts, its icon, the rooms with it"
                                        : it.ui.empty() ? "Its owner's page in Library: the model, the mesh or the room with it"
                                        : iface_is_icon(it.ui) ? "Item icons with it picked"
                                                               : "Interface > Map screen with it picked");
            ImGui::SameLine();
        }
        ImGui::BeginDisabled(!tl_req_.count() || job_ != nullptr);
        if (ImGui::Button(T("Export", "Выгрузить"))) start_export_req(ExportReq(tl_req_));
        ImGui::EndDisabled();
        if (!tl_req_.count() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", "Interface > Map screen exports it (Export PNG)");
        ImGui::TextDisabled("%s", T("Replace... at the top takes it", "Replace... вверху берёт её"));
    }
    ImGui::EndChild();
}

}  // namespace dc
