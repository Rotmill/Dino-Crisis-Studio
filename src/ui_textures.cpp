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

void App::tex_panel(Loaded& L) {
    const DiscFile* f = sel_.f;
    const int part = sel_.a;
    const auto& cr = part_crops(L, part);
    const std::vector<int> own = owned_crops(L, f, part);
    const std::string dir = tex_dir(f, part);
    const bool can_mods = !(set_.mods.empty() && set_.base.empty());
    int budget = shot_path.empty() ? 4 : 1 << 20;   // a checking shot waits for nothing: all at once
    int owners = shot_path.empty() ? 2 : 1 << 20;   // 08.11.2026 (S23): the owners' files read in a frame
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
        const OwnerWin* ow = nullptr;
        bool asked = false;
        for (const fs::path& r : layers) {
            const fs::path a = r / u8path(dir), b = r / "textures" / u8path(f->stem);
            if (has_dir(a) || has_dir(b))
                if (const TexPic* p = tex_mod_pic(a, b, c, &budget, path_out)) return p;
            if (!asked) {
                int none = 0;
                ow = owner_win(c.hash, budget > 0 ? &owners : &none);
                asked = true;
            }
            if (!ow) return nullptr;   // the owner not known yet (the owners' files read in this frame): looked at again
            if (ow->dir.empty() || (ow->dir == dir && ow->name == c.file_name())) continue;
            const fs::path od = r / u8path(ow->dir);
            if (has_dir(od))
                if (const TexPic* p = tex_mod_pic(od, od, c, &budget, path_out, ow->name)) return p;
        }
        return nullptr;
    };
    auto all_req = [&] {
        ExportReq r;
        r.label = T("Textures", "Текстуры");
        for (int k : own) r.textures.push_back({dir, cr[k]});
        return r;
    };
    auto one_req = [&](int k) {
        ExportReq r;
        r.label = cr[k].file_name();
        r.textures.push_back({dir, cr[k]});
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

    if (sel_.b >= 0 && sel_.b < (int)cr.size()) {   // one texture
        const TexCrop& c = cr[sel_.b];
        std::string mpath;
        const TexPic* mp = can_mods ? mods_pic(c, &mpath) : nullptr;
        const int at = (int)(std::find(own.begin(), own.end(), sel_.b) - own.begin());
        int go = -1;   // another texture of the grid
        if (ImGui::Button(T("< Textures", "< Текстуры"))) {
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
            if (ImGui::RadioButton(strfmt("%s %dx%d", T("Game", "Игра"), c.w(), c.h()).c_str(), !tex_show_mod_)) tex_show_mod_ = false;
            ImGui::SameLine();
            if (ImGui::RadioButton(strfmt("%s %dx%d", T("Mods", "Моды"), mp->w, mp->h).c_str(), tex_show_mod_)) tex_show_mod_ = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", mpath.c_str());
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
        const bool want_mod = mp && tex_show_mod_;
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
                                      "when missing, turned on), then it is built: the game shows them at once. Mod packages turns it\n"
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
            const std::string start = hd_pack_.empty() ? set_.base : hd_pack_;
            if (ImGui::MenuItem(T("A folder...", "Папка..."))) {
                std::string p = pick_folder_dialog(win_, T("The HD texture pack's folder", "Папка HD-пака текстур"), start);
                if (!p.empty()) start_hd_import(p, false);
            }
            if (ImGui::MenuItem(T("An archive (zip, rar, 7z)...", "Архив (zip, rar, 7z)..."))) {
                std::string p = pick_archive_dialog(win_, start);
                if (!p.empty()) start_hd_import(p, false);
            }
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
// finds it by it): the owner's folder and the window as it is in the owner's own file. dir empty - none; nullptr - not looked
// up yet (the owner's file is read for its window, budget - files still allowed in this frame)
const App::OwnerWin* App::owner_win(const std::string& hash, int* budget) {
    auto it = owner_win_.find(hash);
    if (it != owner_win_.end()) return &it->second;
    if (!lib_.ready.load()) return nullptr;
    OwnerWin w;
    auto ot = lib_.tex_owner.find(hash);
    if (ot != lib_.tex_owner.end() && ot->second.size() > 1) {
        const std::string& o = ot->second;
        const int i = atoi(o.c_str() + 1);
        const std::vector<LibTex>* tex = nullptr;
        const DiscFile* rf = nullptr;
        if (o[0] == 'a' && i >= 0 && i < (int)lib_.actors.size()) { tex = &lib_.actors[i].tex; rf = lib_.actors[i].at.f; }
        else if (o[0] == 'm' && i >= 0 && i < (int)lib_.meshes.size()) { tex = &lib_.meshes[i].tex; rf = lib_.meshes[i].at.f; }
        else if (o[0] == 'r')
            for (auto& r : lib_.rooms) if (r.f && r.f->stem == o.substr(1)) { tex = &r.tex; rf = r.f; }
        if (tex && rf) {
            if (budget && *budget <= 0) return nullptr;
            if (budget) (*budget)--;
            for (const LibTex& t : *tex) {
                if (t.hash != hash || t.f != rf) continue;
                Loaded* L = load(rf);
                if (!L) break;
                for (const TexCrop& k : part_crops(*L, t.part))
                    if (k.hash == hash) { w.dir = owner_dir(lib_, o); w.name = k.file_name(); break; }
                if (!w.dir.empty()) break;
            }
        }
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
    int budget = all ? 1 << 20 : 1, owners = all ? 1 << 20 : 1;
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
            const OwnerWin* ow = nullptr;
            bool asked = false;
            for (const fs::path& r : layers) {
                const fs::path a = r / u8path(dir), b = r / "textures" / u8path(sel_.f->stem);
                if (has_dir(a) || has_dir(b)) mp = tex_mod_pic(a, b, c, &budget);
                if (mp) break;
                if (!asked) {
                    int none = 0;   // its own picture may be waiting for the budget: no owner's file read for it in this frame
                    ow = owner_win(c.hash, budget > 0 ? &owners : &none);
                    asked = true;
                    if (!ow) view_mod_pending_ = true;
                }
                if (!ow) break;   // the owner not known yet: looked at again
                if (ow->dir.empty() || (ow->dir == dir && ow->name == nm)) continue;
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

}  // namespace dc
