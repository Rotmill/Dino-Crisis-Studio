// Вьюпорт по типу выбранного: 3D (меш, модель с движением, коллизия, камеры, триггеры), картинка, звук, видео, таблицы.
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>

#include "i18n.h"
#include "pieces.h"
#include "placement.h"
#include "script.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

// ---------------------------------------------------------------- накладка комнаты
void room_overlay(const RoomInfo& r, int mask, std::vector<float>& L) {
    auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1, float cr, float cg, float cb) {
        L.insert(L.end(), {x0, y0, z0, cr, cg, cb, x1, y1, z1, cr, cg, cb});
    };
    if (mask & 1) {
        for (int row = 0; row < 17; row++) {
            for (auto& f : r.coll.floors[row]) {
                if (!f.sx || !f.sz) continue;
                float xs[4] = {(float)f.x, (float)f.x + f.sx, (float)f.x + f.sx, (float)f.x};
                float zs[4] = {(float)f.z, (float)f.z, (float)f.z + f.sz, (float)f.z + f.sz};
                float hs[4] = {(float)f.h[0], (float)f.h[1], (float)f.h[3], (float)f.h[2]};
                for (int k = 0; k < 4; k++) seg(xs[k], hs[k] - 5, zs[k], xs[(k + 1) % 4], hs[(k + 1) % 4] - 5, zs[(k + 1) % 4], 0.25f, 0.95f, 0.35f);
            }
            for (auto& w : r.coll.walls[row]) {
                float xs[4] = {(float)w.x, (float)w.x + w.sx, (float)w.x + w.sx, (float)w.x};
                float zs[4] = {(float)w.z, (float)w.z, (float)w.z + w.sz, (float)w.z + w.sz};
                for (int k = 0; k < 4; k++) {
                    seg(xs[k], -5, zs[k], xs[(k + 1) % 4], -5, zs[(k + 1) % 4], 1.0f, 0.3f, 0.25f);
                    seg(xs[k], -900, zs[k], xs[(k + 1) % 4], -900, zs[(k + 1) % 4], 1.0f, 0.3f, 0.25f);
                    seg(xs[k], -5, zs[k], xs[k], -900, zs[k], 1.0f, 0.3f, 0.25f);
                }
            }
        }
    }
    if (mask & 2) {
        for (auto& cam : r.cameras) {
            const uint8_t* p = cam.raw;
            for (int k = 0; k < 4; k++) {
                int a = k, b = (k + 1) % 4;
                seg(s16(p + 4 + a * 4), -12, s16(p + 6 + a * 4), s16(p + 4 + b * 4), -12, s16(p + 6 + b * 4), 0.35f, 0.65f, 1.0f);
            }
            seg(s16(p + 52), s16(p + 54), s16(p + 56), s16(p + 44), s16(p + 46), s16(p + 48), 0.55f, 0.85f, 1.0f);
        }
    }
    if (mask & 4) {
        for (auto& t : r.triggers) {
            const uint8_t* p = t.raw;
            for (int k = 0; k < 4; k++) {
                int a = k, b = (k + 1) % 4;
                seg(s16(p + a * 4), -18, s16(p + 2 + a * 4), s16(p + b * 4), -18, s16(p + 2 + b * 4), 1.0f, 0.85f, 0.2f);
                seg(s16(p + a * 4), -18, s16(p + 2 + a * 4), s16(p + a * 4), -700, s16(p + 2 + a * 4), 1.0f, 0.85f, 0.2f);
            }
        }
    }
}

const float* role_color(int role) {
    static const float col[3][3] = {{1.0f, 0.25f, 0.85f}, {0.25f, 0.95f, 0.75f}, {0.75f, 0.62f, 1.0f}};   // (01.11.2026: violet lighter)
    return col[role >= 0 && role < 3 ? role : 0];
}

void placement_overlay(const json& arr, int what, std::vector<float>& L, const float* color) {
    auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1, float cr, float cg, float cb) {
        L.insert(L.end(), {x0, y0, z0, cr, cg, cb, x1, y1, z1, cr, cg, cb});
    };
    // (01.11.2026, review: items were the yellow of the mark under the mouse - orange now)
    static const float col[4][3] = {{1.0f, 0.25f, 0.85f}, {1.0f, 0.55f, 0.15f}, {0.35f, 0.8f, 1.0f}, {0.75f, 0.75f, 0.75f}};
    const float* c = color ? color : col[what & 3];
    for (auto& e : arr) {
        if (what == 0) {
            if (!e.count("x") || !e.count("z")) continue;   // op 59 — место берётся из ростера этапа
            float x = e["x"].get<int>(), y = e.value("y", 0), z = e["z"].get<int>();
            float a = e.value("rotation", 0) * 6.2831853f / 4096.0f;
            seg(x, y, z, x, y - 1800, z, c[0], c[1], c[2]);
            for (int k = 0; k < 12; k++) {   // круг 400 мм у ног
                float a0 = k * 0.5235988f, a1 = (k + 1) * 0.5235988f;
                seg(x + 400 * cosf(a0), y - 5, z + 400 * sinf(a0), x + 400 * cosf(a1), y - 5, z + 400 * sinf(a1), c[0], c[1], c[2]);
            }
            seg(x, y - 5, z, x + 700 * sinf(a), y - 5, z + 700 * cosf(a), c[0], c[1], c[2]);   // куда смотрит (01.11.2026: white is the picked one)
            continue;
        }
        if (!e.count("zone")) continue;
        const json& q = e["zone"];
        float y = -425.0f * e.value("floor", 0) - 15;
        float cx = 0, cz = 0;
        for (int k = 0; k < 4; k++) {
            float x0 = q[k][0].get<int>(), z0 = q[k][1].get<int>(), x1 = q[(k + 1) % 4][0].get<int>(), z1 = q[(k + 1) % 4][1].get<int>();
            seg(x0, y, z0, x1, y, z1, c[0], c[1], c[2]);
            cx += x0 / 4; cz += z0 / 4;
        }
        if (what == 1 || what == 2) seg(cx, y, cz, cx, y - (what == 1 ? 600 : 2000), cz, c[0], c[1], c[2]);
    }
}

bool placement_point(const json& e, bool items, float& x, float& y, float& z) {
    if (!items) {
        if (!e.count("x") || !e.count("z") || !e["x"].is_number() || !e["z"].is_number()) return false;
        x = (float)e["x"].get<int>(); y = (float)e.value("y", 0); z = (float)e["z"].get<int>();
        return true;
    }
    if (!e.count("zone") || e["zone"].size() != 4) return false;
    x = z = 0;
    for (int k = 0; k < 4; k++) { x += e["zone"][k][0].get<int>() * 0.25f; z += e["zone"][k][1].get<int>() * 0.25f; }
    y = -425.0f * e.value("floor", 0);
    return true;
}

// 08.11.2026 (S22e, PLAN_43 S9): Ctrl held in a drag - no step; the drag's text says so after its numbers
static const char* no_step_tag() { return ImGui::GetIO().KeyCtrl && ImGui::IsMouseDown(ImGuiMouseButton_Left) ? "  (no step)" : ""; }

std::string drag_move_text(float dx, float dup, float dz, int axis) {
    const char* m = T("m", "м");
    if (axis == 0) return strfmt("X %+.2f %s%s", dx / 1000, m, no_step_tag());
    if (axis == 1) return strfmt("Y %+.2f %s%s", dup / 1000, m, no_step_tag());
    if (axis == 2) return strfmt("Z %+.2f %s%s", dz / 1000, m, no_step_tag());
    std::string s = strfmt("X %+.2f  Z %+.2f %s", dx / 1000, dz / 1000, m);
    if (fabsf(dup) >= 1) s += strfmt(T("  height %+.2f m", "  высота %+.2f м"), dup / 1000);
    return s + no_step_tag();
}

std::string drag_turn_text(int rot, int from) {
    const int d = ((rot - from + 2048) & 4095) - 2048;
    return strfmt("%.2f° (%+.2f°)%s", (rot & 4095) * 360.0f / 4096, d * 360.0f / 4096, no_step_tag());
}

int turn_step(int rot, int dir, int st) {
    rot &= 4095;
    if (st <= 1) return (rot + dir) & 4095;
    const int lo = rot / st * st;   // a turn of 100 by 256: E - 256, Q - 0
    return (dir > 0 ? lo + st : rot != lo ? lo : lo - st) & 4095;
}

void placement_overlay_sel(const json& arr, int what, int sel, std::vector<float>& L, const std::vector<int>* roles, int hov,
                           const std::vector<int>* also) {
    for (int i = 0; i < (int)arr.size(); i++) {
        const json& e = arr[i];
        if (e.value("removed", false)) continue;
        json one = json::array({e});
        const size_t from = L.size();
        // 01.11.2026 (review): the zones of the Script view by kind - 1 a door (as Doors), 2 an item or a box (as Items), 0 others
        static const float zone_col[3][3] = {{0.6f, 0.6f, 0.6f}, {0.35f, 0.8f, 1.0f}, {1.0f, 0.55f, 0.15f}};   // others darker than the picked white
        const int rk = roles && i < (int)roles->size() ? (*roles)[i] : -1;
        placement_overlay(one, what, L, rk < 0 ? nullptr : what == 0 ? role_color(rk) : what == 3 && rk < 3 ? zone_col[rk] : nullptr);
        const bool in = i == sel || (also && std::find(also->begin(), also->end(), i) != also->end());   // 02.11.2026 (4.2.15): the group
        if (in || i == hov) {                             // выбранная - белым, и кольцо пошире; 01.11.2026: под мышью - жёлтым
            const float r = 1, g = in ? 1.0f : 0.86f, b = in ? 1.0f : 0.27f;
            for (size_t k = from; k + 5 < L.size(); k += 6) { L[k + 3] = r; L[k + 4] = g; L[k + 5] = b; }
            float x, y, z;
            if (placement_point(e, what == 1, x, y, z))
                for (int k = 0; k < 16; k++) {
                    const float a0 = k * 0.3926991f, a1 = (k + 1) * 0.3926991f;
                    L.insert(L.end(), {x + 650 * cosf(a0), y - 8, z + 650 * sinf(a0), r, g, b, x + 650 * cosf(a1), y - 8, z + 650 * sinf(a1), r, g, b});
                }
        }
    }
}

// ---------------------------------------------------------------- поза движения
void App::apply_pose(const FileContent& c, const ActorPart& a, const MotionSet& ms, const Motion& mo) {
    const Bytes& blk = ms.ext ? *ms.ext : c.blocks[ms.block].data;
    float total = std::max(1, mo.ticks) / 30.0f;
    float t = fmodf(anim_time_, total);
    if (t < 0) t += total;
    float acc = 0;
    size_t k = 0;
    for (; k < mo.keys.size(); k++) {
        float d = mo.keys[k].hold / 30.0f;
        if (t < acc + d) break;
        acc += d;
    }
    if (k >= mo.keys.size()) k = mo.keys.size() - 1;
    float frac = std::clamp((t - acc) / std::max(1e-4f, mo.keys[k].hold / 30.0f), 0.0f, 1.0f);
    size_t k2 = (k + 1) % mo.keys.size();
    int nb = (int)a.model.bones.size();
    FramePose f0 = read_frame(blk, mo.data + (uint32_t)mo.keys[k].frame * mo.fsize, nb);
    FramePose f1 = read_frame(blk, mo.data + (uint32_t)mo.keys[k2].frame * mo.fsize, nb);
    FramePose f = f0;
    auto lerp = [&](int a0, int a1) { return (int)lroundf(a0 + (a1 - a0) * frac); };
    auto lerp_ang = [&](int a0, int a1) {
        int d = ((a1 - a0 + 2048) & 4095) - 2048;   // кратчайшая дуга (func_80066630)
        return (int)lroundf(a0 + d * frac) & 4095;
    };
    f.tx = (int16_t)lerp(f0.tx, f1.tx); f.ty = (int16_t)lerp(f0.ty, f1.ty); f.tz = (int16_t)lerp(f0.tz, f1.tz);
    f.ry = (int16_t)lerp_ang(f0.ry, f1.ry);
    for (size_t i = 0; i < f.ang.size(); i++) f.ang[i] = (uint16_t)lerp_ang(f0.ang[i], f1.ang[i]);
    std::vector<BoneXf> bx;
    pose_bones(a.model, f, bx, false);
    v3d_.pose_actor(bx);
}

// ---------------------------------------------------------------- вьюпорт
static void center_text(const char* s) {
    ImVec2 av = ImGui::GetContentRegionAvail(), ts = ImGui::CalcTextSize(s);
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (av.x - ts.x) * 0.5f, ImGui::GetCursorPosY() + av.y * 0.45f));
    ImGui::TextDisabled("%s", s);
}

// 08.11.2026 (S17, D3: "one header and one bar of actions on every screen"): what the screen is on the left; Save (every
// change, Ctrl+S), Undo, Redo and the screen's Revert to game... on the right. The screen is drawn first (it says what its Revert
// takes back), the header after it, in the line kept for it over the screen
void App::viewport() {
    rv_ = RevertDecl();
    const ImVec2 at = ImGui::GetCursorPos();
    ImGui::Dummy(ImVec2(1, ImGui::GetFrameHeight()));
    viewport_body();
    ImGui::SetCursorPos(at);
    screen_header();
}

void App::revert_decl(const char* id, bool on, const std::string& what, std::function<void()> fn) {
    rv_.set = true;
    rv_.on = on;
    rv_.id = id;
    rv_.what = what;
    rv_.fn = std::move(fn);
}

// 16.11.2026 (S70, the audit's B13): To last save of the header's Revert - a screen with changes that Save keeps
void App::revert_saved_decl(bool on, const std::string& what, std::function<void()> fn) {
    rv_.set = true;
    rv_.saved_on = on;
    rv_.saved_what = what;
    rv_.saved_fn = std::move(fn);
}

// what is picked (the status line said it before): a file's part or item, a page, a folder of the tree
std::string App::screen_title() {
    if (sel_.f) {
        // 01.11.2026 (review): the counts of a room editor follow its changes (four times a second); (4.2.13) the collision editor's too
        if ((sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES || sel_.k == K_COLL || sel_.k == K_TRIGS || sel_.k == K_CCOLL || sel_.k == K_LIGHTS) && ImGui::GetFrameCount() % 15 == 0)
            if (Loaded* L = load(sel_.f)) info_ = describe(L->c);
        return info_;
    }
    if (sel_folder_ == kPageTexts) {   // 31.10.2026: All texts
        int changed = 0;
        for (auto& r : tx_rows_) changed += r.text != r.game;
        return strfmt(T("All texts: %d, changed: %d", "Все тексты: %d, не как в игре: %d"), (int)tx_rows_.size(), changed);
    }
    if (sel_folder_ == kPageMap) {   // 01.11.2026 (4.2.11): the room map
        int doors = 0;
        for (auto& kv : map_doors_) doors += (int)kv.second.size();
        return strfmt(T("Room map: %d rooms, %d doors", "Карта комнат: комнат %d, дверей %d"), (int)map_doors_.size(), doors) +
               (map_lv_busy_.load() ? strfmt(", level %d/%d", map_lv_n_.load(), map_lv_total_.load()) : std::string());   // 09.11.2026 (S33)
    }
    if (sel_folder_.rfind("page:ui:", 0) == 0) return iface_title();   // 21.11.2026: the section Interface (ui_iface.cpp)
    if (sel_folder_ == kPageTexLib) return texlib_title();             // 15.12.2026 (S142): All textures (ui_textures.cpp)
    if (faces_page()) return faces_title();                            // 25.12.2026 (S192): the section Faces (ui_faces.cpp)
    const ExportReq* fr = sel_folder_.empty() ? nullptr : picked_req();
    return fr ? fr->label : std::string();
}

void App::screen_header() {
    const ImGuiStyle& st = ImGui::GetStyle();
    std::string names;
    const int n = unsaved_all(&names);
    auto bw = [&](const char* s) { return ImGui::CalcTextSize(s, nullptr, true).x + st.FramePadding.x * 2; };
    const std::string sl = n ? strfmt(T("Save (%d)###hsave", "Сохранить (%d)###hsave"), n) : std::string(T("Save###hsave", "Сохранить###hsave"));
    float w = bw(sl.c_str()) + bw(T("Undo###undo", "Отменить###undo")) + bw(T("Redo###redo", "Повторить###redo")) + st.ItemSpacing.x * 2;
    // 08.11.2026 (S23, D9): Replace... of the picked model, picture or sound; its Revert to game... when the screen has none of its own
    rep_refresh(false);
    const float rw = replace_width();
    w += rw;
    if (!rv_.set && rep_.kind && !rep_.have.empty()) {
        revert_decl("rep", true, "", [this] { replace_revert(); });
        std::string files;
        for (const fs::path& p : rep_.have) files += (files.empty() ? "" : ", ") + path_u8(p.filename());
        rv_.what = files + " leave" + (rep_.have.size() == 1 ? "s" : "") + " " + work_label() + ": the game's own " + rep_.what + " again";
        rv_.has_note = true;
        rv_.note = rep_.build ? "Into the Recycle Bin, then the mod is built" : "Into the Recycle Bin";
    }
    if (rv_.set) w += bw("Revert###hrevert") + st.ItemSpacing.x;   // (S70) was Revert to game...
    const float x0 = ImGui::GetCursorPosX(), right = ImGui::GetWindowContentRegionMax().x;
    const float tw = std::max(0.0f, right - w - x0 - st.ItemSpacing.x * 2);
    std::string title = screen_title();
    const bool none = title.empty();
    if (none) title = T("Pick something on the left", "Выбери что-нибудь слева");
    if (ImGui::CalcTextSize(title.c_str()).x > tw) {   // cut to the room it has, by whole letters
        auto pop_char = [](std::string& s) {
            while (!s.empty()) {
                const unsigned char b = (unsigned char)s.back();
                s.pop_back();
                if ((b & 0xC0) != 0x80) break;
            }
        };
        while (!title.empty() && ImGui::CalcTextSize((title + "...").c_str()).x > tw) pop_char(title);
        title += "...";
    }
    ImGui::AlignTextToFramePadding();
    if (none) ImGui::TextDisabled("%s", title.c_str());
    else ImGui::TextUnformatted(title.c_str());
    const float xt = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX() + st.ItemSpacing.x;
    ImGui::SameLine(std::max(xt, right - w));
    if (rw > 0) {
        replace_button();
        ImGui::SameLine();
    }
    ImGui::BeginDisabled(job_ != nullptr);
    if (save_button(n, names) && !mod_ask(MOD_SAVE)) save_all(true);   // 08.11.2026 (S20, D1): no mod of one's own - its name first
    ImGui::EndDisabled();
    ImGui::SameLine();
    undo_buttons();
    // 16.11.2026 (S70, the audit's B13): one Revert - To last save (at once: Undo brings it back) and To the game... (asks
    // first, as Revert to game... did). An item the screen has nothing for is off
    if (rv_.set) {
        ImGui::SameLine();
        const bool can_saved = rv_.saved_on && rv_.saved_fn, can_game = rv_.on && rv_.fn;
        ImGui::BeginDisabled(job_ != nullptr || (!can_saved && !can_game));
        if (ImGui::Button("Revert###hrevert")) ImGui::OpenPopup("hrevertmenu");
        ImGui::EndDisabled();
        if (!shot_path.empty() && std::getenv("DCME_PROBE_REVERT_MENU") && frame_no >= shot_after - 4 && !ImGui::IsPopupOpen("hrevertmenu"))
            ImGui::OpenPopup("hrevertmenu");   // checks: the menu open for the shot
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && !ImGui::IsPopupOpen("hrevertmenu"))
            ImGui::SetTooltip("%s", can_saved || can_game ? "This part back: as saved last, or as in the game" : "As saved and as in the game already");
        bool ask = false, go = false;
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 2), ImGuiCond_Appearing);
        if (ImGui::BeginPopup("hrevertmenu")) {
            if (ImGui::MenuItem("To last save", nullptr, false, can_saved)) rv_.saved_fn();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", can_saved ? (rv_.saved_what + "\nUndo brings them back.").c_str()
                                        : rv_.saved_fn ? "Nothing changed since the last save" : "Nothing here waits for Save");
            if (ImGui::MenuItem("To the game...", nullptr, false, can_game)) ask = true;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", can_game ? rv_.what.c_str() : rv_.fn ? T("As in the game already", "Уже как в игре") : "Nothing of the game's to go back to here");
            ImGui::EndPopup();
        }
        if (ask) ImGui::OpenPopup("hrevertask");
        if (ImGui::BeginPopup("hrevertask")) {
            ImGui::TextUnformatted(rv_.what.c_str());
            if (!rv_.has_note) ImGui::TextDisabled("%s", T("Undo brings it back.", "Undo вернёт."));
            else if (!rv_.note.empty()) ImGui::TextDisabled("%s", rv_.note.c_str());   // 08.11.2026 (S23): Replace's files - from the Recycle Bin
            if (ImGui::Button(T("Revert", "Сбросить"))) {
                go = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(T("Cancel", "Отмена"))) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if (go && can_game) rv_.fn();
    }
    if (!shot_path.empty() && std::getenv("DCME_PROBE_TO_SAVED")) to_saved_probe();   // checks (ui_history.cpp)
    if (!shot_path.empty() && std::getenv("DCME_PROBE_LIGHTS_OUT")) lights_out_probe();   // (S204) checks (ui_history.cpp)
    if (!shot_path.empty() && std::getenv("DCME_PROBE_TEXTS_LIVE")) texts_live_probe();   // checks (ui_texts.cpp)
}

void App::viewport_body() {
    // the arrival's pick left for another view: dropped (01.11.2026, batch1: before the pages too - left for the map or All texts,
    // it stayed on and took the next view of that room)
    if (door_pick_.on && sel_.f != door_pick_.to) door_pick_ = DoorPick();
    if (!sel_.f && sel_folder_ == kPageTexts) { view_all_texts(); return; }   // 31.10.2026: All texts (ui_texts.cpp)
    if (!sel_.f && sel_folder_ == kPageTexLib) { view_texlib(); return; }     // 15.12.2026 (S142): All textures (ui_textures.cpp)
    if (faces_page()) { view_faces(); return; }                               // 25.12.2026 (S192): the section Faces (ui_faces.cpp)
    if (!sel_.f && sel_folder_ == kPageMap) { view_room_map(); return; }      // 01.11.2026 (4.2.11): the room map (ui_doors.cpp)
    if (!sel_.f && sel_folder_.rfind(kPageIfaceIcons, 0) == 0) { view_iface_icons(); return; }   // 16.12.2026 (S150): the items' icons
    if (!sel_.f && sel_folder_.rfind("page:ui:", 0) == 0) { view_iface_map(); return; }   // 21.11.2026: the section Interface (ui_iface.cpp)
    if (!sel_.f) {
        // 06.10.2026: a folder of the tree picked - what it holds and its Export
        const ExportReq* pr = sel_folder_.empty() ? nullptr : picked_req();
        if (!pr) return;
        const std::string what = strfmt(T("%s: %d to export", "%s: %d к выгрузке"), pr->label.c_str(), pr->count());
        ImVec2 av = ImGui::GetContentRegionAvail();
        const float bw = 220;
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + (av.x - ImGui::CalcTextSize(what.c_str()).x) * 0.5f, ImGui::GetCursorPosY() + av.y * 0.42f));
        ImGui::TextUnformatted(what.c_str());
        ImGui::SetCursorPosX((av.x - bw) * 0.5f);
        ImGui::BeginDisabled(job_ != nullptr);
        if (ImGui::Button(T("Export", "Выгрузить"), ImVec2(bw, 34))) start_export_req(ExportReq(*pr));
        ImGui::EndDisabled();
        return;
    }
    Loaded* L = load(sel_.f);
    if (!L) { center_text(T("Cannot read the file", "Файл не читается")); return; }
    mods_media_tick();   // 02.11.2026 (item 20, the rest): a picture or a sound from mods changed or the toggle flipped - built again
    build_selection();
    const FileContent& c = L->c;
    switch (sel_.k) {
    case K_MESH: case K_MODEL: case K_MOTION: case K_COLL: case K_CAMS: case K_TRIGS:
    case K_ENEMIES: case K_ITEMS: case K_DOORS: case K_ZONES: case K_PIECES: case K_CCOLL: case K_LIGHTS: view_3d(c); break;
    case K_PTEX: view_3d(c); break;   // 31.10.2026: the model / room stays, its textures on the right (ui_textures.cpp)
    case K_DISPLAY: if (c.is_room) view_3d(c); else view_file(c); break;   // 06.11.2026: what the room shows, its panel on the right
    case K_EXE_TEXTS: case K_EXE_ITEMS: case K_EXE_DOORS: case K_ROSTER: case K_CODES: view_table(c); break;
    case K_TEXTURE: case K_IMAGE: case K_UPLOAD: case K_VRAM: view_image(); break;
    case K_SAMPLE: case K_XA: case K_SONG: view_audio(); break;
    case K_VIDEO: view_video(); break;
    case K_TEXTS: view_texts(c); break;
    case K_SCRIPT: if (c.is_room) view_3d(c); else view_script(c); break;   // 10.10.2026: the scenario next to the room
    default: view_file(c); break;
    }
}

// кнопка «играть/пауза» и шкала времени внизу вьюпорта; true — шкалу двигали
static bool transport(bool& playing, double& t, double total) {
    bool moved = false;
    if (ImGui::Button(playing ? "||" : ">", ImVec2(40, 0))) playing = !playing;
    ImGui::SameLine();
    float ft = (float)t;
    ImGui::SetNextItemWidth(-1);
    int sec = (int)t, tot = (int)total;
    std::string lbl = total < 60 ? strfmt("%.2f / %.2f", t, total) : strfmt("%d:%02d / %d:%02d", sec / 60, sec % 60, tot / 60, tot % 60);
    if (ImGui::SliderFloat("##t", &ft, 0, (float)std::max(0.01, total), lbl.c_str())) {
        t = ft;
        moved = true;
    }
    return moved;
}

// ---------------------------------------------------------------- the views' own windows
// 06.11.2026 (player: "the viewport windows can be pulled out: one put on one screen, another maximized on another"): Pop out
// puts the free view (any 3D page) or the game's camera of Display's Script in an OS window of its own - a title bar, a button
// on the taskbar, any screen, maximized there; Back or closing that window brings the view into the studio. With no OS windows
// (a checking shot) they are windows over the studio's picture; --pop-probe makes the real ones (main.cpp: pop_render)
static bool pop_vp_on() {
    const ImGuiIO& io = ImGui::GetIO();
    return (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) && (io.BackendFlags & ImGuiBackendFlags_PlatformHasViewports) &&
           (io.BackendFlags & ImGuiBackendFlags_RendererHasViewports);
}

static int pop_screen_of(float x, float y) {   // the screen a point of the desktop is on (ImGui's monitors), -1 none
    const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    for (int i = 0; i < pio.Monitors.Size; i++) {
        const ImGuiPlatformMonitor& m = pio.Monitors[i];
        if (x >= m.MainPos.x && y >= m.MainPos.y && x < m.MainPos.x + m.MainSize.x && y < m.MainPos.y + m.MainSize.y) return i;
    }
    return -1;
}

void App::pop_toggle(int k, bool on) {
    PopWin& p = pop_[k];
    if (p.on == on) return;
    const bool vpon = pop_vp_on();
    if (!on) {   // back: where it stood is kept for the next Pop out
        SDL_Window* w = p.win ? SDL_GetWindowFromID(p.win) : nullptr;
        p.maxed = w && (SDL_GetWindowFlags(w) & SDL_WINDOW_MAXIMIZED);
        p.mon = pop_screen_of(p.pos[0] + p.size[0] * 0.5f, p.pos[1] + p.size[1] * 0.5f);
        p.had = vpon && p.size[0] > 0 && p.size[1] > 0;
        p.on = false;
        p.win = 0;
        p.owned = nullptr;
        p.max_wait = 0;
        if (!pop_probe_.empty())
            pop_log_ += strfmt("view %d back: it stood at %.0f,%.0f %.0fx%.0f, maximized %d, screen %d\n", k, p.pos[0], p.pos[1], p.size[0],
                               p.size[1], (int)p.maxed, p.mon);
        return;
    }
    p.on = p.place = true;
    p.max_wait = 0;
    p.win = 0;
    p.owned = nullptr;
    const ImGuiViewport* mv = ImGui::GetMainViewport();
    const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    auto put = [&](const ImVec2& a, const ImVec2& s, float x0, float y0, float x1, float y1) {
        p.pos[0] = std::floor(a.x + s.x * x0);
        p.pos[1] = std::floor(a.y + s.y * y0);
        p.size[0] = std::floor(s.x * (x1 - x0));
        p.size[1] = std::floor(s.y * (y1 - y0));
    };
    // 07.11.2026: Display's panel and its sections - over the right of the studio, tall, each a step lower and to the right
    const bool pnl = k >= kPopPanel;
    const float cs = (float)std::max(0, k - kPopPanel);
    auto put_panel = [&](const ImVec2& a, const ImVec2& s) {
        if (k == kPopTl) put(a, s, 0.04f, 0.56f, 0.96f, 0.94f);   // 08.11.2026 (S22f): the Timeline - wide and low, as at the bottom
        else if (k == kPopCat + kCatPoly || k == kPopCat + kCatEmis) {   // 15.12.2026 (S140): a texture editor - big, left of the panel
            const float e = k == kPopCat + kCatEmis ? 0.03f : 0.0f;
            put(a, s, 0.28f + e, 0.06f + e, 0.78f + e, 0.92f + e);
        }
        else put(a, s, 0.40f + 0.025f * cs, 0.07f + 0.03f * cs, 0.82f + 0.025f * cs, 0.79f + 0.03f * cs);
    };
    std::string how;
    if (!vpon) {   // a checking shot: over the studio's picture
        if (pnl) put_panel(mv->WorkPos, mv->WorkSize);
        else put(mv->WorkPos, mv->WorkSize, k == kPopFree ? 0.50f : 0.03f, 0.12f, k == kPopFree ? 0.97f : 0.48f, 0.88f);
        how = "over the studio (no OS windows)";
    } else if (p.had && (pnl || !p.maxed) && pop_screen_of(p.pos[0] + p.size[0] * 0.5f, p.pos[1] + p.size[1] * 0.5f) >= 0) {
        how = "where it stood";
        if (pnl && p.maxed) p.max_wait = 2;   // a panel's maximized there again
    } else if (pnl) {
        put_panel(mv->WorkPos, mv->WorkSize);
        how = "over the studio";
    } else {
        const PopWin& o = pop_[1 - k];
        const int home = pop_screen_of(mv->Pos.x + mv->Size.x * 0.5f, mv->Pos.y + mv->Size.y * 0.5f);
        const int other = o.on ? pop_screen_of(o.pos[0] + o.size[0] * 0.5f, o.pos[1] + o.size[1] * 0.5f) : -1;
        int m = p.had && p.maxed && p.mon >= 0 && p.mon < pio.Monitors.Size && p.mon != other ? p.mon : -1;
        for (int i = 0; i < pio.Monitors.Size && m < 0; i++)
            if (i != home && i != other) m = i;
        if (m >= 0) {   // a screen of its own: maximized there
            put(pio.Monitors[m].WorkPos, pio.Monitors[m].WorkSize, 0.08f, 0.08f, 0.92f, 0.92f);
            p.max_wait = 2;
            how = strfmt("maximized on screen %d", m);
        } else {   // no free screen: over the studio, the free view right, the game's camera left
            put(mv->WorkPos, mv->WorkSize, k == kPopFree ? 0.42f : 0.04f, 0.10f, k == kPopFree ? 0.96f : 0.50f, 0.90f);
            how = "over the studio";
        }
    }
    if (!pop_probe_.empty()) {
        if (vpon && pio.Monitors.Size > 1) {   // a check keeps the player's screen free: both on screen 1, side by side
            if (pnl) put_panel(pio.Monitors[1].WorkPos, pio.Monitors[1].WorkSize);
            else put(pio.Monitors[1].WorkPos, pio.Monitors[1].WorkSize, k == kPopFree ? 0.50f : 0.02f, 0.06f, k == kPopFree ? 0.98f : 0.48f, 0.94f);
            p.max_wait = 0;
            how += ", a check puts it on screen 1";
        }
        pop_log_ += strfmt("view %d out: %s, at %.0f,%.0f %.0fx%.0f\n", k, how.c_str(), p.pos[0], p.pos[1], p.size[0], p.size[1]);
    }
}

bool App::pop_begin(int k) {
    PopWin& p = pop_[k];
    p.drawn = true;
    const ImGuiID seed = ImGui::GetCurrentWindow()->IDStack.back();   // the view's ids as in the studio (its menus, its drags)
    const bool vpon = pop_vp_on(), pnl = k >= kPopPanel;
    if (p.place) {
        ImGui::SetNextWindowPos(ImVec2(p.pos[0], p.pos[1]));
        ImGui::SetNextWindowSize(ImVec2(p.size[0], p.size[1]));
        p.place = false;
    }
    ImGuiWindowClass wc;
    wc.ParentViewportId = 0;   // no parent: not kept over the studio, a button of its own on the taskbar (a panel's: win_own below)
    wc.ViewportFlagsOverrideSet =   // (S22f: a crawl's click takes no focus from the player either)
        ImGuiViewportFlags_NoAutoMerge | (pop_probe_.empty() && crawl_dir_.empty() ? 0 : ImGuiViewportFlags_NoFocusOnAppearing);
    wc.ViewportFlagsOverrideClear = ImGuiViewportFlags_NoDecoration | ImGuiViewportFlags_NoTaskBarIcon;   // Windows' own frame
    ImGui::SetNextWindowClass(&wc);
    if (!pnl) ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));   // a panel's: its padding, its scrolling
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove;
    if (!pnl) fl |= ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (vpon) fl |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize;   // the frame of Windows moves and sizes it
    bool open = true;
    const std::string name = k == kPopFree    ? std::string("View - Dino Crisis ME Studio###popfree")
                             : k == kPopScene ? std::string("Game camera - Dino Crisis ME Studio###popscene")
                                              : (p.title.empty() ? std::string("Panel") : p.title) + strfmt(" - Dino Crisis ME Studio###pop%d", k);
    ImGui::Begin(name.c_str(), &open, fl);
    ImGui::PopStyleVar(pnl ? 2 : 3);
    const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
    p.pos[0] = wp.x;
    p.pos[1] = wp.y;
    p.size[0] = ws.x;
    p.size[1] = ws.y;
    const ImGuiViewport* v = ImGui::GetWindowViewport();
    p.win = v && v != ImGui::GetMainViewport() && v->PlatformWindowCreated ? (Uint32)(intptr_t)v->PlatformHandle : 0;
    if (pnl && p.win && v->PlatformHandleRaw && p.owned != v->PlatformHandleRaw) {   // 07.11.2026: kept over the studio (a click
        win_own(v->PlatformHandleRaw, ImGui::GetMainViewport()->PlatformHandleRaw);   // in it does not hide the panel's window)
        p.owned = v->PlatformHandleRaw;
    }
    if (p.max_wait > 0 && p.win && --p.max_wait == 0) {
        if (!pop_probe_.empty()) pop_log_ += strfmt("view %d: maximize skipped (it takes the focus)\n", k);
        else if (SDL_Window* w = SDL_GetWindowFromID(p.win)) SDL_MaximizeWindow(w);
    }
    if (!open) pop_toggle(k, false);   // its window closed: back into the studio next frame
    ImGui::PushOverrideID(seed);
    return true;
}

void App::pop_end() {
    ImGui::PopID();
    ImGui::End();
}

float App::pop_btn_w(int k) const {
    return ImGui::CalcTextSize(pop_[k].on ? "Dock" : "Pop out").x + ImGui::GetStyle().FramePadding.x * 2;
}

void App::pop_button(int k, float x, float y) {
    const bool out = pop_[k].on;
    const float bw = pop_btn_w(k), fh = ImGui::GetFrameHeight();
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 3, y - 2), ImVec2(x + bw + 3, y + fh + 2), IM_COL32(20, 22, 26, 170), 4.0f);
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.23f, 0.25f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.30f, 0.31f, 0.34f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.36f, 0.37f, 0.40f, 1));
    const bool hit = ImGui::Button(strfmt("%s###pop%d", out ? "Dock" : "Pop out", k).c_str(), ImVec2(bw, fh));
    ImGui::PopStyleColor(3);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", out ? "Back into the studio's window (closing this window does it too)"
                                    : "In a window of its own: put it on any screen, maximize it there.\nClosing that window brings it back");
    if (hit) pop_toggle(k, !out);
}

void App::pop_corner(int k) {
    const ImRect r = ImGui::GetCurrentWindow()->InnerRect;
    pop_button(k, r.Max.x - 6 - pop_btn_w(k), r.Min.y + 6);
}

void App::pop_note(float w, float h, bool scene) {
    ImGui::BeginChild("###popnote", ImVec2(w, h), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(c0, ImVec2(c0.x + w, c0.y + h), IM_COL32(8, 9, 11, 255));
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight(), sp = st.ItemSpacing.x;
    const float sw = ImGui::CalcTextSize("Show").x + st.FramePadding.x * 2, bw = ImGui::CalcTextSize("Dock").x + st.FramePadding.x * 2;
    float y = c0.y + std::floor(h * 0.42f);
    for (int k = 0; k < 2; k++) {
        if (!pop_[k].on || (k == kPopScene && !scene)) continue;
        const char* s = k == kPopFree ? "The view is in a window of its own" : "The game's camera is in a window of its own";
        const float tw = ImGui::CalcTextSize(s).x;
        const float x = c0.x + std::max(8.0f, std::floor((w - (tw + sp * 3 + sw + bw)) * 0.5f));
        ImGui::SetCursorScreenPos(ImVec2(x, y + std::floor((fh - ImGui::GetTextLineHeight()) * 0.5f)));
        ImGui::TextDisabled("%s", s);
        ImGui::SetCursorScreenPos(ImVec2(x + tw + sp * 2, y));
        if (ImGui::Button(strfmt("Show###popshow%d", k).c_str(), ImVec2(sw, fh)))
            if (SDL_Window* sdw = pop_[k].win ? SDL_GetWindowFromID(pop_[k].win) : nullptr) {
                if (SDL_GetWindowFlags(sdw) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(sdw);
                SDL_RaiseWindow(sdw);
            }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Brings its window up");
        ImGui::SameLine();
        if (ImGui::Button(strfmt("Dock###popback%d", k).c_str(), ImVec2(bw, fh))) pop_toggle(k, false);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Back into the studio's window");
        y += fh + 8;
    }
    ImGui::EndChild();
}

void App::pop_frame_end() {
    for (int k = 0; k < kPopPanel; k++) {   // (Display's panel and sections not drawn: hidden, back when they are)
        if (!pop_[k].on || pop_[k].drawn) continue;
        pop_begin(k);
        center_text(k == kPopFree ? "No 3D view on this page" : "The camera of the game shows here on Edit Mesh: Original's, or the run's in Page through");
        pop_corner(k);
        pop_end();
    }
}

// ---------------------------------------------------------------- Display's panel: its width, its windows, its lists
// 07.11.2026 (player: "let me scale, expand this whole menu and any category of it; I cannot pick and page in a tiny box, I
// want to expand, enlarge"): the panel of a room's page wider or narrower by its left edge (kept by the kind of panel), Display's
// whole panel and each of its sections in a window of its own (over the studio and kept above it: maximize it, put it on another
// screen), a list taller or lower by its bottom edge (in a section's own window it takes the rest of the window). The sizes stay
// in settings.json ("ui"); a double click on an edge gives back the studio's own. 30.11.2026 (S92, the player: "windows with
// lists must stretch... so the whole list shows, these windows stretched as I like"): in a section's window a list takes the
// rest of it over what is drawn under it (measured last frame, not guessed), never less than in the panel; there the window's
// edge makes it taller or lower - no edge of its own, no height of the player's
static float ui_num(const json& ui, const char* group, const std::string& key) {
    if (!ui.is_object() || !ui.contains(group) || !ui[group].is_object() || !ui[group].contains(key) || !ui[group][key].is_number()) return 0;
    return ui[group][key].get<float>();
}

static void ui_put(json& ui, const char* group, const std::string& key, float v) {   // v 0: the studio's own again
    if (!ui.is_object()) ui = json::object();
    if (!ui.contains(group) || !ui[group].is_object()) ui[group] = json::object();
    if (v > 0) ui[group][key] = std::round(v);
    else ui[group].erase(key);
}

static void pop_raise(Uint32 win) {   // Show: a window of its own up
    if (SDL_Window* w = win ? SDL_GetWindowFromID(win) : nullptr) {
        if (SDL_GetWindowFlags(w) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(w);
        SDL_RaiseWindow(w);
    }
}

float rows_h(int n, float row) {   // its padding, no spacing after the last row
    const ImGuiStyle& st = ImGui::GetStyle();
    return row * (float)n - st.ItemSpacing.y + st.WindowPadding.y * 2 + 2;
}

float table_h(int n) {
    const ImGuiStyle& st = ImGui::GetStyle();
    return ImGui::GetTextLineHeight() + st.CellPadding.y * 2 + (ImGui::GetFrameHeight() + st.CellPadding.y * 2) * (float)n + 2;
}

void App::pop_top(int k) {
    const float bw = ImGui::CalcTextSize("Dock").x + ImGui::GetStyle().FramePadding.x * 2;
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", pop_[k].title.c_str());
    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - bw));
    if (ImGui::Button(strfmt("Dock###popback%d", k).c_str(), ImVec2(bw, 0))) pop_toggle(k, false);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Back into the studio's panel (closing this window does it too)");
    ImGui::Separator();
}

bool App::cat_begin(int c, const std::string& label, int flags) {
    const int k = kPopCat + c;
    PopWin& p = pop_[k];
    p.title = label.substr(0, label.find("###"));
    p.begun = false;
    const ImGuiStyle& st = ImGui::GetStyle();
    if (!p.on) {   // the header, Pop out at its right
        // 15.11.2026 (S65, the audit's A3: What the game does and the Cut stood open at the top of the panel, and the player's
        // files show neither was used): these two start folded, and how the player leaves them is kept (settings ui.fold.calc,
        // ui.fold.cut: true - open)
        const char* fk = c == kCatCalc ? "calc" : c == kCatCut ? "cut" : nullptr;
        bool want = false;
        if (fk) {
            if (set_.ui.is_object() && set_.ui.contains("fold") && set_.ui["fold"].is_object() && set_.ui["fold"].contains(fk) &&
                set_.ui["fold"][fk].is_boolean())
                want = set_.ui["fold"][fk].get<bool>();
            ImGui::SetNextItemOpen(want, ImGuiCond_Once);
            flags &= ~ImGuiTreeNodeFlags_DefaultOpen;
        }
        const bool open = section_header(label.c_str(), flags | ImGuiTreeNodeFlags_AllowOverlap);   // 08.11.2026 (S18, D4): grey
        if (fk && open != want) {
            if (!set_.ui.is_object()) set_.ui = json::object();
            if (!set_.ui.contains("fold") || !set_.ui["fold"].is_object()) set_.ui["fold"] = json::object();
            set_.ui["fold"][fk] = open;
            save_settings();
        }
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        const float bw = ImGui::CalcTextSize("Pop out").x + st.FramePadding.x;
        ImGui::SameLine();
        ImGui::SetCursorScreenPos(ImVec2(r1.x - bw - 2, r0.y));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(st.FramePadding.x * 0.5f, std::max(0.0f, (r1.y - r0.y - ImGui::GetTextLineHeight()) * 0.5f)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));   // 08.11.2026 (S18, D4): plain text - it was dim and read as off
        const bool hit = ImGui::Button(strfmt("Pop out###popc%d", c).c_str(), ImVec2(bw, r1.y - r0.y));
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("This section in a window of its own: as big as you like, on any screen.\nClosing that window brings it back");
        if (hit) pop_toggle(k, true);
        grip_at_["popc" + std::to_string(c)] = {r1.x - bw * 0.5f - 2, (r0.y + r1.y) * 0.5f};
        return open;
    }
    // out: a line where its header was - Show (its window up) and Back; the section in its own window
    const float fh = ImGui::GetFrameHeight(), w = ImGui::GetContentRegionAvail().x;
    const float sw = ImGui::CalcTextSize("Show").x + st.FramePadding.x * 2, bw = ImGui::CalcTextSize("Dock").x + st.FramePadding.x * 2;
    const ImVec2 r0 = ImGui::GetCursorScreenPos();
    ImGui::GetWindowDrawList()->AddRectFilled(r0, ImVec2(r0.x + w, r0.y + fh), ImGui::GetColorU32(ImGuiCol_FrameBg), st.FrameRounding);
    ImGui::SetCursorScreenPos(ImVec2(r0.x + st.FramePadding.x, r0.y));
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", p.title.c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("In a window of its own");
    ImGui::SameLine();
    ImGui::SetCursorScreenPos(ImVec2(std::max(ImGui::GetCursorScreenPos().x, r0.x + w - sw - bw - st.ItemSpacing.x), r0.y));
    if (ImGui::Button(strfmt("Show###popshow%d", k).c_str(), ImVec2(sw, fh))) pop_raise(p.win);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Brings its window up");
    ImGui::SameLine();
    if (ImGui::Button(strfmt("Dock###popback%d", k).c_str(), ImVec2(bw, fh))) {
        pop_toggle(k, false);
        return false;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Back into the panel");
    pop_begin(k);
    p.begun = true;
    panel_hov_ = panel_hov_ || ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);   // the view's keys there too
    pop_top(k);
    list_ctx_was_ = list_ctx_;
    list_ctx_ = 2;
    list_win_.clear();
    return true;
}

void App::cat_end(int c) {
    PopWin& p = pop_[kPopCat + c];
    if (!p.begun) return;
    p.begun = false;
    // (S92) under each list drawn here: from its bottom edge to the end of what the window holds (list_h takes it next frame); a
    // window that draws nothing (minimized) keeps what it measured before
    const ImGuiWindow* win = ImGui::GetCurrentWindow();
    if (!win->SkipItems)
        for (const std::string& k : list_win_) list_below_[k] = std::max(0.0f, win->DC.CursorMaxPos.y - list_y1_[k]);
    list_win_.clear();
    list_ctx_ = list_ctx_was_;
    pop_end();
}

// 15.12.2026 (S140, the player: "these texture editors should come up on the right, built in, as all the other settings of the
// editors, not as windows of their own; Pop out takes one out if I want, as the others"): Polygon texture and Emissive - sections
// at the top of a room page's panel (view_3d), cat_begin's header with Close left of its Pop out; the body in a box of a list's
// height - its bottom edge drags (list_grip), in its own window the rest of the window (list_h)
bool App::tool_begin(int c, const char* label, const char* key, bool front, bool& closed, ToolBox& box) {
    closed = false;
    const bool out = pop_[kPopCat + c].on;
    if (front && !out) {   // just opened: open, the panel at its top
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        ImGui::SetScrollY(0.0f);
    }
    if (front && out) pop_raise(pop_[kPopCat + c].win);   // just opened, out: its window up
    const bool open = cat_begin(c, label, ImGuiTreeNodeFlags_DefaultOpen);
    if (!out) {   // Close: left of the header's Pop out (cat_begin's last item), plain text as it
        const ImGuiStyle& st = ImGui::GetStyle();
        const ImVec2 b0 = ImGui::GetItemRectMin(), b1 = ImGui::GetItemRectMax();
        const float cw = ImGui::CalcTextSize("Close").x + st.FramePadding.x;
        ImGui::SetCursorScreenPos(ImVec2(b0.x - cw - 4, b0.y));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(st.FramePadding.x * 0.5f, std::max(0.0f, (b1.y - b0.y - ImGui::GetTextLineHeight()) * 0.5f)));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        closed = ImGui::Button(strfmt("Close###%sx", key).c_str(), ImVec2(cw, b1.y - b0.y));
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Closes it (the right button's menu in the view opens it again)");
    }
    if (closed || !open) {
        if (open) cat_end(c);
        return false;
    }
    const float want = std::max(480.0f, std::floor(ImGui::GetWindowHeight() * 0.9f));   // most of the panel: the editor at work
    box.h = list_h(key, want, 4000.0f);
    const ImVec2 l0 = ImGui::GetCursorScreenPos();
    box.x = l0.x;
    box.y = l0.y;
    box.w = ImGui::GetContentRegionAvail().x;
    ImGui::BeginChild(strfmt("###%sbody", key).c_str(), ImVec2(box.w, box.h), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    // the mouse over it: the view's keys are not here, as over the editor's window before (its Delete takes its area, never the
    // view's pick or light)
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) panel_hov_ = false;
    return true;
}

void App::tool_end(int c, const char* key, const ToolBox& box) {
    ImGui::EndChild();
    list_grip(key, box.x, box.y + box.h, box.w, box.h);
    cat_end(c);
}

void App::panel_pop_button() {
    const bool out = pop_[kPopPanel].on;
    if (ImGui::Button(out ? "Dock###poppanel" : "Pop out###poppanel", ImVec2(70, 0))) pop_toggle(kPopPanel, !out);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", out ? "The panel back into the studio's window (closing this window does it too)"
                                    : "The whole panel in a window of its own: as big as you like, on any screen.\n"
                                      "Each section has its own Pop out too; the panel's left edge in the studio - drag");
    grip_at_["poppanel"] = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
}

float App::list_h(const char* key, float want, float cap, float reserve) {
    const std::string k = std::string(key) + (list_ctx_ == 2 ? "@w" : list_ctx_ == 1 ? "@p" : "");
    const float own = list_ctx_ == 2 ? 0 : ui_num(set_.ui, "list_h", k);   // (S92: in a section's window its window's edge decides)
    float h = std::min(want, cap);
    if (own > 0) h = std::max(40.0f, own);
    else if (list_ctx_ == 2) {   // the rest of its window, few rows or many, over what is under it (S92: as drawn last frame; at
        const auto b = list_below_.find(k);   // first the caller's guess) and never less than in the panel
        h = std::max(h, ImGui::GetContentRegionAvail().y - (b != list_below_.end() ? b->second : reserve + 8) - 2);
    }
    else if (list_ctx_ == 1) h = std::min(want, std::max(cap, ImGui::GetWindowHeight() * 0.45f));               // a bigger part of it
    h = std::floor(std::max(h, 24.0f));
    list_last_[k] = h;
    return h;
}

void App::list_grip(const char* key, float x, float y, float w, float h) {
    const std::string k = std::string(key) + (list_ctx_ == 2 ? "@w" : list_ctx_ == 1 ? "@p" : "");
    if (list_ctx_ == 2) {   // 30.11.2026 (S92, the player: "these windows stretched as I like"): in a section's window no edge of
        list_y1_[k] = y;    // its own - the window's edge makes the list taller or lower; cat_end measures what is under it
        list_win_.push_back(k);
        return;
    }
    const float gh = 7.0f;
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::InvisibleButton(("###lgrip" + k).c_str(), ImVec2(std::max(w, 1.0f), gh));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (ImGui::IsItemActivated()) { grip_v0_ = h; grip_m0_ = io.MousePos.y; }
    // 08.11.2026 (S22b): only in a drag - a double click (held a moment) set its own size, and the hold put the old one back
    if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) ui_put(set_.ui, "list_h", k, std::clamp(grip_v0_ + io.MousePos.y - grip_m0_, 40.0f, 4000.0f));
    if (ImGui::IsItemDeactivated()) save_settings();
    if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { ui_put(set_.ui, "list_h", k, 0); save_settings(); }
    if (!act && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Drag: taller or lower; double click: its usual height");   // (S94: not always every row - most lists stop at a few)
    ImDrawList* dl = ImGui::GetWindowDrawList();   // three short dashes in its middle, a line under the mouse
    const ImU32 col = ImGui::GetColorU32(act ? ImGuiCol_SeparatorActive : hov ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
    const float cx = std::floor(x + w * 0.5f), cy = std::floor(y + gh * 0.5f) + 0.5f;
    if (hov || act) dl->AddLine(ImVec2(x + 2, cy), ImVec2(x + w - 2, cy), col, 2.0f);
    else
        for (int i = -1; i <= 1; i++) dl->AddLine(ImVec2(cx + i * 8 - 3, cy), ImVec2(cx + i * 8 + 3, cy), col, 2.0f);
    grip_at_[k] = {x + w * 0.5f, y + gh * 0.5f};
}

// 30.11.2026 (S94, the player: "windows with lists must stretch... as I like"): a window opens at the size the player last dragged
// it to (settings.json "ui" "win_w", "win_h"; never over the studio's window), else at def; win_kept after its Begin keeps a size
// dragged with the mouse as the mouse lets go (not one the window took by itself)
void App::win_keep(const char* key, ImVec2 def) {
    const float w = ui_num(set_.ui, "win_w", key), h = ui_num(set_.ui, "win_h", key);
    const ImVec2 ws = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize(ImVec2(w > 0 ? std::min(w, ws.x) : def.x, h > 0 ? std::min(h, ws.y) : def.y), ImGuiCond_Appearing);
}

void App::win_kept(const char* key) {
    const ImVec2 s = ImGui::GetWindowSize();
    if (ImGui::IsWindowAppearing()) drag_seen_.erase(key);
    if (!drag_done(key, s.x, s.y)) return;
    ui_put(set_.ui, "win_w", key, s.x);
    ui_put(set_.ui, "win_h", key, s.y);
    save_settings();
}

bool App::drag_done(const std::string& key, float a, float b) {   // a or b changed while the mouse was down, and it is up now
    const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    const auto it = drag_seen_.find(key);
    if (it == drag_seen_.end()) {
        drag_seen_[key] = {a, b, 0};
        return false;
    }
    std::array<float, 3>& v = it->second;
    if (fabsf(a - v[0]) > 0.5f || fabsf(b - v[1]) > 0.5f) {
        if (down) v[2] = 1;
        v[0] = a;
        v[1] = b;
    }
    if (v[2] > 0 && !down) {
        v[2] = 0;
        return true;
    }
    return false;
}

// 30.11.2026 (S94): the tree's width (its right edge, ImGui's own resize) kept as the player drags it - ImGui gave it back only
// while the studio ran (no imgui.ini); at the start never so wide that the view has no room (ImGui takes the width only then)
float App::tree_w() {
    const float w = ui_num(set_.ui, "panel_w", "tree");
    return w > 0 ? std::min(w, std::max(160.0f, ImGui::GetMainViewport()->WorkSize.x - 240.0f)) : 320.0f;
}

void App::tree_drawn() {   // after the tree's EndChild
    tree_w_now_ = ImGui::GetItemRectSize().x;
    grip_at_["tree"] = {ImGui::GetItemRectMax().x + 1, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};
    if (!drag_done("tree", tree_w_now_, 0)) return;
    ui_put(set_.ui, "panel_w", "tree", tree_w_now_);
    save_settings();
}

// 30.11.2026 (S94): a form ImGui fits to what it holds grows down as a list in it is dragged taller - it moves up and left to stay
// on the screen, its buttons in sight (in it, before its End; from the next frame - this one is drawn whole where it was). On the
// screen it is on, as ImGui keeps a window of its own: out of the studio's window (Pop out, a second screen) that screen, in it
// the studio's window; while the player moves it, it goes where the mouse takes it
void App::keep_on_screen() {
    ImGuiContext& g = *GImGui;
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    if (g.MovingWindow && g.MovingWindow->RootWindowDockTree == w->RootWindowDockTree) return;
    float x0 = w->Viewport->WorkPos.x, y0 = w->Viewport->WorkPos.y, x1 = x0 + w->Viewport->WorkSize.x, y1 = y0 + w->Viewport->WorkSize.y;
    if (w->ViewportOwned && g.PlatformIO.Monitors.Size > 0) {
        const ImGuiPlatformMonitor* m = ImGui::GetViewportPlatformMonitor(w->Viewport);
        x0 = m->WorkPos.x, y0 = m->WorkPos.y, x1 = x0 + m->WorkSize.x, y1 = y0 + m->WorkSize.y;
    }
    const ImVec2 p = w->Pos, s = w->Size;
    const ImVec2 to(std::max(x0, std::min(p.x, x1 - s.x)), std::max(y0, std::min(p.y, y1 - s.y)));
    if (fabsf(to.x - p.x) > 0.5f || fabsf(to.y - p.y) > 0.5f) ImGui::SetWindowPos(to);
}

void App::panel_grip(const char* key, float x, float y, float h, float pw, float lo, float hi) {
    const float gw = ImGui::GetStyle().ItemSpacing.x;   // the gap left of the panel
    ImGui::SetCursorScreenPos(ImVec2(x - gw, y));
    ImGui::InvisibleButton("###pgrip", ImVec2(gw, std::max(h, 1.0f)));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActivated()) { grip_v0_ = pw; grip_m0_ = io.MousePos.x; }
    if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f))   // (S22b) only in a drag, as the lists'
        ui_put(set_.ui, "panel_w", key, std::clamp(grip_v0_ - (io.MousePos.x - grip_m0_), lo, hi));
    if (ImGui::IsItemDeactivated()) save_settings();
    if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { ui_put(set_.ui, "panel_w", key, 0); save_settings(); }
    if (!act && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Drag: the panel wider or narrower; double click: its own width");
    if (hov || act)
        ImGui::GetWindowDrawList()->AddLine(ImVec2(x - gw * 0.5f, y + 2), ImVec2(x - gw * 0.5f, y + h - 2),
                                            ImGui::GetColorU32(act ? ImGuiCol_SeparatorActive : ImGuiCol_SeparatorHovered), 2.0f);
    grip_at_["pgrip"] = {x - gw * 0.5f, y + h * 0.5f};
}

// 09.11.2026 (S29, player: "why can't I move the divider between the two views - make the perspective view smaller, the camera's
// larger"): the gap between the game camera's view and the free view (at x, gap wide) - drag: the camera's view wider or narrower,
// the free view the other way, neither under lo; double click: half and half. Kept as the camera's share of both (0: half)
void App::split_grip(float x, float y, float gap, float h, float w, float full, float lo) {
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::InvisibleButton("###sgrip", ImVec2(std::max(gap, 1.0f), std::max(h, 1.0f)));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActivated()) { grip_v0_ = w; grip_m0_ = io.MousePos.x; }
    if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f) && full > 0)
        ui_put(set_.ui, "split", "scene", std::clamp(grip_v0_ + (io.MousePos.x - grip_m0_), lo, std::max(lo, full - lo)) / full * 10000.0f);   // (kept whole: in 1/10000)
    if (ImGui::IsItemDeactivated()) save_settings();
    if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { ui_put(set_.ui, "split", "scene", 0); save_settings(); }
    if (!act && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Drag: the camera's view wider or narrower; double click: half and half");
    ImDrawList* dl = ImGui::GetWindowDrawList();   // three short dashes in its middle, a line under the mouse
    const ImU32 col = ImGui::GetColorU32(act ? ImGuiCol_SeparatorActive : hov ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
    const float cx = std::floor(x + gap * 0.5f) + 0.5f, cy = std::floor(y + h * 0.5f);
    if (hov || act) dl->AddLine(ImVec2(cx, y + 2), ImVec2(cx, y + h - 2), col, 2.0f);
    else
        for (int i = -1; i <= 1; i++) dl->AddLine(ImVec2(cx, cy + i * 8 - 3), ImVec2(cx, cy + i * 8 + 3), col, 2.0f);
    grip_at_["sgrip"] = {x + gap * 0.5f, y + h * 0.5f};
    split_w_now_ = w;
    split_free_now_ = full - w;
}

// 08.11.2026 (S22b): the pages of a room whose view the Script drawer goes under (the room has a script)
bool App::drawer_page() {
    if (!sel_.f) return false;
    switch (sel_.k) {
    case K_ENEMIES: case K_ITEMS: case K_PIECES: case K_SCRIPT: case K_DOORS: case K_ZONES: case K_CAMS: case K_COLL: case K_TRIGS:
    case K_DISPLAY: case K_CCOLL: case K_LIGHTS: break;
    default: return false;
    }
    Loaded* L = load(sel_.f);
    return L && L->c.is_room && !L->c.room.script_dir.empty();
}

// the drawer's top edge (the gap over it): drag - taller or lower, double click - its own height (a part of the room's)
void App::drawer_grip(float x, float y, float w, float gap, float dh, float lo, float hi) {
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::InvisibleButton("###dgrip", ImVec2(std::max(w, 1.0f), gap));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();
    if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (ImGui::IsItemActivated()) { grip_v0_ = dh; grip_m0_ = io.MousePos.y; }
    if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f))
        ui_put(set_.ui, "drawer", "h", std::clamp(grip_v0_ - (io.MousePos.y - grip_m0_), lo, hi));
    if (ImGui::IsItemDeactivated()) save_settings();
    if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { ui_put(set_.ui, "drawer", "h", 0); save_settings(); }
    if (!act && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Drag: the Script taller or lower; double click: its own height");
    ImDrawList* dl = ImGui::GetWindowDrawList();   // three short dashes in its middle, a line under the mouse
    const ImU32 col = ImGui::GetColorU32(act ? ImGuiCol_SeparatorActive : hov ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
    const float cx = std::floor(x + w * 0.5f), cy = std::floor(y + gap * 0.5f) + 0.5f;
    if (hov || act) dl->AddLine(ImVec2(x + 2, cy), ImVec2(x + w - 2, cy), col, 2.0f);
    else
        for (int i = -1; i <= 1; i++) dl->AddLine(ImVec2(cx + i * 8 - 3, cy), ImVec2(cx + i * 8 + 3, cy), col, 2.0f);
    grip_at_["dgrip"] = {x + w * 0.5f, y + gap * 0.5f};
}

// ---------------------------------------------------------------- the Timeline at the bottom of the studio
// 08.11.2026 (S22f, player: "the timeline must be at the bottom, and its window can be taken out separately - a pop-up"): the
// Script's Timeline in a strip along the bottom of the studio's window, as wide as it (under the tree, the view and the panel);
// its top edge - taller or lower (double click: as tall as its rows); Pop out - a window of its own (any screen, any size; Back or
// closing it - at the bottom again). The Script page asks for it (scenario_panel: stl_dock_want_), the strip is drawn the frame
// after it asked; out of the Script page its own window says where it shows
float App::tl_dock_height(float avail) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const float own = ui_num(set_.ui, "tl_dock", "h");
    const float rows = stl_h_ + st.WindowPadding.y * 2 + 2;   // its rows (last frame)
    const float hi = std::max(80.0f, std::floor(avail * 0.7f));   // the view keeps a third
    return std::floor(std::clamp(own > 0 ? own : std::max(rows, 150.0f), 60.0f, hi));
}

void App::tl_dock(float h, float gap, float hi) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    {   // its top edge (the gap over it): drag - taller or lower, double click - as tall as its rows
        ImGui::InvisibleButton("###tlgrip", ImVec2(std::max(w, 1.0f), gap));
        const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
        const ImGuiIO& io = ImGui::GetIO();
        if (hov || act) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        if (ImGui::IsItemActivated()) { grip_v0_ = h; grip_m0_ = io.MousePos.y; }
        if (act && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f))
            ui_put(set_.ui, "tl_dock", "h", std::clamp(grip_v0_ - (io.MousePos.y - grip_m0_), 60.0f, hi));
        if (ImGui::IsItemDeactivated()) save_settings();
        if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { ui_put(set_.ui, "tl_dock", "h", 0); save_settings(); }
        if (!act && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Drag: the Timeline taller or lower; double click: as tall as its rows");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 col = ImGui::GetColorU32(act ? ImGuiCol_SeparatorActive : hov ? ImGuiCol_SeparatorHovered : ImGuiCol_Separator);
        const float cx = std::floor(p.x + w * 0.5f), cy = std::floor(p.y + gap * 0.5f) + 0.5f;
        if (hov || act) dl->AddLine(ImVec2(p.x + 2, cy), ImVec2(p.x + w - 2, cy), col, 2.0f);
        else
            for (int i = -1; i <= 1; i++) dl->AddLine(ImVec2(cx + i * 8 - 3, cy), ImVec2(cx + i * 8 + 3, cy), col, 2.0f);
        grip_at_["tlgrip"] = {p.x + w * 0.5f, p.y + gap * 0.5f};
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + gap));
    ImGui::BeginChild("###tldock", ImVec2(w, h), ImGuiChildFlags_Borders);
    Loaded* L = stl_dock_want_ && stl_dock_f_ ? load(stl_dock_f_) : nullptr;
    if (L) tl_dock_body(*L, false);
    ImGui::EndChild();
}

void App::tl_dock_body(Loaded& L, bool own) {
    const ImGuiStyle& st = ImGui::GetStyle();
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    const float x1 = c0.x + ImGui::GetContentRegionAvail().x, fh = ImGui::GetFrameHeight();
    // at the right of its first row (where that row ended last frame): the event's name, Pop out / Back
    const char* word = own ? "Dock" : "Pop out";
    const float bw = ImGui::CalcTextSize(word).x + st.FramePadding.x * 2;
    const float bx = std::max(stl_row_x1_ + st.ItemSpacing.x, x1 - bw);
    const float tx0 = stl_row_x1_ + st.ItemSpacing.x * 3, tx1 = bx - st.ItemSpacing.x * 2;
    std::string ttl = stl_dock_disp_ ? scr_dock_title_ : stl_ev_title_;   // (S37v) Display's: what runs
    // 11.11.2026 (S38f): the flags the run set more, so that its actors are in the room (as the game plays it)
    if (!ttl.empty() && !scr_.story.empty() && scr_.f == L.c.file) ttl += "   (as the game plays it: " + scr_.story + ")";
    if (!ttl.empty() && tx1 - tx0 > 40) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float tw = ImGui::CalcTextSize(ttl.c_str()).x;
        dl->PushClipRect(ImVec2(tx0, c0.y), ImVec2(tx1, c0.y + fh), true);
        dl->AddText(ImVec2(std::max(tx0, tx1 - tw), c0.y + st.FramePadding.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), ttl.c_str());
        dl->PopClipRect();
    }
    ImGui::SetCursorScreenPos(ImVec2(bx, c0.y));
    if (ImGui::Button(own ? "Dock###tlpop" : "Pop out###tlpop", ImVec2(bw, 0))) pop_toggle(kPopTl, !own);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", own ? "The Timeline back at the bottom of the studio (closing this window does it too)"
                                    : "The Timeline in a window of its own: as big as you like, on any screen.\nClosing that window brings it back");
    ImGui::SetCursorScreenPos(c0);
    stl_row_x1_ = c0.x;
    // 11.11.2026 (S37v, the player: "this timeline of the script in Display - bring it to the look and functions of the Script
    // mode"): Display's Script asked for it - its timeline (ui_script_vm.cpp)
    if (stl_dock_disp_ || sel_.k == K_SCRIPT) scr_timeline(L, L.ed.disp);   // 13.12.2026 (S125): the Script page's Timeline is this one
    else scn_timeline(L);   // (a Wait dragged there rebuilt the model: nothing after it uses the model this frame)
}

void App::tl_dock_frame_end() {
    PopWin& p = pop_[kPopTl];
    if (p.on) {   // its own window: the Timeline, or where it shows
        Loaded* L = stl_dock_want_ && stl_dock_f_ ? load(stl_dock_f_) : nullptr;
        p.title = "Timeline";
        pop_begin(kPopTl);
        if (L) tl_dock_body(*L, true);
        else {
            ImGui::TextDisabled("%s", "The Timeline shows here while a room's Script page has it on");
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - pop_btn_w(kPopTl)));
            if (ImGui::Button("Dock###tlpop")) pop_toggle(kPopTl, false);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The Timeline back at the bottom of the studio (closing this window does it too)");
        }
        pop_end();
    }
    stl_dock_last_ = stl_dock_want_;
    stl_dock_want_ = false;
    stl_dock_disp_ = false;   // (S37v)
}

// --panel-probe <dir> (checks; --shot, --select STxx --item display): the panel's left edge dragged 240 px to the left, Pieces in
// a window of its own with Marks, its window 120 px lower (S92: its table too, no edge of its own there; it was the table's
// edge dragged up), the whole panel out, all back, a double click on the edge; (S92) Script in a window of its own with its list
// open, the window 200 px taller, Page through on, back in the panel, its list's bottom edge dragged 100 px down and a double
// click on it; a shot of the studio at each stage and panel_probe.txt in <dir> (S92: written at each line)
void App::panel_probe() {
    if (panel_probe_.empty() || panel_probe_n_ < 0) return;
    const auto at = [&](const char* k) { const auto it = grip_at_.find(k); return it == grip_at_.end() ? std::array<float, 2>{-1, -1} : it->second; };
    if (panel_probe_n_ == 0 && (frame_no < 90 || at("pgrip")[0] < 0 || busy())) return;   // the room shown, its work done
    const int n = ++panel_probe_n_;
    ImGuiIO& io = ImGui::GetIO();
    const fs::path dir = u8path(panel_probe_);
    auto line = [&](const std::string& s) {   // (S92) the file written at each line: a run cut short keeps what it found
        panel_log_ += s + "\n";
        if (FILE* t = fopen(path_u8(dir / "panel_probe.txt").c_str(), "w")) {
            fputs(panel_log_.c_str(), t);
            fclose(t);
        }
    };
    auto snap = [&](const char* name) { snap_path = path_u8(dir / name); line(strfmt("shot %s", name)); };
    auto wins = [&] {
        std::string s;
        for (int k = kPopPanel; k < kPopN; k++)
            if (pop_[k].on) s += strfmt("  window %d \"%s\": at %.0f,%.0f %.0fx%.0f\n", k, pop_[k].title.c_str(), pop_[k].pos[0], pop_[k].pos[1],
                                        pop_[k].size[0], pop_[k].size[1]);
        return s.empty() ? std::string("  no window out\n") : s;
    };
    auto hts = [&] {
        std::string s;
        for (auto& kv : list_last_) s += strfmt(" %s %.0f", kv.first.c_str(), kv.second);
        return s;
    };
    static float w0 = 0, h0 = 0;
    static std::array<float, 2> g;
    auto done = [&] {
        if (FILE* t = fopen(path_u8(dir / "panel_probe.txt").c_str(), "w")) {
            fputs(panel_log_.c_str(), t);
            fclose(t);
        }
        panel_probe_n_ = -1;
    };
    if (!pop_probe_.empty()) {   // with --pop-probe: the panel and Marks in real windows, left out for their pictures (main.cpp)
        if (n == 1) {
            pop_toggle(kPopPanel, true);
            pop_toggle(kPopCat + kCatMarks, true);
        }
        if (n == 30) {
            line(strfmt("the panel and Marks out, real windows:\n%s", wins().c_str()));
            done();
        }
        return;
    }
    // each shot before the step's change (a shot is this frame's picture)
    if (n == 1) {
        w0 = panel_w_now_;
        line(strfmt("start: the panel %.0f px wide; lists:%s", w0, hts().c_str()));
        snap("p0_start.png");
    }
    if (n == 3) { g = at("pgrip"); io.AddMousePosEvent(g[0], g[1]); }
    if (n == 5) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 6 && n <= 15) io.AddMousePosEvent(g[0] - 24.0f * (n - 5), g[1]);
    if (n == 17) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 20) {
        line(strfmt("the edge dragged 240 px left: the panel %.0f px wide (%s), kept %.0f", panel_w_now_, fabsf(panel_w_now_ - w0 - 240) < 1.5f ? "ok" : "BAD",
                    ui_num(set_.ui, "panel_w", "all")));
        snap("p1_wider.png");
    }
    if (n == 21) {
        pop_toggle(kPopCat + kCatPieces, true);
        pop_toggle(kPopCat + kCatMarks, true);
    }
    if (n == 23)   // both over the left of the studio: the panel's lines for them in the shot
        for (int i = 0; i < 2; i++) {
            PopWin& p = pop_[kPopCat + (i ? kCatPieces : kCatMarks)];
            p.pos[0] = 16.0f + 300 * i;
            p.pos[1] = 60.0f + 20 * i;
            p.size[0] = 560;
            p.size[1] = 780.0f - 20 * i;
            p.place = true;
        }
    if (n == 27) {
        h0 = list_last_.count("dpt@w") ? list_last_["dpt@w"] : 0;
        line(strfmt("Pieces and Marks out: the pieces' table %.0f px tall in its window, the marks' list %.0f\n%s", h0,
                    list_last_.count("dmlist@w") ? list_last_["dmlist@w"] : 0.0f, wins().c_str()));
        snap("p2_sections_out.png");
    }
    if (n == 28) {   // 30.11.2026 (S92): no edge of its own in its window - the window 120 px lower, as the player makes it
        PopWin& p = pop_[kPopCat + kCatPieces];
        p.size[1] -= 120;
        p.place = true;
    }
    if (n == 41) {
        const float h1 = list_last_.count("dpt@w") ? list_last_["dpt@w"] : 0;
        line(strfmt("its window 120 px lower: the table %.0f px (%s)", h1, fabsf(h1 - (h0 - 120)) < 1.5f ? "ok" : "BAD"));
        snap("p3_list_lower.png");
    }
    if (n == 42) {
        pop_toggle(kPopCat + kCatPieces, false);
        pop_toggle(kPopCat + kCatMarks, false);
        pop_toggle(kPopPanel, true);
    }
    if (n == 50) {
        line(strfmt("the whole panel out: the studio keeps %.0f px for it; lists:%s\n%s", panel_w_now_, hts().c_str(), wins().c_str()));
        snap("p4_panel_out.png");
    }
    if (n == 51) pop_toggle(kPopPanel, false);
    if (n == 54) { g = at("pgrip"); io.AddMousePosEvent(g[0], g[1]); }
    if (n == 56 || n == 60) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 57 || n == 61) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 66) {
        line(strfmt("all back, a double click on the edge: the panel %.0f px wide (%s), kept %.0f\n%s", panel_w_now_, fabsf(panel_w_now_ - w0) < 1.5f ? "ok" : "BAD",
                    ui_num(set_.ui, "panel_w", "all"), wins().c_str()));
        line(strfmt("lists:%s", hts().c_str()));
        snap("p5_back.png");
    }
    // 30.11.2026 (S92): Display's Script in a window of its own, "Other routines" open - its list takes the rest of the window
    // over what follows it, the whole list shown; the window 200 px taller - the list 200 px taller; Page through on - the list
    // over all that shows then; back in the panel - the list's bottom edge dragged 100 px down, a double click on it (each shot
    // before its step's change, as above)
    static int held = 0;
    static float s1 = 0;
    const char* sk = "dslist@w";
    auto fit = [&](const char* what) {
        const PopWin& p = pop_[kPopCat + kCatScript];
        const float h = list_last_.count(sk) ? list_last_[sk] : 0, bot = list_y1_.count(sk) ? list_y1_[sk] : 0;   // (its bottom edge)
        const float below = list_below_.count(sk) ? list_below_[sk] : -1;
        const float left = p.pos[1] + p.size[1] - ImGui::GetStyle().WindowPadding.y - (bot + below);
        const float all = rows_h(std::max(scr_list_rows_, 3), ImGui::GetTextLineHeightWithSpacing());
        line(strfmt("%s: the window %.0fx%.0f, the list %.0f px for its %d rows (they want %.0f: %s), under it %.0f, left at the window's "
                    "bottom %.0f (%s)", what, p.size[0], p.size[1], h, scr_list_rows_, all, h + 0.5f >= all ? "all shown" : "NOT ALL SHOWN",
                    below, left, fabsf(left - 2) < 1.5f ? "ok" : "BAD"));
        return h;
    };
    if (n == 67) {
        list_open_ = true;   // (its section open in the panel too: scr_panel)
        pop_toggle(kPopCat + kCatScript, true);
    }
    if (n == 69) {   // over the left of the studio
        PopWin& p = pop_[kPopCat + kCatScript];
        p.pos[0] = 16.0f;
        p.pos[1] = 60.0f;
        p.size[0] = 560;
        p.size[1] = 560;
        p.place = true;
    }
    if (n == 75 && !(scr_cen_ && !scr_cen_job_.valid()) && ++held < 900) { panel_probe_n_--; return; }   // the cutscenes counted
    if (n == 78) {
        s1 = fit("Script out");
        snap("p6_script_out.png");
    }
    if (n == 79) {
        PopWin& p = pop_[kPopCat + kCatScript];
        p.size[1] += 200;
        p.place = true;
    }
    if (n == 84) {
        const float h = fit("its window 200 px taller");
        line(strfmt("  the list %.0f px taller (%s)", h - s1, fabsf(h - s1 - 200) < 1.5f ? "ok" : "BAD"));
        snap("p7_script_taller.png");
    }
    if (n == 85) {
        scr_on_ = true;   // Page through on, as its box does
        scr_play_ = false;
        if (scr_tick_ == 0) scr_jump_ = true;
    }
    if (n == 90 && !scr_.tl && ++held < 1800) { panel_probe_n_--; return; }   // the run
    if (n == 96) {
        fit("Page through on");
        snap("p8_script_paging.png");
    }
    if (n == 97) pop_toggle(kPopCat + kCatScript, false);
    if (n == 100) {
        s1 = list_last_.count("dslist") ? list_last_["dslist"] : 0;
        line(strfmt("Script back in the panel: the list %.0f px for its %d rows", s1, scr_list_rows_));
        g = at("dslist");
        io.AddMousePosEvent(g[0], g[1]);
    }
    if (n == 102) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 103 && n <= 107) io.AddMousePosEvent(g[0], g[1] + 20.0f * (n - 102));
    if (n == 109) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 113) {
        const float h = list_last_.count("dslist") ? list_last_["dslist"] : 0;
        line(strfmt("its bottom edge dragged 100 px down: %.0f px (%s), kept %.0f", h, fabsf(h - s1 - 100) < 1.5f ? "ok" : "BAD",
                    ui_num(set_.ui, "list_h", "dslist")));
        snap("p9_script_list_taller.png");
        g = at("dslist");
        io.AddMousePosEvent(g[0], g[1]);
    }
    if (n == 115 || n == 119) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 116 || n == 120) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 125) {
        const float h = list_last_.count("dslist") ? list_last_["dslist"] : 0;
        line(strfmt("a double click on it: %.0f px (%s), kept %.0f", h, fabsf(h - s1) < 1.5f ? "ok" : "BAD", ui_num(set_.ui, "list_h", "dslist")));
        line(strfmt("lists:%s", hts().c_str()));
        list_open_ = false;
        done();
    }
}

// --grow-probe <dir> (checks; --shot, --select STxx --item script): 30.11.2026 (S94, the player: "windows with lists must stretch...
// as I like") - on the Script page the events and the lines each 60 px taller by their bottom edge and a double click on it; a
// Music block's form: its room music list 100 px taller (the form still on the screen) and the double click, the form shut with
// Cancel; the Cheats window's corner 100 px right and 80 px up, the window shut and opened again (at that size); the tree's right
// edge 80 px right and back; All texts with its longest text picked: the table 100 px lower and the double click. A shot at each
// stage and grow_probe.txt in <dir> (written at each line)
void App::grow_probe() {
    if (grow_probe_.empty() || grow_probe_n_ < 0) return;
    const fs::path dir = u8path(grow_probe_);
    auto line = [&](const std::string& s) {
        grow_log_ += s + "\n";
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (FILE* t = fopen(path_u8(dir / "grow_probe.txt").c_str(), "w")) {
            fputs(grow_log_.c_str(), t);
            fclose(t);
        }
    };
    const auto at = [&](const char* k) { const auto it = grip_at_.find(k); return it == grip_at_.end() ? std::array<float, 2>{-1, -1} : it->second; };
    // the room's Script page drawn, its work done (not busy(): that waits for this probe - the end shot after it)
    if (grow_probe_n_ == 0 && (frame_no < 90 || at("scnev")[0] < 0 || job_ != nullptr || (lib_job_ && !lib_.ready))) {
        if (frame_no > 4000) {   // never: the run ends (its end shot) rather than waits for its time out
            line("the Script page's events: not drawn in 4000 frames - BAD");
            grow_probe_n_ = -1;
        }
        return;
    }
    const int n = ++grow_probe_n_;
    ImGuiIO& io = ImGui::GetIO();
    auto snap = [&](const char* name) { snap_path = path_u8(dir / name); line(strfmt("shot %s", name)); };
    auto ht = [&](const char* k) { const auto it = list_last_.find(k); return it == list_last_.end() ? -1.0f : it->second; };
    auto ok = [](float a, float b) { return a >= 0 && b >= 0 && fabsf(a - b) < 1.5f ? "ok" : "BAD"; };   // (-1: not drawn)
    auto hts = [&] {
        std::string s;
        for (auto& kv : list_last_) s += strfmt(" %s %.0f", kv.first.c_str(), kv.second);
        return s;
    };
    static std::array<float, 2> g;
    static float h0 = 0, w0 = 0;
    static ImVec2 s0;
    static int held = 0;
    auto hold = [&](bool wait, int most, const char* what) {   // the step again next frame while wait, most frames at most
        if (wait && ++held < most) {
            grow_probe_n_--;
            return true;
        }
        if (wait) line(strfmt("%s: not there in %d frames - BAD", what, most));
        held = 0;
        return false;
    };
    // a list's bottom edge: the mouse on it at s, down, dy in 5 moves, up; at s+13 its height (dy more, kept), a double click on
    // it at s+15 and s+19; at s+24 its height again (its own, none kept)
    auto edge = [&](const char* k, int s, float dy, const char* what, const char* shot) {
        if (n == s) {
            h0 = ht(k);
            g = at(k);
            io.AddMousePosEvent(g[0], g[1]);
        }
        if (n == s + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (n >= s + 3 && n <= s + 7) io.AddMousePosEvent(g[0], g[1] + dy * (float)(n - s - 2) / 5.0f);
        if (n == s + 9) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (n == s + 13) {
            const float h = ht(k), kept = ui_num(set_.ui, "list_h", k);
            line(strfmt("%s: its bottom edge dragged %+.0f px: %.0f -> %.0f px (%s), kept %.0f (%s)", what, dy, h0, h, ok(h, h0 + dy),
                        kept, ok(kept, h)));
            snap(shot);
            g = at(k);
            io.AddMousePosEvent(g[0], g[1]);
        }
        if (n == s + 15 || n == s + 19) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (n == s + 16 || n == s + 20) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (n == s + 24) {
            const float h = ht(k), kept = ui_num(set_.ui, "list_h", k);
            line(strfmt("%s: a double click on it: %.0f px (%s), kept %.0f (%s)", what, h, ok(h, h0), kept, kept == 0 ? "ok" : "BAD"));
        }
    };
    if (n == 1) {   // each run from the usual heights and size: the player's own put aside in memory only (--shot saves no settings)
        for (const char* k : {"scnev", "scncmd", "blkmus", "alltexts"}) ui_put(set_.ui, "list_h", k, 0);
        ui_put(set_.ui, "win_w", "cheats", 0);
        ui_put(set_.ui, "win_h", "cheats", 0);
    }
    if (n == 2) {
        line(strfmt("start: the Script page; lists:%s", hts().c_str()));
        snap("g0_script.png");
    }
    edge("scnev", 3, 60, "the Script page's events", "g1_events_taller.png");
    edge("scncmd", 30, 60, "the Script page's lines", "g2_lines_taller.png");
    if (n == 56) scn_blk_form_req_ = BLK_MUSIC;   // the form of a Music block, as "+ Add" opens it
    if (n == 60 && hold(at("blkmus")[0] < 0, 1800, "the room music list of a Music block's form")) return;
    if (n == 62) line(strfmt("a Music block's form: its room music list %.0f px", ht("blkmus")));
    edge("blkmus", 64, 100, "the room music list", "g3_music_taller.png");
    if (n == 78) {   // the form taller still on the screen (keep_on_screen)
        const std::array<float, 2> f = at("blkform");
        const float bot = ImGui::GetMainViewport()->WorkPos.y + ImGui::GetMainViewport()->WorkSize.y;
        line(strfmt("the form: %.0f..%.0f px, the screen's bottom %.0f (%s)", f[0], f[1], bot, f[0] >= 0 && f[1] <= bot + 0.5f ? "ok" : "BAD"));
    }
    if (n == 90) {   // the form shut with its Cancel
        g = at("blkcancel");
        io.AddMousePosEvent(g[0], g[1]);
    }
    if (n == 92) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 93) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 97)
        line(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ? "Cancel: a popup still open - BAD" : "Cancel: the form shut, ok");
    if (n == 98) show_cheats_ = true;
    auto cheats = [&](const char* what, const char* shot) {
        const ImGuiWindow* cw = ImGui::FindWindowByName("###cheats");
        const ImVec2 s = cw ? cw->Size : ImVec2(0, 0);
        const float kw = ui_num(set_.ui, "win_w", "cheats"), kh = ui_num(set_.ui, "win_h", "cheats");
        line(strfmt("%s: %.0fx%.0f (%s), kept %.0fx%.0f (%s)", what, s.x, s.y, fabsf(s.x - s0.x - 100) < 1.5f && fabsf(s.y - s0.y + 80) < 1.5f ? "ok" : "BAD",
                    kw, kh, fabsf(kw - s0.x - 100) < 1.5f && fabsf(kh - s0.y + 80) < 1.5f ? "ok" : "BAD"));
        snap(shot);
    };
    if (n == 104) {   // its bottom right corner
        if (const ImGuiWindow* cw = ImGui::FindWindowByName("###cheats")) {
            s0 = cw->Size;
            g = {cw->Pos.x + cw->Size.x - 3, cw->Pos.y + cw->Size.y - 3};
            line(strfmt("the Cheats window: %.0fx%.0f", s0.x, s0.y));
        } else
            line("the Cheats window: not there - BAD");
        io.AddMousePosEvent(g[0], g[1]);
    }
    if (n == 106) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 107 && n <= 111) io.AddMousePosEvent(g[0] + 20.0f * (float)(n - 106), g[1] - 16.0f * (float)(n - 106));
    if (n == 113) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 118) cheats("its corner dragged 100 px right and 80 px up", "g4_cheats_resized.png");
    if (n == 119) show_cheats_ = false;
    if (n == 123) show_cheats_ = true;
    if (n == 129) cheats("shut and opened again", "g5_cheats_again.png");
    if (n == 130) show_cheats_ = false;
    if (n == 134) {   // the tree's right edge
        w0 = tree_w_now_;
        g = at("tree");
        io.AddMousePosEvent(g[0], g[1]);
    }
    if (n == 136) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 137 && n <= 141) io.AddMousePosEvent(g[0] + 16.0f * (float)(n - 136), g[1]);
    if (n == 143) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 148) {
        const float kept = ui_num(set_.ui, "panel_w", "tree");
        line(strfmt("the tree's right edge dragged 80 px right: %.0f -> %.0f px (%s), kept %.0f (%s)", w0, tree_w_now_, ok(tree_w_now_, w0 + 80),
                    kept, ok(kept, tree_w_now_)));
        snap("g6_tree_wider.png");
        g = at("tree");
        io.AddMousePosEvent(g[0], g[1]);
    }
    if (n == 150) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n >= 151 && n <= 155) io.AddMousePosEvent(g[0] - 16.0f * (float)(n - 150), g[1]);
    if (n == 157) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 162) {
        const float kept = ui_num(set_.ui, "panel_w", "tree");
        line(strfmt("and 80 px back: %.0f px (%s), kept %.0f (%s)", tree_w_now_, ok(tree_w_now_, w0), kept, ok(kept, tree_w_now_)));
    }
    if (n == 163) pick_folder(kPageTexts);
    if (n == 166 && hold(!(tx_loaded_ && !tx_rows_.empty()), 3600, "All texts read")) return;
    if (n == 167 && !tx_rows_.empty()) {   // its longest text picked: the editor under the table
        size_t best = 0;
        for (size_t k = 1; k < tx_rows_.size(); k++)
            if (tx_rows_[k].game.size() > tx_rows_[best].game.size()) best = k;
        tx_pick_ = (int)best;
        tx_scroll_ = true;
        line(strfmt("All texts: %d texts, the longest picked (%s)", (int)tx_rows_.size(), tx_rows_[best].id.c_str()));
    }
    if (n == 172 && hold(at("alltexts")[0] < 0, 600, "the edge under the All texts table")) return;
    edge("alltexts", 174, -100, "the All texts table", "g7_texts_lower.png");
    if (n == 200) {
        line(strfmt("lists:%s", hts().c_str()));
        grow_probe_n_ = -1;
    }
}

// --split-probe <dir> (checks; --shot, --select STxx --item display): Page through on; the gap between the game camera's view and
// the free view dragged 200 px right, 300 px left, 1500 px left (the least width), a double click (half and half); a shot at each
// stage and split_probe.txt in <dir>
void App::split_probe() {
    if (split_probe_.empty() || split_probe_n_ < 0) return;
    const fs::path dir = u8path(split_probe_);
    auto line = [&](const std::string& s) { split_log_ += s + "\n"; };
    auto done = [&] {
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (FILE* t = fopen(path_u8(dir / "split_probe.txt").c_str(), "w")) {
            fputs(split_log_.c_str(), t);
            fclose(t);
        }
        split_probe_n_ = -1;
    };
    if (split_probe_n_ == 0) {   // the room shown, its work done; Page through on until the camera's view is beside the free view
        if (frame_no < 90 || job_ != nullptr || sel_.k != K_DISPLAY) return;   // (busy() holds the end shot for it)
        if (!scr_on_) {
            scr_on_ = true;
            scr_start_ = 0;
            scr_tick_ = 0;
            scr_scene_ = -1;
            scr_.sig.clear();
        }
        if (split_w_now_ <= 0) {
            if (frame_no > 4000) {
                line("the camera's view never came beside the free view: BAD");
                done();
            }
            return;
        }
    }
    const int n = ++split_probe_n_;
    ImGuiIO& io = ImGui::GetIO();
    auto snap = [&](const char* name) { snap_path = path_u8(dir / name); line(strfmt("shot %s", name)); };
    static float w0 = 0;
    static std::array<float, 2> g;
    auto kept = [&] { return ui_num(set_.ui, "split", "scene") / 10000.0f; };
    auto drag = [&](int from, float dx) {   // frames from..from+14: to the gap, down, ten moves, up
        if (n == from) { g = grip_at_["sgrip"]; io.AddMousePosEvent(g[0], g[1]); }
        if (n == from + 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (n >= from + 3 && n <= from + 12) io.AddMousePosEvent(g[0] + dx * (n - from - 2) / 10.0f, g[1]);
        if (n == from + 14) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    };
    auto check = [&](const char* what, float want, const char* shot) {
        line(strfmt("%s: the camera's view %.0f px (want %.0f: %s), the free view %.0f px, kept %.3f", what, split_w_now_, want,
                    fabsf(split_w_now_ - want) < 1.5f ? "ok" : "BAD", split_free_now_, kept()));
        snap(shot);
    };
    if (n == 1) {
        w0 = split_w_now_;
        line(strfmt("start: the camera's view %.0f px, kept %.3f", w0, kept()));
        snap("s0_start.png");
    }
    drag(3, 200);
    if (n == 20) check("the gap dragged 200 px right", w0 + 200, "s1_wider.png");
    drag(22, -300);
    if (n == 40) check("then 300 px left", w0 - 100, "s2_narrower.png");
    drag(42, -1500);
    if (n == 60) check("then 1500 px left", 160, "s3_least.png");
    if (n == 62) { g = grip_at_["sgrip"]; io.AddMousePosEvent(g[0], g[1]); }
    if (n == 64 || n == 68) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 65 || n == 69) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 76) {
        check("a double click on the gap", w0, "s4_half.png");
        line(strfmt("kept after the double click %.3f (%s)", kept(), kept() == 0 ? "ok" : "BAD"));
    }
    // (S30) the shapes of the camera's view: each picked - the picture's width over height against the shape's, as wide or as tall
    // as the view, the camera's height of view the same (the game's hor+); Auto in a window of 900 x 400 too; the list opened by a
    // click on it and closed by another
    static float fov0 = 0;
    auto shape_line = [&](int k, const char* where) {
        const float a = scene_pic_[0] / std::max(1.0f, scene_pic_[1]), want = scene_shape_aspect(k, scene_pic_[2], scene_pic_[3]);
        const bool fills = fabsf(scene_pic_[0] - scene_pic_[2]) < 0.5f || fabsf(scene_pic_[1] - scene_pic_[3]) < 0.5f;
        const bool exact = fabsf(scene_pic_[1] - scene_pic_[0] / want) <= 0.5f || fabsf(scene_pic_[0] - scene_pic_[1] * want) <= 0.5f;   // to a pixel
        const bool ok = scene_shape() == k && exact && fills && fabsf(v3d_scene_.fovy - fov0) < 1e-5f;
        line(strfmt("shape %s%s: the picture %.0f x %.0f in %.0f x %.0f, %.3f (want %.3f), the height of view %.2f deg: %s", scene_shape_name(k), where,
                    scene_pic_[0], scene_pic_[1], scene_pic_[2], scene_pic_[3], a, want, v3d_scene_.fovy * 57.29578f, ok ? "ok" : "BAD"));
    };
    const int k = (n - 80) / 6, f = (n - 80) % 6;
    if (n >= 80 && k < 9) {
        if (f == 0) scene_shape_put(k);
        if (f == 4) {
            if (k == 0) fov0 = v3d_scene_.fovy;
            shape_line(k, "");
            static const char* const shot[9] = {"s5_4x3.png", nullptr, nullptr, "s6_16x9.png", nullptr, nullptr, nullptr, "s7_32x9.png", "s8_auto.png"};
            if (shot[k]) snap(shot[k]);
        }
    }
    if (n == 134) pop_toggle(kPopScene, true);
    if (n == 136) {
        PopWin& p = pop_[kPopScene];
        p.pos[0] = 60;
        p.pos[1] = 90;
        p.size[0] = 900;
        p.size[1] = 400;
        p.place = true;
    }
    if (n == 142) {
        shape_line(8, " in a window of its own");
        snap("s8b_auto_window.png");
    }
    if (n == 143) {
        pop_toggle(kPopScene, false);
        scene_shape_put(3);
    }
    if (n == 146) { g = grip_at_["dshape"]; io.AddMousePosEvent(g[0], g[1]); }
    if (n == 148 || n == 155) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 149 || n == 156) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 153) snap("s9_list.png");
    if (n == 160) {
        line(strfmt("the list opened and closed by clicks on it: the shape still %s (%s), the camera's view %.0f px", scene_shape_name(scene_shape()),
                    scene_shape() == 3 ? "ok" : "BAD", split_w_now_));
        scene_shape_put(0);
        done();
    }
}

void App::view_3d(const FileContent& c) {
    const ActorPart* actor = nullptr;
    const MotionSet* ms = nullptr;
    const Motion* mo = nullptr;
    if (sel_.k == K_MOTION && sel_.a >= 0 && sel_.a < (int)c.actors.size()) {
        actor = &c.actors[sel_.a];
        int si = sel_.b / 10000, mi = sel_.b % 10000;
        if (si >= 0 && si < (int)c.motion_sets.size() && mi < (int)c.motion_sets[si].motions.size()) {
            ms = &c.motion_sets[si];
            mo = &ms->motions[mi];
        }
    }
    ImVec2 sz = ImGui::GetContentRegionAvail();
    const ImVec2 area0 = ImGui::GetCursorScreenPos();   // 08.11.2026 (S22b): the view's corner (the Script drawer goes under it)
    split_w_now_ = -1;   // (S29) split_grip says it again while the camera's view is beside the free view
    const bool place = (sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES || sel_.k == K_SCRIPT) && c.is_room;   // editor on the right
    const bool texp = sel_.k == K_PTEX;   // 31.10.2026: textures on the right
    const bool camp = sel_.k == K_CAMS && c.is_room;   // 01.11.2026 (4.2.12): the camera editor on the right (ui_cams.cpp)
    const bool collp = (sel_.k == K_COLL || sel_.k == K_TRIGS) && c.is_room;   // 01.11.2026 (4.2.13): collision, footsteps (ui_coll.cpp)
    const bool dispp = sel_.k == K_DISPLAY && c.is_room;   // 06.11.2026: what the room shows, the bake (ui_rooms.cpp)
    const bool ccp = sel_.k == K_CCOLL && c.is_room;       // 08.11.2026 (S22g): the camera collision (ui_camcoll.cpp)
    const bool lightp = sel_.k == K_LIGHTS && c.is_room;   // 09.11.2026 (S32): the light sources (ui_lights.cpp)
    // 08.11.2026 (S21, audit D8): Doors and Zones - a list with an inspector on the right (ui_doors.cpp); not while a door's
    // arrival is picked in this room
    const bool dzp = (sel_.k == K_DOORS || sel_.k == K_ZONES) && c.is_room && !(door_pick_.on && door_pick_.to == c.file);
    const bool own_panel = place || texp || camp || collp || dispp || dzp || ccp || lightp;
    // 15.12.2026 (S140): Polygon texture and Emissive open on this room - their sections at the top of the panel (tool_begin); a
    // page with no panel of its own gets one for them
    const bool tool_secs = c.is_room && ((poly_.open && poly_.f == sel_.f) || (emis_.open && emis_.f == sel_.f));
    const bool panel = own_panel || tool_secs;
    // 08.11.2026 (S18, audit D10: one width of the right panel): one width for every panel (it was 330 to 620 px by the kind of
    // panel, and the view and its buttons jumped between the sheets). 07.11.2026 (player: "let me scale this whole menu"): the width
    // its left edge was dragged to - now one for all (Display's, dragged before, taken once); Display's whole panel in a window of
    // its own leaves a strip with Show and Back. Pop out and the free sizes of the windows stay
    float pw = panel ? std::min(480.0f, sz.x * 0.45f) : 0;
    const char* pkey = "all";
    if (panel && ui_num(set_.ui, "panel_w", "all") <= 0 && ui_num(set_.ui, "panel_w", "display") > 0) {
        ui_put(set_.ui, "panel_w", "all", ui_num(set_.ui, "panel_w", "display"));
        for (const char* k : {"display", "place", "script", "cameras", "collision", "textures"}) ui_put(set_.ui, "panel_w", k, 0);
        save_settings();
    }
    const bool panel_out = dispp && pop_[kPopPanel].on;
    const float pw_lo = 240.0f, pw_hi = std::max(pw_lo, sz.x - 240.0f);
    if (panel && ui_num(set_.ui, "panel_w", pkey) > 0) pw = std::floor(std::clamp(ui_num(set_.ui, "panel_w", pkey), pw_lo, pw_hi));
    if (panel_out) pw = std::floor(ImGui::CalcTextSize("Show").x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().WindowPadding.x * 2 + 24);
    panel_w_now_ = panel ? pw : 0;
    if (panel) sz.x -= pw + ImGui::GetStyle().ItemSpacing.x;
    const float panel_h = sz.y;   // 06.11.2026: the panel's height (the view may be in a window of its own)
    // 08.11.2026 (S22b, D8, PLAN_43 S6): the Script drawer under the view of a room's page (the status bar's Script, Ctrl+J): the
    // view over it, the panel beside both; its top edge - drag: taller or lower, double click: its own height.
    // 16.11.2026 (S73, the player: "Remove"): the user cannot open it now (no button, no key) - the old checks only
    const bool drawer = scn_drawer_on_ && drawer_page() && panel_h > 240.0f;
    const float area_w = sz.x, dgap = 6.0f, dlo = 90.0f, dhi = std::max(dlo, panel_h - dgap - 120.0f);
    float dh = 0;
    if (drawer) {
        const float want = ui_num(set_.ui, "drawer", "h");
        dh = std::floor(std::clamp(want > 0 ? want : panel_h * 0.36f, dlo, dhi));
        sz.y -= dh + dgap;
    }
    const float view_h = sz.y;
    if (mo) sz.y -= ImGui::GetFrameHeightWithSpacing();
    if (mo) apply_pose(c, *actor, *ms, *mo);
    if (Loaded* L = load(sel_.f)) {
        view_mod_tex(*L);   // 31.10.2026: pictures of mods over the game's textures
        mods_tick(*L);      // 01.11.2026 (item 20): models of mods in place of the game's
        // 13.12.2026 (S125): the Script page's Timeline pages through (the two views); off the page - it ends. (S125b) Edit Mesh of
        // the room goes on with it: Page through there, at the same tick
        if (sel_.k == K_SCRIPT && L->c.is_room) scn_page_run(*L);
        else if (scn_paged_ && sel_.k == K_DISPLAY && scr_.f == L->c.file) {
            scn_paged_ = false;
            scr_open_once_ = true;
        } else if (scn_paged_) {
            scn_paged_ = false;
            scr_on_ = false;
            scr_play_ = false;
        }
        if (scn_probe_marks_ > 0) scn_marks_probe(*L);
    }
    // 01.11.2026: through a camera of the game - its field of view (53.13 degrees across a 4:3 picture), the 4:3 frame marked
    // 10.11.2026 (S37k): every camera of the game, not only the fixed ones
    const bool can_cams = room_view_sel(c) && std::any_of(c.room.cameras.begin(), c.room.cameras.end(), [](const CameraRec& r) { return cam_kind(r.raw) != CAMK_NONE; });
    if (!can_cams) view_cam_ = -1;
    if (view_cam_ >= (int)c.room.cameras.size()) view_cam_ = -1;
    // 02.12.2026 (S98, the player: "I would like to pick the camera, and on the left the view from the camera, and on the right the
    // studio's view, in which I pick the polygons"): on Edit Mesh of a room the camera Original looks through is the left view's
    // (scr_scene_view, as Page through's), the studio's view right of it stays its own - moved, fitted and picked in as in Modern; the
    // panel's list picks the camera (the corner's list is not drawn there). Off Edit Mesh the one view looks through it again
    // (the review) only while the view on the left can be drawn: in its own window or beside one over 320 px (else the one view looks
    // through the camera, as on the other pages); the studio's view Edit Mesh leaves comes back on Edit Mesh of that room
    const bool was_pane = cam_pane_, was_ok = pane_cam_ok_;
    cam_pane_ = dispp && can_cams && (pop_[kPopScene].on || sz.x > 320);
    if (was_pane && !cam_pane_ && view_cam_ >= 0 && was_ok) {
        v3d_.eye_mm(pane_free_);
        v3d_.target_mm(pane_free_ + 3);
        pane_free_f_ = c.file;
        v3d_.look_from(pane_cam_, pane_cam_ + 3);
    } else if (!was_pane && cam_pane_ && view_cam_ >= 0 && pane_free_f_ && pane_free_f_ == c.file) {
        v3d_.look_from(pane_free_, pane_free_ + 3);
        pane_free_f_ = nullptr;
    }
    // 03.12.2026 (S99): a camera picked from the Room tab on another page - looked through once Edit Mesh knows its two views (the
    // left one through it, the studio's one where it was); (the review) not in Page through: its left view is the run's camera, the
    // panel's list waits too (Cameras unfolds only)
    if (disp_look_req_ >= 0 && dispp) {
        if (disp_look_req_f_ == c.file && !scr_on_)
            if (Loaded* LQ = load(sel_.f)) {
                disp_shot_ = disp_look_req_;
                disp_look(*LQ, disp_look_req_);
            }
        disp_look_req_ = -1;
        disp_look_req_f_ = nullptr;
    }
    // 03.12.2026 (S100): through a door on Edit Mesh (ui_cams.cpp door_walk_step) - she at its arrival in the room picked now, the
    // view through the camera of her zone there (both views known); the choice of a door of several ways opens over this view
    if (dispp) {
        door_mid_[0] = area0.x + sz.x * 0.5f;
        door_mid_[1] = area0.y + sz.y * 0.5f;
    }
    if (door_go_f_ && door_go_sel_) {
        if (dispp && c.file == door_go_f_)
            if (Loaded* LG = load(sel_.f)) door_walk_arrive(*LG);
        door_go_f_ = nullptr;
        door_go_sel_ = false;
    }
    // 11.11.2026 (S37u, the player: "Regina cannot be moved in the modes where I look through the cameras, and I would like to
    // turn, walk and go between them"): through a camera of the game or the ME camera on the pages but Cameras (its own walk), the
    // arrows and W A S D walk her (ui_cams.cpp view_walk) before the frame is drawn - the view goes with her at once. (S98) Not in
    // Edit Mesh's Page through: its left view is the run's camera then
    if (!camp && c.is_room && room_view_sel(c) && !(door_pick_.on && door_pick_.to == c.file) && !(dispp && scr_on_) &&
        !(sel_.k == K_SCRIPT && scn_paged_)) {   // (S125) nor the Script page's
        if (Loaded* LW = load(sel_.f)) view_walk(*LW, c);
        cams_glide_run(c);   // 29.12.2026 (S205): a camera on its way over goes on while she stands too
    } else {
        if (!camp) view_walk_ = false;
        cam_play_ = false;   // 02.12.2026 (S97): Play of Edit Mesh stops with its view
    }
    if (!camp && !view_walk_) {   // 11.11.2026 (S37p): Regina's model of the Cameras page (ui_cams.cpp cams_figure) starts again there
        cams_fig_shown_ = false;
        cams_fig_m_ = -1;
    }
    pane_cam_ok_ = false;   // (S98) the left view's camera now: as the cut's (disp_cam_now), else as its record has it
    if (cam_pane_ && view_cam_ >= 0)
        if (Loaded* LP = load(sel_.f)) {
            pane_cam_ok_ = disp_cam_now(*LP, view_cam_, pane_cam_, pane_cam_ + 3);
            const std::vector<CameraRec> pcams = cams_now(LP->c);
            if (!pane_cam_ok_ && view_cam_ < (int)pcams.size()) {
                const uint8_t* p = pcams[(size_t)view_cam_].raw;
                for (int k = 0; k < 3; k++) {
                    pane_cam_[k] = (float)s16(p + 52 + 2 * k);
                    pane_cam_[3 + k] = (float)s16(p + 44 + 2 * k);
                    pane_cam_ok_ = pane_cam_ok_ || pane_cam_[k] != pane_cam_[3 + k];
                }
            }
        }
    if (!shot_path.empty() && std::getenv("DCME_PROBE_CAM_GLIDE") && c.is_room)   // (S205) checks (ui_cams.cpp)
        if (Loaded* LG = load(sel_.f)) cams_glide_probe(*LG);
    // 03.12.2026 (S99, the review): Edit Mesh's view too narrow for two looks through the picked camera itself (look_game aimed it
    // once): a fixed one moved by its numbers, Undo or Redo - through it as it is now (the Cameras page's cams_look_key_)
    bool one_look = false;
    if (dispp && !cam_pane_ && view_cam_ >= 0 && !scr_on_)
        if (Loaded* LK = load(sel_.f)) {
            const std::vector<CameraRec> kc = cams_now(LK->c);
            if (view_cam_ < (int)kc.size() && cam_kind(kc[(size_t)view_cam_].raw) == CAMK_FIXED) {
                const uint8_t* p = kc[(size_t)view_cam_].raw;
                if (one_look_idx_ == view_cam_ && one_look_f_ == c.file && memcmp(one_look_key_, p + 44, 14) != 0) {
                    float e[3], t[3];
                    for (int k = 0; k < 3; k++) {
                        e[k] = (float)s16(p + 52 + 2 * k);
                        t[k] = (float)s16(p + 44 + 2 * k);
                    }
                    if (e[0] != t[0] || e[1] != t[1] || e[2] != t[2]) v3d_.look_from(e, t);
                }
                one_look_idx_ = view_cam_;
                one_look_f_ = c.file;
                memcpy(one_look_key_, p + 44, 14);
                one_look = true;
            }
        }
    if (!one_look) one_look_idx_ = -1;
    pane_shown_ = false;   // scr_scene_view says it again
    // 06.11.2026 (R6): Page through of Display's Script - the room through the game's camera at the tick (a scene's) left of the
    // free view, at the same tick (ui_script_vm.cpp). Either view in a window of its own (Pop out): the other takes the studio's.
    // 02.12.2026 (S98): out of Page through - the camera Edit Mesh's Original looks through (no switch of its own: one system)
    // 13.12.2026 (S125, the player: "in the Script mode the two screens do not come on - on the left the view from the camera, on the
    // right the editor's"): the Script page's Timeline pages through - the same two views, the Script's marks on the right
    const bool scn_pair = place && sel_.k == K_SCRIPT && scn_paged_ && scr_on_ && scr_.tl && scr_.f == c.file;
    const bool scene_on = scn_pair || (dispp && (scr_on_ || (cam_pane_ && view_cam_ >= 0 && pane_cam_ok_)));
    bool scene_here = false;
    if (scene_on && pop_[kPopScene].on) {
        if (Loaded* LS = load(sel_.f)) {
            pop_begin(kPopScene);
            const ImVec2 av = ImGui::GetContentRegionAvail();
            if (!scr_scene_view(*LS, av.x, av.y)) {
                center_text("No camera of the game yet");
                pop_corner(kPopScene);
            }
            pop_end();
        }
    } else if (scene_on && sz.x > 320) {
        if (Loaded* LS = load(sel_.f)) {
            // 09.11.2026 (S29): the camera's view's share of the two views' width - the gap between them dragged (split_grip;
            // double click: half and half), neither view under 160 px; the free view out - all of it
            const float sp = ImGui::GetStyle().ItemSpacing.x, full = sz.x - sp, lo = 160.0f;
            const float share = ui_num(set_.ui, "split", "scene") / 10000.0f;
            float w = share > 0 ? std::round(std::clamp(full * share, lo, std::max(lo, full - lo))) : std::floor(full * 0.5f);
            if (pop_[kPopFree].on) w = sz.x;
            const ImVec2 at = ImGui::GetCursorScreenPos();
            if (scr_scene_view(*LS, w, sz.y)) {
                ImGui::SameLine();
                sz.x -= w + sp;
                scene_here = true;
                if (!pop_[kPopFree].on) {
                    split_grip(at.x + w, at.y, sp, sz.y, w, full, lo);
                    ImGui::SetCursorScreenPos(ImVec2(at.x + w + sp, at.y));   // the free view right of the gap, as SameLine put it
                }
            }
        }
    }
    const bool free_out = pop_[kPopFree].on;
    if (free_out) {   // the studio keeps a note (or the game's camera) and the panel
        if (!scene_here) pop_note(sz.x, drawer ? view_h : panel_h, scene_on && pop_[kPopScene].on);
        pop_begin(kPopFree);
        sz = ImGui::GetContentRegionAvail();
        if (mo) sz.y -= ImGui::GetFrameHeightWithSpacing();
        sz.x = std::max(sz.x, 16.0f);
        sz.y = std::max(sz.y, 16.0f);
    }
    const float asp = sz.x / std::max(1.0f, sz.y);
    const bool thru = view_cam_ >= 0 && !cam_pane_ && !scn_pair;   // (S98) this view through the camera of the game (Edit Mesh: the left one)
    // (01.11.2026, review: the ME camera's 16:9 frame whole in a narrower view - its 41.11 degrees up and down at 16:9)
    v3d_.fovy = thru ? (asp >= 4.0f / 3.0f ? 2 * atanf(0.375f) : 2 * atanf(0.5f / asp))
              : view_regina_ ? (asp >= 16.0f / 9.0f ? 2 * atanf(0.375f) : 2 * atanf(0.375f * 16.0f / 9.0f / asp)) : 0.8f;
    v3d_.lit_on = false;   // 09.11.2026 (S36): the light sources' page lights the view by its table (lights_lit)
    v3d_.game_on = false;   // 10.11.2026 (S37j): or as the game draws the room (lights_game)
    v3d_.game_unlit = false;   // 13.12.2026 (S123): Unlit (lights_game)
    v3d_.game_paint = false;   // 14.12.2026 (S130): My light + original (lights_game)
    // (S36) through a camera of the game - the console's culling (twosided.h); (S98) not right of the view through it.
    // 06.12.2026 (S106): the game draws every texture one-sided in Original again, a baked room too (DC_CUT_ORIG_ONESIDED; S103's
    // backs of Modern under the bake gone): only the Studio's marks keep a back there. (S106, the review) The room's Textures with
    // Sides for a cutscene (or every cutscene): the view beside as the game draws a cutscene with the bars - one-sided too
    const bool tex_cut = sel_.k == K_PTEX && tex_scope_f_ == sel_.f && !tex_scope_.empty();
    v3d_.gamecam_cull = thru || tex_cut || ts_probe_off_;
    // 03.12.2026 (S103, the review): through a camera of the game its near plane - H/2 of the shot, where the game clips every
    // triangle (the part nearer not drawn, in Original and the cutscenes, baked or not); off it the studio's own
    v3d_.near_mm = 0;
    if (thru)
        if (Loaded* LN = load(sel_.f)) v3d_.near_mm = game_near_mm(*LN, view_cam_);
    // 14.12.2026 (S130, the player: "a light switch in the view like Dynamic and Show, to see the light on every page"): the light
    // of the Light list over the view (light_list) on every page with a room's view, not the Lights page's alone
    if (room_view_sel(c) && lights_lit_)
        if (Loaded* LL = load(sel_.f)) {
            // (S123) My light, My light + original, Original, Unlit: as the game's shader draws the room; 1, 2 (the checks): the table
            const int vm = light_view();
            if (vm == 1 || vm == 2) lights_lit(*LL);
            else if (!scene_light(*LL, v3d_, 0)) lights_game(*LL);   // 25.12.2026 (S195): a scene of the Timeline by the room's light map too
        }
    if (c.is_room && (ride_pick_ >= 0 || lightp)) {   // 25.12.2026 (S193): a ride shown on the Light sources page (ui_ride.cpp)
        if (Loaded* LR = load(sel_.f)) {
            if (lightp) ride_probe(*LR);
            ride_frame(*LR);
        }
    }
    scene_lamps_lines(c.is_room ? load(sel_.f) : nullptr, v3d_);   // 25.12.2026 (S193): the lamps of the scene shown, none - none
    fig_commit();   // 11.11.2026 (S37q): the figures the frame before added (Regina, the Timeline's actors); none - it goes
    v3d_.render((int)sz.x, (int)sz.y);
    ImGui::Image(ImTextureRef((ImTextureID)(intptr_t)v3d_.texture()), sz, ImVec2(0, 1), ImVec2(1, 0));
    const ImVec2 img0 = ImGui::GetItemRectMin();
    if (thru || view_regina_) {
        const float fa = thru ? 4.0f / 3.0f : 16.0f / 9.0f;   // a camera of the game 4:3, the ME camera 16:9
        float gw = sz.x, gh = sz.y;
        if (asp > fa) gw = gh * fa; else gh = gw / fa;
        const ImVec2 g0(img0.x + (sz.x - gw) / 2, img0.y + (sz.y - gh) / 2), g1(g0.x + gw, g0.y + gh), e1(img0.x + sz.x, img0.y + sz.y);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImU32 dim = IM_COL32(0, 0, 0, 120);
        dl->AddRectFilled(img0, ImVec2(g0.x, e1.y), dim);
        dl->AddRectFilled(ImVec2(g1.x, img0.y), e1, dim);
        dl->AddRectFilled(ImVec2(g0.x, img0.y), ImVec2(g1.x, g0.y), dim);
        dl->AddRectFilled(ImVec2(g0.x, g1.y), ImVec2(g1.x, e1.y), dim);
        dl->AddRect(g0, g1, IM_COL32(255, 255, 255, 70));
    }
    // 01.11.2026 (review): where she stands - a post of her height, a ring at her feet, the way she faces; 10.11.2026 (S37k):
    // through a moving camera of the game - her spot it is shown with (no way she faces)
    // 11.11.2026 (S37u): walked by the keys (view_walk) - where she walked to, her way, her model in the motion of the keys
    const bool walked = !camp && view_walk_ && (view_regina_ || view_cam_ >= 0) && cams_reg_f_ == c.file;
    if (view_regina_ || (view_cam_ >= 0 && view_cam_reg_on_) || walked) {
        const float* at = walked ? cams_reg_ : view_regina_ ? regina_at_ : view_cam_reg_;
        const float x = at[0], y = at[1], z = at[2], th = walked ? cams_reg_yaw_ : view_regina_ ? regina_at_[3] : 0.0f;
        // 11.11.2026 (S37q, the player: "where Regina herself shows... put [her model] there"): her model standing there instead
        // (the Model box; off - the marker); through a moving camera of the game she faces the way the view looks
        Loaded* LR = c.is_room && fig_models() ? load(sel_.f) : nullptr;
        if (!LR || !(walked ? cams_figure(*LR) : regina_stand_fig(*LR, at, view_regina_ ? th : view_heading()))) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(img0, ImVec2(img0.x + sz.x, img0.y + sz.y), true);
            auto pr = [&](float px, float py, float pz, ImVec2& o) {
                float sx, sy;
                if (!v3d_.project(px, py, pz, sx, sy)) return false;
                o = ImVec2(img0.x + sx, img0.y + sy);
                return true;
            };
            const ImU32 col = IM_COL32(120, 210, 255, 255), dark = IM_COL32(10, 11, 14, 200);
            ImVec2 ring[17], a, b;
            int n = 0;
            for (int k = 0; k <= 16 && pr(x + 300 * cosf(k * 0.3926991f), y - 8, z + 300 * sinf(k * 0.3926991f), ring[k]); k++) n = k + 1;
            if (n == 17) { dl->AddPolyline(ring, n, dark, 0, 4.0f); dl->AddPolyline(ring, n, col, 0, 2.0f); }
            if (pr(x, y, z, a) && pr(x, y - 1700, z, b)) { dl->AddLine(a, b, dark, 4.0f); dl->AddLine(a, b, col, 2.0f); }
            if ((view_regina_ || walked) && pr(x, y - 8, z, a) && pr(x + 550 * sinf(th), y - 8, z + 550 * cosf(th), b)) { dl->AddLine(a, b, dark, 4.0f); dl->AddLine(a, b, col, 2.0f); }
            dl->PopClipRect();
        }
    }
    // 02.12.2026 (S98, the review): Edit Mesh's camera of Original in the studio's view - its eye, where it looks, its name (its view is
    // the one on the left), as Page through marks the camera at the playhead
    if (cam_pane_ && view_cam_ >= 0 && pane_cam_ok_ && pane_shown_ && !scr_on_)
        if (Loaded* LC = load(sel_.f)) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->PushClipRect(img0, ImVec2(img0.x + sz.x, img0.y + sz.y), true);
            disp_cam_zones(*LC, img0.x, img0.y);   // 03.12.2026 (S99): its zones under it (Edit Mesh's Cameras: Zones)
            cam_mark(dl, pane_cam_, pane_cam_ + 3, cam_name_of(*LC, view_cam_), img0.x, img0.y);
            dl->PopClipRect();
        }
    // the corner on the right: names over the marks, the camera to look through; 01.11.2026: the step of a drag
    const bool can_names = place;   // 01.11.2026 (review): the Script view's marks too
    // (4.2.13) the drags of the collision editor take the step too; (batch1) the cameras'; 22.12.2026 (S183, the audit: Edit Mesh, Doors and
    // Zones moved by a step picked on another page and showed none): there too
    const bool can_snap = place || collp || camp || ccp || lightp || dispp || dzp;
    const char* nlbl = T("Names", "Имена");
    const float cam_w = 190.0f, snap_w = 150.0f, fh = ImGui::GetFrameHeight();
    float rx = img0.x + sz.x - 6;
    ImVec2 cm0(0, 0), cm1(0, 0), nm0(0, 0), nm1(0, 0), sp0(0, 0), sp1(0, 0);
    // 02.12.2026 (S98, the player: "why do you breed duplicates of systems, buttons... when one place can have one handy system"):
    // Edit Mesh picks its camera in its panel - no second list in the corner there
    const bool cam_corner = can_cams && !dispp && !scn_pair;   // (the review: in a view too narrow for two as well; (S125) the left one's)
    // 01.11.2026 (review): every room editor keeps the places of the corner (Step does not move from one editor to another)
    if (cam_corner || place) { cm0 = ImVec2(rx - cam_w, img0.y + 6); cm1 = ImVec2(rx, img0.y + 6 + fh); rx = cm0.x - 10; }
    if (can_names || place) {
        nm0 = ImVec2(rx - (fh + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(nlbl).x), img0.y + 6);
        nm1 = ImVec2(rx, img0.y + 6 + fh);
        rx = nm0.x - 10;
    }
    if (can_snap) { sp0 = ImVec2(rx - snap_w, img0.y + 6); sp1 = ImVec2(rx, img0.y + 6 + fh); }
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): the room's limits along the bottom of a room editor's view (drawn last)
    Loaded* LL = place ? load(sel_.f) : nullptr;
    if (LL) ensure_edit(*LL);
    const ImVec2 lm0(img0.x + 6, img0.y + sz.y - 6 - fh);
    ImVec2 lm1(0, 0);
    if (LL) limits_strip(*LL, sel_.k, lm0.x, lm0.y, false, lm1.x, lm1.y);
    // 31.10.2026: the toggle of the pictures of mods in the corner (drawn last; the view does not take clicks on it)
    const bool can_mods = !(set_.mods.empty() && set_.base.empty());
    // 01.11.2026 (item 20): textures and models of mods - one toggle (Off: the game's own)
    const int mods_n = view_mods_ ? view_mod_n_ + view_mod_models_ : 0;
    const std::string mlbl = mods_n ? strfmt(T("Mods: %d", "Моды: %d"), mods_n) : std::string(T("Mods", "Моды"));
    // 01.11.2026 (item 20 review): a red dot - a model cannot be read; 02.11.2026 (b2 fixes, finding 1): or the mods folder itself
    const bool mods_bad = can_mods && view_mods_ && (mods_failed() > 0 || (mv_scan_ && (!mv_scan_->err.empty() || mv_scan_->skipped)));
    const ImVec2 tg0(img0.x + 6, img0.y + 6);
    const ImVec2 tg1(tg0.x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(mlbl.c_str()).x + 4 +
                         (mods_bad ? 10.0f : 0.0f),
                     tg0.y + ImGui::GetFrameHeight());
    // 08.11.2026 (S22e, PLAN_43 S9: at 1280 x 720 Step went over the toggle): a narrow view - Step on a second row, under the corner
    const bool snap_row2 = can_snap && sp0.x < (can_mods ? tg1.x : img0.x + 6) + 10;
    if (snap_row2) {
        sp0 = ImVec2(img0.x + sz.x - 6 - snap_w, img0.y + 6 + fh + 8);
        sp1 = ImVec2(sp0.x + snap_w, sp0.y + fh);
    }
    // 01.11.2026: the state of the room the view shows (rooms with more than one), next to the toggle
    Loaded* LS = room_view_sel(c) ? load(sel_.f) : nullptr;
    // 13.11.2026 (S50): the bar - the state, the scene and its steps, Dynamic (state_bar_w: 0 - not a room with a script)
    float st_w = LS ? state_bar_w(*LS) : 0.0f;
    const bool can_states = st_w > 0;
    // (01.11.2026, review: in a narrow view it went under the right corner's drop-downs) a second row then, under the toggle
    const float right_l = can_snap && !snap_row2 ? sp0.x : can_names ? nm0.x : cam_corner ? cm0.x : img0.x + sz.x;
    ImVec2 st0(can_mods ? tg1.x + 14 : tg0.x, tg0.y);
    if (st0.x + st_w > right_l - 10) {
        st0 = ImVec2(tg0.x, tg0.y + fh + 8);
        // 03.12.2026 (S99, Edit Mesh's split: the studio's view beside the camera's): wider than its row there too - laid out in
        // the width the row has (its lists narrower, then rows)
        const float room = (snap_row2 ? sp0.x - 10 : img0.x + sz.x - 6) - st0.x;
        if (st_w > room) st_w = state_bar_w(*LS, room);
    }
    const ImVec2 st1(st0.x + st_w, st0.y + (can_states ? bar_.h : fh));
    // 01.11.2026 (review): the last message of the editor over the bottom of the view, above the limits
    float tr[4] = {0, 0, 0, 0};
    if (LL) view_toast(*LL, lm0.x, lm0.y - 4, sz.x - 12, false, tr);
    // 08.11.2026 (S21): what the Doors / Zones panel said (an arrival picked, a refusal), over the bar at the bottom left
    Loaded* LZ = dzp ? load(sel_.f) : nullptr;
    if (LZ) view_toast(*LZ, lm0.x, lm0.y - 4, sz.x - 12, false, tr);
    // 06.11.2026: Pop out / Back at the bottom right (drawn last)
    const float pbw = pop_btn_w(kPopFree);
    const ImVec2 pb0(img0.x + sz.x - 6 - pbw, img0.y + sz.y - 6 - fh);
    // 10.11.2026 (S37k, the player: "an option to change how the room is shown"): its look, left of Pop out (a row up over
    // the limits strip of a narrow view)
    const float lk_w = 120.0f;
    ImVec2 lk0(pb0.x - 10 - lk_w, pb0.y);
    if (LL && lk0.x < lm1.x + 10) lk0.y = pb0.y - fh - 8;
    const ImVec2 lk1(lk0.x + lk_w, lk0.y + fh);
    // 11.11.2026 (S37q): the Model box while Regina's figure is in the view (View as Regina, a moving camera's spot; one switch
    // with Model on Cameras and Models on the Timeline), left of the look (a row up over it where the limits strip is in the way)
    const bool can_regm = c.is_room && (view_regina_ || (view_cam_ >= 0 && view_cam_reg_on_) || walked);   // (S37u) walked too
    const char* rmlbl = T("Models", "Модели");   // (S65, the audit's A4) one switch, one name: was "Model" here and on Cameras
    const float rm_w = fh + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(rmlbl).x;
    ImVec2 rm0(lk0.x - 10 - rm_w, lk0.y);
    if (LL && lk0.y == pb0.y && rm0.x < lm1.x + 10) rm0 = ImVec2(lk1.x - rm_w, lk0.y - fh - 8);
    const ImVec2 rm1(rm0.x + rm_w, rm0.y + fh);
    // 25.12.2026 (S193, the player of the lifts: "I must have a choice where to go"): the rides of the room, at the bottom left
    Loaded* LRD = lightp ? load(sel_.f) : nullptr;
    const ImVec2 rds = LRD ? ride_bar_size(*LRD, std::max(100.0f, lk0.x - 22 - img0.x)) : ImVec2(0, 0);
    const ImVec2 rd0(img0.x + 6, img0.y + sz.y - 6 - rds.y);
    const bool over_ctl = (can_mods && ImGui::IsMouseHoveringRect(tg0, tg1)) ||
                          (rds.x > 0 && ImGui::IsMouseHoveringRect(ImVec2(rd0.x - 3, rd0.y - 2), ImVec2(rd0.x + rds.x + 3, rd0.y + rds.y + 2))) ||
                          (cam_corner && ImGui::IsMouseHoveringRect(ImVec2(cm0.x - 3, cm0.y - 2), ImVec2(cm1.x + 3, cm1.y + 2))) ||
                          (can_names && ImGui::IsMouseHoveringRect(ImVec2(nm0.x - 3, nm0.y - 2), ImVec2(nm1.x + 3, nm1.y + 2))) ||
                          (can_snap && ImGui::IsMouseHoveringRect(ImVec2(sp0.x - 3, sp0.y - 2), ImVec2(sp1.x + 3, sp1.y + 2))) ||
                          (can_states && ImGui::IsMouseHoveringRect(ImVec2(st0.x - 3, st0.y - 2), ImVec2(st1.x + 3, st1.y + 2))) ||
                          (LL && ImGui::IsMouseHoveringRect(lm0, lm1)) ||
                          (tr[2] > tr[0] && ImGui::IsMouseHoveringRect(ImVec2(tr[0], tr[1]), ImVec2(tr[2], tr[3]))) ||
                          (can_regm && ImGui::IsMouseHoveringRect(ImVec2(rm0.x - 3, rm0.y - 2), ImVec2(rm1.x + 3, rm1.y + 2))) ||
                          ImGui::IsMouseHoveringRect(ImVec2(lk0.x - 3, lk0.y - 2), ImVec2(lk1.x + 3, lk1.y + 2)) ||
                          ImGui::IsMouseHoveringRect(ImVec2(pb0.x - 3, pb0.y - 2), ImVec2(pb0.x + pbw + 3, pb0.y + fh + 2));
    // 02.11.2026 (4.2.15): NoNavOverride - Esc after a click in the view (ImGui's keyboard navigation takes it to leave the view's
    // child window and turns the mouse's hover off until it moves) still reaches the view: Pick none
    bool hov = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride) && !over_ctl;
    // 01.11.2026 (review): a field of the panel still typed in keeps the view from the mouse - the right or middle button over
    // the view lets it go and flies or pans at once
    if (!hov && !over_ctl && ImGui::GetActiveID() != 0 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
        (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
        ImGui::ClearActiveID();
        hov = true;
    }
    // 06.10.2026 (игрок: «в самом вьюпорте, чтобы можно было перетаскивать предметы и спавнеры врагов, трансформить в
    // пространстве вьюпорта, добавлять новые»): щелчок по метке — выбрать, тянуть — по полу, Ctrl+колесо или Q/E — поворот
    // врага, Delete — убрать, правая кнопка по полу — добавить сюда
    view_hov_ = hov || (view_hov_ && sel_.k == K_DISPLAY);   // 01.11.2026: the keys of the Script panel (Ctrl+C...) over the view too; (S187)
                                                             // Edit Mesh: the game camera's view (drawn before this one) is a view as well
    bool edit_took = false;
    focus_done_ = false;
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.10): the right button let go where it was pressed over a room view - what the view shows
    // there (every room view's menu ends with here_menu: Texture here). Before the editors: their menus open this frame
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) tex_hit_ = MeshHit();   // a menu opened otherwise has no texture line
    if (room_view_sel(c) && hov && !fly_used_ && !manip_.eats_rmb() && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
        ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16)
        if (Loaded* LP = load(sel_.f)) mesh_pick(*LP, ImGui::GetIO().MousePos.x - img0.x, ImGui::GetIO().MousePos.y - img0.y, tex_hit_);
    outline_seen_ = false;   // 02.11.2026 (4.2 rest, F11): viewport_edit marks the pieces' outlines seen
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.11): the arrival of a door picked in this room (ui_doors.cpp) - the view of the door's
    // room comes back after the click
    const bool door_pick = door_pick_.on && door_pick_.to == c.file;
    // 02.11.2026 (4.2 rest, F13): the top row's free middle for the pick's bar - right of the toggle and the states, left of the
    // right corner's controls
    const float top_free[2] = {std::max(can_mods ? tg1.x : img0.x, can_states ? st1.x : img0.x), right_l};
    // 08.11.2026 (S22e, PLAN_43 S9): a click again on the same spot takes the next thing there (room_cycle: the press before the
    // page, let go after it)
    view_img_[0] = img0.x;
    view_img_[1] = img0.y;
    const DiscFile* cyf = sel_.f;
    Loaded* LCY = !door_pick && c.is_room && (place || camp || collp || dzp || lightp) && room_page_kind() >= 0 ? load(cyf) : nullptr;
    if (LCY) room_cycle(*LCY, hov, img0.x, img0.y, false);
    // 09.11.2026 (S32): the light sources' bulbs over the Room view's pages (the eye of Light sources on), under the page's own marks
    if (c.is_room && !door_pick && !lightp) {
        const int pk = room_page_kind();
        Loaded* LB = load(sel_.f);
        if (LB && scene_lamps_now(*LB)) scene_lamps_bulbs(*LB, v3d_, img0.x, img0.y, sz.x, sz.y);   // (S193) a scene's: where they are at its tick
        else if (LB && room_layer_[11] && pk >= 0 && pk <= 4) lights_bulbs(*LB, img0.x, img0.y, sz.x, sz.y, false);
    }
    if (door_pick) edit_took = door_pick_view(c, hov, img0.x, img0.y, sz.x, sz.y, top_free);
    else if (place && sel_.k != K_SCRIPT) edit_took = viewport_edit(hov, img0.x, img0.y);
    else if (place) {
        edit_took = scenario_viewport(hov, img0.x, img0.y);   // 14.10.2026: zones and places of the scenario
        if (scn_pair) {   // (S125) the polygons picked in the camera's view outlined here too (not anew each frame)
            disp_outlines();
            outline_seen_ = true;
        }
    }
    else if (camp) edit_took = cams_viewport(c, hov, img0.x, img0.y, sz.x, sz.y);   // 01.11.2026 (4.2.12)
    else if (collp) edit_took = coll_viewport(c, hov, img0.x, img0.y, sz.x, sz.y);   // 01.11.2026 (4.2.13)
    else if (ccp) edit_took = ccam_viewport(c, hov, img0.x, img0.y, sz.x, sz.y);     // 08.11.2026 (S22g)
    else if (lightp) edit_took = lights_viewport(c, hov, img0.x, img0.y, sz.x, sz.y);   // 09.11.2026 (S32)
    else if (dispp) {   // 06.11.2026
        if (Loaded* LD = load(sel_.f)) {
            disp_pick_sync(*LD);   // 22.12.2026 (S185): the one pick of every page - another page's newer one taken, this one's given
            edit_took = disp_viewport(*LD, hov, img0.x, img0.y);
            disp_pick_sync(*LD);
            scr_overlay(*LD, img0.x, img0.y, img0, ImVec2(img0.x + sz.x, img0.y + sz.y));   // 11.11.2026 (S37v): the actors at the tick
        }
    }
    else if (dzp) { if (Loaded* LV = load(sel_.f)) edit_took = dz_viewport(*LV, hov, img0.x, img0.y, sz.x, sz.y); }   // 08.11.2026 (S21)
    if (LCY && sel_.f == cyf) room_cycle(*LCY, hov, img0.x, img0.y, true);
    // 02.11.2026 (4.2 rest, b2b fixes): the face of Texture here on its page's view, as the page outlines it
    if (sel_.k == K_PTEX && tex_face_.f == c.file && tex_face_.part == sel_.a && tex_face_.ntri > 0) tex_face_outline();
    if (poly_.open && poly_.f == c.file && room_view_sel(c)) poly_outline(img0.x, img0.y, sz.x, sz.y);   // 10.11.2026 (S37)
    // 02.11.2026 (4.2 rest, F11): the pieces' outlines live while Pieces edits this view (viewport_edit marks them seen)
    if (!outline_seen_ && v3d_.outlines()) { v3d_.set_outlines({}); outline_key_.clear(); }
    // 01.11.2026 (4.2.10): --pick-at / --pick-menu (checks) - once the catalog is read (the grid's owners), before the shot
    bool probe_menu = false;
    if ((pick_probe_ || pick_menu_) && room_view_sel(c) && frame_no >= 30 && (lib_.ready.load() || frame_no >= shot_after - 60))
        if (Loaded* LP = load(sel_.f)) {
            if (pick_probe_xy_[0] < 0) { pick_probe_xy_[0] = floorf(sz.x / 2); pick_probe_xy_[1] = floorf(sz.y / 2); }   // the middle
            probe_menu = pick_probe_run(*LP, sz.x, sz.y);
            pick_probe_ = pick_menu_ = false;
        }
    // 01.11.2026 (STUDIO_REVIEW_1101 4.1): flying in a room - the right button held with W A S D (Q / E down and up, Shift
    // three times faster); once flying, the mouse turns the view about its eye. The hold is the press's (the mouse may leave
    // the view); a flight in it opens no menu when the button is let go (the editors read fly_used_ before this)
    ImGuiIO& io = ImGui::GetIO();
    const bool was_held = fly_hold_;
    // 02.11.2026 (item 23, S1.1, F5): a right press that cancelled the edit tool's drag flies nothing until it is let go
    if (hov && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !manip_.eats_rmb()) { fly_hold_ = place || room_view_sel(c); fly_used_ = false; rmb_gesture_ = 0; }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) fly_hold_ = false;
    // 01.11.2026 (review UX3: "a pan turned into a flight half way"): the hold does one thing to its end - a key of flight or the
    // wheel before the mouse moved 4 px flies, else it pans (W in a pan moves nothing, the wheel zooms)
    if (fly_hold_ && rmb_gesture_ == 0 && !io.WantTextInput) {
        const bool fly_key = ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_S) ||
                             ImGui::IsKeyDown(ImGuiKey_D) || ImGui::IsKeyDown(ImGuiKey_Q) || ImGui::IsKeyDown(ImGuiKey_E) || io.MouseWheel != 0;
        if (fly_key) rmb_gesture_ = 2;
        else if (io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] >= 16) rmb_gesture_ = 1;
    }
    // 01.11.2026 (review): the Q / E of a flight turn nothing in the editors until both keys are up
    if (fly_hold_) qe_block_ = true;
    else if (!ImGui::IsKeyDown(ImGuiKey_Q) && !ImGui::IsKeyDown(ImGuiKey_E)) qe_block_ = false;
    if (fly_hold_ && rmb_gesture_ == 2 && !io.WantTextInput) {
        auto key = [](ImGuiKey k) { return ImGui::IsKeyDown(k) ? 1.0f : 0.0f; };
        const float f = key(ImGuiKey_W) - key(ImGuiKey_S), r = key(ImGuiKey_D) - key(ImGuiKey_A), u = key(ImGuiKey_E) - key(ImGuiKey_Q);
        if (f != 0 || r != 0 || u != 0) {
            if (!fly_used_) v3d_.pivot_ahead(1.5f);   // 01.11.2026 (review): it turns about the eye, near walls not cut off
            const float v = std::clamp(v3d_.size_m() * 0.25f, 2.0f, 12.0f) * fly_speed_ * (io.KeyShift ? 3.0f : 1.0f) * std::min(io.DeltaTime, 0.1f);
            v3d_.fly(f * v, r * v, u * v);
            fly_used_ = true;
        }
        // 01.11.2026 (review): the wheel while the button is held - the speed of flying (x0.25 ... x8), not the distance
        if (io.MouseWheel != 0) {
            fly_speed_ = std::clamp(fly_speed_ * powf(2.0f, io.MouseWheel), 0.25f, 8.0f);
            fly_speed_t_ = ImGui::GetTime();
            fly_used_ = true;
        }
        if (fly_used_) {
            if (io.MouseDelta.x != 0 || io.MouseDelta.y != 0) v3d_.look(io.MouseDelta.x, io.MouseDelta.y);
            view_moved();   // (S98) Edit Mesh's camera stays the left view's
        }
    }
    // 01.11.2026 (review): the flight over - the view turns about what its middle shows (the game's floor 1 to 15 m away)
    if (was_held && !fly_hold_ && fly_used_) {
        float o[3], d[3], p[3], e[3], dist = 4.0f;
        v3d_.eye_mm(e);
        if (v3d_.ray(sz.x / 2, sz.y / 2, o, d) && floor_hit(c.room, o, d, p))
            dist = std::clamp(sqrtf((p[0] - e[0]) * (p[0] - e[0]) + (p[1] - e[1]) * (p[1] - e[1]) + (p[2] - e[2]) * (p[2] - e[2])) / 1000.0f, 1.0f, 15.0f);
        v3d_.pivot_ahead(dist);
    }
    if (ImGui::GetTime() - fly_speed_t_ < 1.0)
        ImGui::GetForegroundDrawList()->AddText(ImVec2(io.MousePos.x + 18, io.MousePos.y + 4), IM_COL32(255, 255, 255, 235),
                                                strfmt(T("Speed x%.2g", "Скорость x%.2g"), fly_speed_).c_str());
    // the other views of a room (collision, cameras, doors...): the right button let go where it was pressed - the point as a
    // start (the editors have it in their own menus)
    if (!place && !door_pick && room_view_sel(c) && hov && !fly_used_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16) {
        const float mx = io.MousePos.x - img0.x, my = io.MousePos.y - img0.y;
        float o[3], d[3], p[3], gx, gz;
        bool ok = v3d_.ray(mx, my, o, d) && floor_hit(c.room, o, d, p);
        add_floor_ = ok;
        if (!ok && v3d_.ground(mx, my, 0, gx, gz)) { p[0] = gx; p[1] = 0; p[2] = gz; ok = true; }
        // 11.11.2026 (S37m, the player: "looking from below upwards, the right button does not work on polygons"): no floor and no
        // ground on the way (the view looks up) - the polygon under the button is the point
        if (!ok && tex_hit_.ok && tex_hit_.f == c.file) {
            for (int k = 0; k < 3; k++) p[k] = tex_hit_.p[k];
            ok = true;
        }
        if (ok) {
            for (int k = 0; k < 3; k++) add_at_[k] = p[k];
            room_menu_n_++;
            ImGui::OpenPopup("roomhere");
        }
    }
    if (probe_menu && !place) {   // 01.11.2026 (4.2.10): --pick-menu - this menu as the right button opens it there
        float o[3], d[3], p[3];
        add_floor_ = v3d_.ray(pick_probe_xy_[0], pick_probe_xy_[1], o, d) && floor_hit(c.room, o, d, p);
        if (add_floor_) for (int k = 0; k < 3; k++) add_at_[k] = p[k];
        else { add_at_[1] = 0; v3d_.ground(pick_probe_xy_[0], pick_probe_xy_[1], 0, add_at_[0], add_at_[2]); }
        ImGui::OpenPopup("roomhere");
        ImGui::SetNextWindowPos(ImVec2(img0.x + pick_probe_xy_[0], img0.y + pick_probe_xy_[1]));
    }
    if (ImGui::BeginPopup("roomhere")) {
        if (collp)
            if (Loaded* LC = load(sel_.f)) coll_menu(*LC);   // 01.11.2026 (4.2.13): a floor, a wall, a footstep zone here
        if (camp)
            if (Loaded* LC = load(sel_.f)) cams_menu(*LC);   // 02.11.2026 (4.2 batch1 F8): the cameras there, Look through, From view
        if (ccp)
            if (Loaded* LC = load(sel_.f)) ccam_menu(*LC);   // 08.11.2026 (S22g): a box or a wall of the camera collision here
        if (lightp)
            if (Loaded* LC = load(sel_.f)) lights_menu(*LC);   // 09.11.2026 (S32): a point, an ambient, a directional light here
        // 08.11.2026 (S22d, PLAN_43 S8: one right-click menu): the other kinds added here, the copy of another page pasted here - each
        // by its page (their own menus end with a line)
        if (c.is_room)
            if (Loaded* LA = load(sel_.f)) {
                room_add_menu(*LA, collp || camp || ccp || lightp ? 0 : 2, add_at_, add_floor_);
                ImGui::Separator();
            }
        here_menu(c.file, add_at_, add_floor_);
        ImGui::EndPopup();
    }
    if (hov) {
        // 01.11.2026: moving the view leaves the camera of the game; F with nothing picked and a double click - the whole room.
        // 02.12.2026 (S98): on Edit Mesh the camera is the left view's - it stays (view_moved)
        if (!edit_took && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) { v3d_.orbit(io.MouseDelta.x, io.MouseDelta.y); view_moved(); }
        if ((rmb_gesture_ != 2 && !manip_.eats_rmb() && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 4.0f)) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
            v3d_.pan(io.MouseDelta.x, io.MouseDelta.y);
            view_moved();
        }
        if (io.MouseWheel != 0 && !(fly_hold_ && rmb_gesture_ != 1) && !(panel && io.KeyCtrl)) { v3d_.zoom(io.MouseWheel); view_moved(); }
        if (!edit_took && !cyc_.again && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) view_fit(c);   // (S22e) again: room_cycle's
        // 11.11.2026 (S37z, the player: "on F add Zoom and centring on the picked polygons"): Display's picked polygons, else
        // Polygon texture's - the view close to them (ui_polyuv.cpp view_focus_polys); none - the whole room
        if (!focus_done_ && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false) && !view_focus_polys()) view_fit(c);
        // 01.11.2026 (item 20 review): M - mods on / off (the game's own to compare; the models stay loaded a while)
        if (can_mods && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_M, false)) {
            view_mods_ = !view_mods_;
            view_mod_key_.clear();
        }
    }
    if (mo) {
        double total = std::max(1, mo->ticks) / 30.0;
        double t = fmod((double)anim_time_, total);
        if (transport(anim_play_, t, total)) { anim_time_ = (float)t; anim_play_ = false; }
    }
    // the corners over the view, drawn last: in the studio after the panel, in the view's own window before it ends (06.11.2026)
    auto corners = [&] {
        if (can_mods) {
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(tg0.x - 3, tg0.y - 2), ImVec2(tg1.x + 3, tg1.y + 2), IM_COL32(20, 22, 26, 170), 4.0f);
            ImGui::SetCursorScreenPos(tg0);
            if (checkbox((mlbl + "###viewmods").c_str(), &view_mods_)) view_mod_key_.clear();
            if (mods_bad) ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(tg1.x - 5, tg0.y + ImGui::GetFrameHeight() * 0.5f), 3.5f, IM_COL32(255, 96, 82, 255));
            if (ImGui::IsItemHovered()) mods_corner_tip();   // 01.11.2026 (item 20): what it shows from mods and from where
        }
        if (can_states) state_corner(*LS, st0.x, st0.y, st_w);
        if (can_names) {
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(nm0.x - 3, nm0.y - 2), ImVec2(nm1.x + 3, nm1.y + 2), IM_COL32(20, 22, 26, 170), 4.0f);
            ImGui::SetCursorScreenPos(nm0);
            checkbox((std::string(nlbl) + "###viewnames").c_str(), &view_labels_);
            if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) {
                ImGui::TextUnformatted(T("Names of the marks (a dot where they would overlap).\nOff: only the picked one and the one under the mouse.",
                                         "Имена меток (точка там, где налезли бы).\nВыключено: только у выбранной и под мышью."));
                if (sel_.k == K_ENEMIES) {   // 01.11.2026 (review): what the colours of the marks are
                    ImGui::Spacing();
                    for (int r = 0; r < 3; r++) {
                        const float* rc = role_color(r);
                        const float q = ImGui::GetFontSize() * 0.7f;
                        ImGui::ColorButton(strfmt("##role%d", r).c_str(), ImVec4(rc[0], rc[1], rc[2], 1), ImGuiColorEditFlags_NoTooltip, ImVec2(q, q));
                        ImGui::SameLine();
                        ImGui::TextUnformatted(r == 0 ? T("Enemy", "Враг") : r == 1 ? T("Person", "Человек") : T("Scene actor", "Актёр сцены"));
                    }
                }
                ImGui::EndTooltip();
            }
        }
        if (cam_corner) view_cam_corner(c, cm0.x, cm0.y, cam_w);
        else if (can_cams) view_cam_corner(c, 0, 0, 0, false);   // (S98) --view-cam N there too
        if (can_snap) snap_corner(sp0.x, sp0.y, snap_w);
        if (Loaded* L = LL ? load(sel_.f) : nullptr) {
            float x1, y1;
            limits_strip(*L, sel_.k, lm0.x, lm0.y, true, x1, y1);
            view_toast(*L, lm0.x, lm0.y - 4, sz.x - 12, true, tr);
        }
        if (LZ) view_toast(*LZ, lm0.x, lm0.y - 4, sz.x - 12, true, tr);   // 08.11.2026 (S21)
        if (can_regm) {   // 11.11.2026 (S37q)
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(rm0.x - 3, rm0.y - 2), ImVec2(rm1.x + 3, rm1.y + 2), IM_COL32(20, 22, 26, 170), 4.0f);
            ImGui::SetCursorScreenPos(rm0);
            bool mdl = fig_models();
            if (checkbox((std::string(rmlbl) + "###viewregmodel").c_str(), &mdl)) fig_models_put(mdl);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("Regina's model where she stands (off: the marker - a post, a ring)",
                                          "Модель Регины там, где она стоит (выкл.: метка - столбик, кольцо)"));
        }
        view_look_corner(lk0.x, lk0.y, lk_w);
        if (rds.x > 0)
            if (Loaded* L = load(sel_.f)) ride_bar(*L, rd0, rds);   // 25.12.2026 (S193)
        pop_button(kPopFree, pb0.x, pb0.y);
    };
    if (free_out) {
        corners();
        pop_end();
    }
    drawer_hov_ = false;
    drawer_h_now_ = drawer ? dh : 0;
    drawer_view_h_ = view_h;
    if (drawer) {   // 08.11.2026 (S22b): on the Script page - its events and lines (the panel: the picked line's fields); on the
                    // room's other pages - its lines to look at (a click opens one in Script)
        drawer_grip(area0.x, area0.y + view_h, area_w, dgap, dh, dlo, dhi);
        ImGui::SetCursorScreenPos(ImVec2(area0.x, area0.y + view_h + dgap));
        ImGui::BeginChild("###scndrawer", ImVec2(area_w, dh), ImGuiChildFlags_Borders);
        drawer_hov_ = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
        if (Loaded* LD = load(sel_.f)) {
            ensure_edit(*LD);
            scenario_panel(*LD, sel_.k == K_SCRIPT ? 1 : 3);
        }
        ImGui::EndChild();
    }
    panel_hov_ = false;
    if (panel) {
        auto body = [&] {
            if (tool_secs) {   // (S140) the texture editors first; 22.12.2026 (S183, the audit: Emissive opened below Polygon texture was
                               // out of sight): the one opened last above the other
                if (poly_.open && poly_.front) emis_top_ = false;
                if (emis_.open && emis_.front) emis_top_ = true;
                if (emis_top_) win_emis();
                win_poly();
                if (!emis_top_) win_emis();
            }
            if (!own_panel) return;
            if (Loaded* L = load(sel_.f); L && texp) tex_panel(*L);
            else if (L) {
                ensure_edit(*L);
                if (camp) cams_panel(*L);
                else if (collp) coll_panel(*L);   // 01.11.2026 (4.2.13)
                else if (ccp) ccam_panel(*L);     // 08.11.2026 (S22g)
                else if (lightp) lights_panel(*L);   // 09.11.2026 (S32)
                else if (sel_.k == K_PIECES) pieces_panel(*L);
                else if (dispp) disp_panel(*L);   // 06.11.2026
                else if (sel_.k == K_SCRIPT) scenario_panel(*L, drawer ? 2 : 0);   // (S22b) the drawer open: the line's fields
                else if (dzp) dz_panel(*L);   // 08.11.2026 (S21)
                else placement_panel(*L, sel_.k == K_ITEMS);
            }
        };
        ImVec2 pp;
        if (drawer) pp = ImVec2(area0.x + area_w + ImGui::GetStyle().ItemSpacing.x, area0.y);   // (S22b) beside the view and the drawer
        else {
            ImGui::SameLine();
            pp = ImGui::GetCursorScreenPos();
        }
        if (!panel_out) panel_grip(pkey, pp.x, pp.y, panel_h, pw, pw_lo, pw_hi);   // 07.11.2026: its left edge - drag: wider or narrower
        ImGui::SetCursorScreenPos(pp);
        ImGui::BeginChild("place", ImVec2(pw, panel_h), ImGuiChildFlags_Borders);
        panel_hov_ = !texp && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);   // 01.11.2026 (review): the view's keys here too
        if (!panel_out) body();
        else {   // the strip of Display's panel out: Show and Back
            const float bw = ImGui::GetContentRegionAvail().x;
            ImGui::TextDisabled("Panel");
            if (ImGui::Button("Show###pnlshow", ImVec2(bw, 0))) pop_raise(pop_[kPopPanel].win);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Brings the panel's window up");
            if (ImGui::Button("Dock###pnlback", ImVec2(bw, 0))) pop_toggle(kPopPanel, false);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("The panel back into the studio's window");
        }
        ImGui::EndChild();
        if (panel_out && pop_[kPopPanel].on) {   // the panel in its own window (its sections' Pop out there too)
            pop_[kPopPanel].title = "Edit Mesh" + (disp_.st.empty() ? std::string() : " ST" + disp_.st);
            pop_begin(kPopPanel);
            panel_hov_ = panel_hov_ || ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
            list_ctx_ = 1;
            body();
            list_ctx_ = 0;
            pop_end();
        }
    }
    if (!free_out) corners();
}

// 01.11.2026 (review: "a message beside the buttons is cut off, missed and never goes"): what a room editor said last, over
// the bottom of its view - a refusal orange and longer (9 s, else 6 s); it fades, the mouse over it keeps it, a click lets it go
void App::view_toast(Loaded& L, float x, float y, float w, bool draw, float r[4]) {
    RoomEdit& E = L.ed;
    r[0] = r[1] = r[2] = r[3] = 0;
    const double now = ImGui::GetTime();
    if (E.msg != E.msg_seen) { E.msg_seen = E.msg; E.msg_t = now; }
    if (E.msg.empty()) return;
    const std::string& m = E.msg;
    auto has = [&](const char* s) { return m.find(s) != std::string::npos; };
    auto starts = [&](const char* s) { return m.rfind(s, 0) == 0; };
    const bool bad = (!E.msg_no.empty() && m == E.msg_no) || starts("Not ") || starts("Cannot") || starts("No ") || starts("Wait") || has("full") || has("would stop") ||
                     has(", but ") || starts("Не ") || starts("Нет ") || starts("Дождись") || has(" нет ") || has(", но ");
    const double life = bad ? 9.0 : 6.0, age = now - E.msg_t;
    if (age > life) {
        if (draw) { E.msg.clear(); E.msg_seen.clear(); }   // gone: the same message later shows again
        return;
    }
    const float wrap = std::min(w - 12.0f, 560.0f), pad = 6.0f;
    const ImVec2 ts = ImGui::CalcTextSize(m.c_str(), nullptr, false, wrap);
    r[0] = x; r[1] = y - ts.y - pad * 2; r[2] = x + ts.x + pad * 2; r[3] = y;
    if (!draw) return;
    const bool over = ImGui::IsMouseHoveringRect(ImVec2(r[0], r[1]), ImVec2(r[2], r[3])) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    if (over && age > 1.0) E.msg_t = now - 1.0;
    if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) E.msg_t = now - life + 0.3;
    const float a = (float)std::clamp(life - age, 0.0, 1.0);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(r[0], r[1]), ImVec2(r[2], r[3]), IM_COL32(20, 22, 26, (int)(220 * a)), 4.0f);
    const ImU32 col = bad ? IM_COL32(255, 165, 80, (int)(255 * a)) : IM_COL32(225, 228, 232, (int)(255 * a));
    dl->AddText(nullptr, 0.0f, ImVec2(r[0] + pad, r[1] + pad), col, m.c_str(), nullptr, wrap);
}

// 02.11.2026 (item 23, S1.1): the frame as the edit views' tool (manip.h) sees it. F1 (keys): Q / E, Delete, F and End act with
// the mouse over the view or the editor's panel, no field typed in, no menu open, never with Ctrl, never while the right button
// flies the view or before its Q / E are up; Ctrl+wheel over the view stays the wheel's turn (manip.cpp)
ManipEnv App::manip_env(bool hovered, float img_x, float img_y) {
    ManipEnv env;
    env.view = &v3d_;
    Loaded* L = sel_.f ? load(sel_.f) : nullptr;
    env.room = L && L->c.is_room ? &L->c.room : nullptr;
    env.img_x = img_x;
    env.img_y = img_y;
    env.hovered = hovered;
    const ImGuiIO& io = ImGui::GetIO();
    env.flying = fly_hold_;
    env.qe_block = qe_block_;
    env.keys = (hovered || panel_hov_) && !io.WantTextInput && !popup_was_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && !io.KeyCtrl &&
               !fly_hold_ && !qe_block_;
    env.step_mm = snap_move_;
    env.step_turn = snap_turn_;
    return env;
}

// 01.11.2026 (STUDIO_REVIEW_1101 4.1): the step of moving and turning by the mouse in the view (the room's editors and the
// scenario): a dragged place goes to the step's grid, a turn to its multiples
void App::snap_corner(float x, float y, float w) {
    auto mv = [](int s) { return strfmt(T("%g m", "%g м"), s / 1000.0); };   // (01.11.2026, review: one unit, as a drag says it)
    std::string cur = mv(snap_move_);
    if (snap_turn_) cur += strfmt(", %g°", snap_turn_ * 360.0 / 4096);
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 3, y - 2), ImVec2(x + w + 3, y + ImGui::GetFrameHeight() + 2), IM_COL32(20, 22, 26, 170), 4.0f);
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::SetNextItemWidth(w);
    if (ImGui::BeginCombo("###viewsnap", strfmt(T("Step %s", "Шаг %s"), cur.c_str()).c_str(), ImGuiComboFlags_HeightLargest)) {   // (S92) every row
        ImGui::SeparatorText(T("Move", "Сдвиг"));
        for (int s : {10, 100, 500})
            if (ImGui::Selectable(strfmt("%s###mv%d", mv(s).c_str(), s).c_str(), snap_move_ == s)) snap_move_ = s;
        ImGui::SeparatorText(T("Turn", "Поворот"));
        for (int s : {0, 128, 512})
            if (ImGui::Selectable(s ? strfmt("%g°###tn%d", s * 360.0 / 4096, s).c_str() : T("Free###tn0", "Свободно###tn0"), snap_turn_ == s)) snap_turn_ = s;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("Grid of dragging in the view: places snap to the step, turns to its multiples.\n"
                                  "Q / E and Ctrl + wheel turn by this step (free: 22.5° and 5.6°); the ring free + Shift: 11.25°.",
                                  "Сетка перетаскивания в виде: места - по шагу, повороты - кратно ему.\n"
                                  "Q / E и Ctrl + колесо поворачивают на этот шаг (свободно: 22.5° и 5.6°); кольцо свободно + Shift: 11.25°."));
}

// 01.11.2026 (STUDIO_REVIEW_1101 4.1): what the ME camera shows of Regina standing at x, y (her feet), z facing th - the
// game's walk pose with its defaults (runtime memory.c, the over-the-shoulder camera): the point it turns about 1560 over her
// feet, 1700 back at 0.35 rad down, the shoulder to her right (287 at 16:9), 41.11 degrees of view up and down
void App::look_as_regina(float x, float y, float z, float th) {
    const float p = 0.35f, D = 1700.0f;
    const float t = std::clamp((6500.0f - D) / 5900.0f, 0.0f, 1.0f), s = 0.32f * powf(t, 4.5f) / 0.75f * D;
    const float piv[3] = {x, y - 1560.0f, z};
    const float dir[3] = {sinf(th) * cosf(p), sinf(p), cosf(th) * cosf(p)}, right[3] = {cosf(th), 0, -sinf(th)};
    float eye[3], tgt[3];
    for (int k = 0; k < 3; k++) {
        tgt[k] = piv[k] + right[k] * s;
        eye[k] = tgt[k] - dir[k] * D;
    }
    v3d_.look_from(eye, tgt);
    view_cam_ = -1;
    view_regina_ = true;
    regina_at_[0] = x; regina_at_[1] = y; regina_at_[2] = z; regina_at_[3] = th;
}

float App::view_heading() const {
    float e[3], t[3];
    game_view_eye(e, t);   // (S98) on Edit Mesh the left view's camera: Up walks her into its picture
    const float fx = t[0] - e[0], fz = t[2] - e[2];
    return fx * fx + fz * fz < 1 ? 0.0f : atan2f(fx, fz);
}

// 02.12.2026 (S98, the player: "I would like to pick the camera, and on the left the view from the camera, and on the right the
// studio's view, in which I pick the polygons"): through a camera of the game - on Edit Mesh of a room the left view's (its eye and
// target, scr_scene_view draws it; the studio's view stays where the user has it), elsewhere the one view's
void App::look_game(const float e[3], const float t[3]) {
    if (!cam_pane_) {
        v3d_.look_from(e, t);
        return;
    }
    memcpy(pane_cam_, e, 3 * sizeof(float));
    memcpy(pane_cam_ + 3, t, 3 * sizeof(float));
    pane_cam_ok_ = true;
}

// the studio's view moved by the user (turned, panned, zoomed, flown, fitted): off the camera of the game it looked through, off the
// ME camera; on Edit Mesh the camera is the left view's - it stays (Original)
void App::view_moved() {
    if (!cam_pane_) {
        view_cam_ = -1;
        pane_free_f_ = nullptr;   // (the review) moved here: the view Edit Mesh left is not brought back
    }
    view_regina_ = false;
}

void App::game_view_eye(float e[3], float t[3]) const {
    if (cam_pane_ && view_cam_ >= 0 && pane_cam_ok_) {
        memcpy(e, pane_cam_, 3 * sizeof(float));
        memcpy(t, pane_cam_ + 3, 3 * sizeof(float));
        return;
    }
    v3d_.eye_mm(e);
    v3d_.target_mm(t);
}

View3D& App::game_view3d() { return pane_shown_ && v3d_scene_ok_ ? v3d_scene_ : v3d_; }

// 01.11.2026 (player: "the 3D view: move, create, add anything there is in the game"): the room through a camera of the game -
// what the player will see of what is placed; moving the view, a double click or F give the Studio's view back.
// 10.11.2026 (S37k, the player: "this is 506 as an example. You found three cameras here, but there are many more... why only
// three? ...you do not show all the cameras of the in-game views, and let look through them"): every camera of the room, not
// only the fixed ones (cam_eval, ui_cams.cpp, the game's handlers) - the following, turning and sliding ones with Regina at
// the middle of their zone (her mark), a holding one with the view of the camera next to it as she comes in from its zone
void App::view_cam_corner(const FileContent& c, float x, float y, float w, bool draw) {
    // 01.11.2026 (4.2.12): as the Cameras view has them (S37k: the list itself in game_cams, ui_cams.cpp - the page lists them too)
    const std::vector<GameCam> views = game_cams(c);
    auto look = [&](const GameCam& v) { game_cam_look(v); };
    if (view_cam_req_ >= 0) {   // --view-cam N: the first view of camera N
        for (const GameCam& v : views)
            if (v.num == view_cam_req_ && v.ok) { look(v); break; }
        view_cam_req_ = -1;
    }
    if (!vcam_probe_.empty() && vcam_probe_n_ >= 0) {   // --view-cams-probe <dir> (S37k): each view a few frames, a shot of it
        const fs::path dir = u8path(vcam_probe_);
        const int i = vcam_probe_n_ / 4, ph = vcam_probe_n_ % 4;
        vcam_probe_n_++;
        if (i < (int)views.size()) {
            if (ph == 0 && views[i].ok) look(views[i]);
            if (ph == 3 && views[i].ok) snap_path = path_u8(dir / strfmt("view%02d_cam%d.png", i, views[i].num));
        } else {
            const std::vector<CameraRec> cams = cams_now(c);
            std::string s = strfmt("%s: %d records, %d views\n", c.file ? c.file->stem.c_str() : "?", (int)cams.size(), (int)views.size());
            for (size_t k = 0; k < views.size(); k++) {
                const GameCam& v = views[k];
                std::string recs;
                for (int r : v.recs) recs += strfmt(" %d", r);
                s += strfmt("view%02d %-52s type %d recs%s ok %d her %.0f %.0f %.0f eye %.0f %.0f %.0f target %.0f %.0f %.0f\n", (int)k,
                            game_cam_name(v, true).c_str(), cams[v.recs[0]].raw[0], recs.c_str(), v.ok ? 1 : 0, v.reg[0], v.reg[1], v.reg[2],
                            v.eye[0], v.eye[1], v.eye[2], v.tgt[0], v.tgt[1], v.tgt[2]);
            }
            write_text(dir / "views.txt", s);
            vcam_probe_n_ = -1;
        }
    }
    if (!draw) return;   // (S98) Edit Mesh: its panel's list
    int cur = -1;
    for (size_t i = 0; i < views.size() && cur < 0 && view_cam_ >= 0; i++)
        if (std::find(views[i].recs.begin(), views[i].recs.end(), view_cam_) != views[i].recs.end()) cur = (int)i;
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 3, y - 2), ImVec2(x + w + 3, y + ImGui::GetFrameHeight() + 2), IM_COL32(20, 22, 26, 170), 4.0f);
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::SetNextItemWidth(w);
    const char* regina = T("Regina (ME camera)", "Регина (камера ME)");   // 01.11.2026 (review): View as Regina said here too
    const ImGuiID cid = ImGui::GetID("###viewcam");
    const std::string cur_name = cur >= 0 ? game_cam_name(views[cur], false) : std::string();
    // 30.11.2026 (S92, the player: "so the whole list shows"): every camera of the room, as tall as the screen lets it
    const bool cam_open = ImGui::BeginCombo("###viewcam", cur >= 0 ? cur_name.c_str() : view_regina_ ? regina : T("Studio view", "Вид студии"),
                                            ImGuiComboFlags_HeightLargest);
#ifdef IMGUI_ENABLE_TEST_ENGINE
    // (08.11.2026, S22f: a combo tells the test hooks no label - --ui-crawl finds this one by it)
    if (GImGui->TestEngineHookItems) ImGuiTestEngineHook_ItemInfo(GImGui, cid, "###viewcam", 0);
#else
    (void)cid;
#endif
    if (cam_open) {
        if (view_regina_) ImGui::Selectable(regina, true);
        if (ImGui::Selectable(T("Studio view", "Вид студии"), cur < 0 && !view_regina_)) view_fit(c);
        for (size_t i = 0; i < views.size(); i++) {
            ImGui::BeginDisabled(!views[i].ok);
            if (ImGui::Selectable(strfmt("%s###cam%d", game_cam_name(views[i], true).c_str(), views[i].recs[0]).c_str(), (int)i == cur)) look(views[i]);
            ImGui::EndDisabled();
            const std::string t = game_cam_tip(views[i]);
            if (!t.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", t.c_str());
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("Look through a camera of the game: what the player sees of what you place (the 4:3 frame).\n"
                                  "The moving ones are shown with Regina at the middle of their zone (the mark).\n"
                                  "The arrows or W A S D walk her (Shift: run): the cameras switch by her zone as in the game.\n"
                                  "Turning, moving or zooming the view, a double click or F give the Studio's view back.",
                                  "Смотреть через камеру игры: что игрок увидит из расставленного (кадр 4:3).\n"
                                  "Подвижные показаны с Региной в середине своей зоны (метка).\n"
                                  "Стрелки или W A S D ведут её (Shift: бег): камеры переключаются по её зоне, как в игре.\n"
                                  "Поворот, сдвиг или приближение вида, двойной щелчок или F возвращают вид студии."));
}

// 10.11.2026 (S37k, the player: "an option to change how the room is shown: backface culling, wireframe, a see-through
// one... in this state it is awkward to watch the room, to place the light: it is all closed, because of the two-sided
// textures"): how the view draws the room - only the view (the game and the files stay as they are)
void App::view_look_corner(float x, float y, float w) {
    const char* const en[4] = {"Solid", "No backs", "X-ray", "Wireframe"};
    const char* const ru[4] = {"Сплошной", "Без изнанки", "Рентген", "Каркас"};
    const char* const tip_en[4] = {"As before: a two-sided face is seen from both sides.",
                                   "Only the faces turned to you, two-sided ones too:\na closed room opens from outside.",
                                   "Every face see-through, from both sides: what is behind the walls shows.",
                                   "Only the edges of all the faces."};
    const char* const tip_ru[4] = {"Как раньше: двустороннюю грань видно с обеих сторон.",
                                   "Только грани, повёрнутые к вам, и двусторонние тоже:\nзакрытая комната открывается снаружи.",
                                   "Все грани полупрозрачные, с обеих сторон: видно, что за стенами.",
                                   "Только рёбра всех граней."};
    const int cur = std::clamp(v3d_.look_mode, 0, 3);
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 3, y - 2), ImVec2(x + w + 3, y + ImGui::GetFrameHeight() + 2), IM_COL32(20, 22, 26, 170), 4.0f);
    ImGui::SetCursorScreenPos(ImVec2(x, y));
    ImGui::SetNextItemWidth(w);
    const ImGuiID lid = ImGui::GetID("###viewlook");
    const bool open = ImGui::BeginCombo("###viewlook", T(en[cur], ru[cur]));
#ifdef IMGUI_ENABLE_TEST_ENGINE
    if (GImGui->TestEngineHookItems) ImGuiTestEngineHook_ItemInfo(GImGui, lid, "###viewlook", 0);
#else
    (void)lid;
#endif
    if (open) {
        for (int k = 0; k < 4; k++) {
            if (ImGui::Selectable(strfmt("%s###look%d", T(en[k], ru[k]), k).c_str(), k == cur)) v3d_.look_mode = k;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T(tip_en[k], tip_ru[k]));
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("How the view draws the room (only the view: the game and the files stay as they are).",
                                  "Как вид рисует комнату (только вид: игра и файлы не меняются)."));
}

// 01.11.2026: the name of a state: the flags it sets, as the game's banks mean them (scn_ops: 0 story, 4 enemy dead, 7 item
// taken, 9 door open, 11 keys); 02.11.2026 (4.2.16): by the name of each flag when it has one (nm: "" - none)
static std::string state_name(const RoomState& s, int k, const std::function<std::string(int)>& nm) {
    std::string out;
    for (auto& f : s.flags) {
        const int bank = f.first / 1000, bit = f.first % 1000;
        if (!out.empty()) out += ", ";
        const std::string n = nm(f.first);
        out += !n.empty()   ? n
               : bank == 0  ? strfmt(T("Story %d", "Сюжет %d"), bit)
               : bank == 4  ? strfmt(T("Enemy %d dead", "Враг %d убит"), bit)
               : bank == 7  ? strfmt(T("Item %d taken", "Предмет %d взят"), bit)
               : bank == 9  ? strfmt(T("Door %d open", "Дверь %d открыта"), bit)
               : bank == 11 ? strfmt(T("Key %d", "Ключ %d"), bit)
                            : strfmt(T("Flag %d/%d", "Флаг %d/%d"), bank, bit);
    }
    return strfmt("%d. %s", k + 1, out.empty() ? T("Base", "Исходное") : out.c_str());
}

// 13.11.2026 (S50, the player: "a drop-down - the start state, then the wrecked one; or a state that changes bit by bit, as the
// tyrannosaur wrecks the room... super casual, super simple"; "the fewest clicks"): the bar over a room view - the State list (a
// room with more than one), the Scene list (the events that change the room's pieces: picked - it plays once to its end), the
// steps of the scene picked (|< < k/N > >| Play), Dynamic (the pieces the game changes: on - drawn, outlined pink in Display; off -
// only what never changes), and Fix when the player's new pieces stand in a branch of the room's start.
// 13.11.2026 (S54, the player: "remove the duplicates of these players of cutscenes and events, leave only one"): the Scene list
// and its steps went - the events play in Display's Script (Page through: the list, the timeline at the bottom)
static const float kStateW = 190.0f;
static const float kShowW = 150.0f;   // 16.11.2026 (S68): Display's Show list on the bar
static const ImVec4 kDynText(1.0f, 0.45f, 0.85f, 1.0f);

static std::string fix_label(int n) { return strfmt("Fix %d new piece%s###newfix", n, n == 1 ? "" : "s"); }

// 14.12.2026 (S138): the box My light before the Light list - a checkbox's width (its square, the gap, its name)
static float light_box_w() { return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize("My light").x; }

static const float kListMin = 100.0f;   // 03.12.2026 (S99): the bar's lists in a narrow view - not narrower

// 03.12.2026 (S99, Edit Mesh's split: the studio's view beside the camera's - down to 160 px - had the bar past its right edge,
// its Show list over the panel): the bar's items in the width room. nat: each one's own width (the state list, Dynamic, Show,
// Fix; 0: not on the bar). A row takes the items in order while their least widths fit (a list's least: kListMin; the first of
// a row always), then its lists give what it is over, evenly, each down to its least. x, y, w: where each stands from the bar's
// corner and how wide; h: the bar's height (rows fh high, rgap apart). Returns its width; in room enough - one row, as before.
// 14.12.2026 (S130): five items - the state list, Dynamic, Show, Light (a list too), Fix. (S138) lead: the part of an item before its
// list that does not narrow (Light: the box My light) - a list gives only from its own part, down to kListMin
static float bar_rows(const float nat[5], const float lead[5], float room, float gap, float fh, float rgap, float x[5], float y[5], float w[5],
                      float& h) {
    auto list = [](int i) { return i == 0 || i == 2 || i == 3; };
    auto least = [&](int i) { return list(i) ? lead[i] + std::min(nat[i] - lead[i], kListMin) : nat[i]; };
    for (int i = 0; i < 5; i++) x[i] = y[i] = w[i] = 0;
    float wide = 0, top = 0;
    int i = 0;
    while (i < 5) {
        if (nat[i] <= 0) {
            i++;
            continue;
        }
        int row[5], m = 0;
        float lo = 0, full = 0;
        for (int j = i; j < 5; j++) {
            if (nat[j] <= 0) continue;
            const float g = m ? gap : 0;
            if (m && lo + g + least(j) > room) break;
            lo += g + least(j);
            full += g + nat[j];
            row[m++] = j;
        }
        float rw[5];
        for (int k = 0; k < m; k++) rw[k] = nat[row[k]];
        float over = full - room;
        for (int pass = 0; pass < 3 && over > 0; pass++) {   // three lists at most: what one cannot give, the others
            int give = 0;
            for (int k = 0; k < m; k++) give += list(row[k]) && rw[k] > least(row[k]);
            if (!give) break;
            const float each = over / give;
            for (int k = 0; k < m; k++) {
                if (!list(row[k]) || rw[k] <= least(row[k])) continue;
                const float d = std::min(each, rw[k] - least(row[k]));
                rw[k] -= d;
                over -= d;
            }
        }
        float at = 0;
        for (int k = 0; k < m; k++) {
            const int j = row[k];
            x[j] = at;
            y[j] = top;
            w[j] = std::floor(rw[k]);
            at += w[j] + gap;
        }
        wide = std::max(wide, at - gap);
        top += fh + rgap;
        i = row[m - 1] + 1;
    }
    h = top > 0 ? top - rgap : 0;
    return wide;
}

float App::state_bar_w(Loaded& L, float room) {
    bar_ = StateBarAt();
    if (!L.c.is_room) return 0;
    const bool show = sel_.k == K_DISPLAY;   // 16.11.2026 (S68): Display's Show list (a room with no script: the list alone)
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight(), gap = st.ItemSpacing.x, pad = 2 * st.FramePadding.x;
    // the state list, Dynamic, Show, Light (14.12.2026, S130: every room's view - as wide as its longest name; S138: the box My light
    // before it, a part that does not narrow), Fix
    const float box = light_box_w() + gap;
    float nat[5] = {0, 0, show ? kShowW : 0.0f, box + ImGui::CalcTextSize("Light: My light + original").x + fh + pad, 0};
    const float lead[5] = {0, 0, 0, box, 0};
    if (L.c.room.script_size) {
        const int n = states_fresh(L);
        const RoomEdit& E = L.ed;
        if (n > 1) nat[0] = kStateW;
        nat[1] = fh + st.ItemInnerSpacing.x + ImGui::CalcTextSize("Dynamic").x;
        if (E.new_in_branch > 0) nat[4] = ImGui::CalcTextSize(fix_label(E.new_in_branch).c_str(), nullptr, true).x + pad;
    }
    return bar_rows(nat, lead, room, gap, fh, 8.0f, bar_.x, bar_.y, bar_.w, bar_.h);
}

void App::state_corner(Loaded& L, float x, float y, float w) {
    RoomEdit& E = L.ed;
    const int n = (int)E.states.list.size();
    bool changed = false;
    // 22.12.2026 (S182): the light map for the game is of the whole room (lights_game): every state and piece for its bake's start,
    // then the state picked and Dynamic as they were
    if (gb_whole_) {
        gb_whole_ = false;
        E.state_view = -1;
        view_dyn_ = true;
        changed = true;
    } else if (gb_back_on_ && !gb_go_ && !lmb_.on && !lxc_.on) {   // (the review) a batch, a paste: at its end - the map of a room put
        gb_back_on_ = false;                                        // back at once finished behind the view, and the batch waited for it
        view_dyn_ = gb_back_dyn_;
        for (const auto& [f, s] : gb_back_states_) {
            const auto it = cache_.find(f);
            if (s >= 0 && it != cache_.end() && it->second->ed.loaded) it->second->ed.state_view = s;
        }
        gb_back_states_.clear();
        changed = true;
    }
    if (state_req_ > 0) {   // --state N
        E.state_view = state_req_ <= n ? state_req_ - 1 : -1;
        state_req_ = 0;
        changed = true;
    }
    if (E.state_view >= n) E.state_view = -1;
    // 03.12.2026 (S99): its items where state_bar_w put them (rows in a narrow view, the lists narrower)
    const StateBarAt B = bar_;
    ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(x - 3, y - 2), ImVec2(x + w + 3, y + B.h + 2), IM_COL32(20, 22, 26, 170), 4.0f);
    if (!L.c.room.script_size) {   // 16.11.2026 (S68): no states and nothing dynamic - Display's Show list alone; (S130) and Light
        if (B.w[2] > 0) {
            ImGui::SetCursorScreenPos(ImVec2(x + B.x[2], y + B.y[2]));
            disp_show_list(B.w[2]);
        }
        ImGui::SetCursorScreenPos(ImVec2(x + B.x[3], y + B.y[3]));
        light_list(B.w[3]);
        return;
    }
    const bool has_list = B.w[0] > 0;   // the state list (a room with more than one)
    const std::string all = T("All states", "Все состояния");
    int pick = -2;
    const std::function<std::string(int)> fnm = [this](int key) { return flag_name(key); };   // 02.11.2026 (4.2.16)
    ImGui::SetCursorScreenPos(ImVec2(x + B.x[0], y + B.y[0]));
    if (has_list) ImGui::SetNextItemWidth(B.w[0]);
    if (has_list && ImGui::BeginCombo("###roomstate", E.state_view < 0 ? all.c_str() : state_name(E.states.list[E.state_view], E.state_view, fnm).c_str(),
                                   ImGuiComboFlags_HeightLargest)) {   // (S92) every state of the room
        if (ImGui::Selectable(all.c_str(), E.state_view < 0)) pick = -1;
        const RoomState& base = E.states.list[0];
        for (int k = 0; k < n; k++) {
            const RoomState& s = E.states.list[k];
            if (ImGui::Selectable(strfmt("%s###st%d", state_name(s, k, fnm).c_str(), k).c_str(), E.state_view == k)) pick = k;
            if (!ImGui::IsItemHovered()) continue;
            int more = 0, less = 0;
            for (int64_t a : s.shown) more += !base.shown.count(a);
            for (int64_t a : base.shown) less += !s.shown.count(a);
            std::string cams;
            for (int r : s.shots) cams += strfmt(cams.empty() ? "%d" : ", %d", L.c.room.cameras[r].raw[2]);
            std::string tip = strfmt(T("Phase %d, game cameras %s", "Фаза %d, камеры игры %s"), s.phase, cams.c_str());
            if (k) tip += strfmt(T("\nSections: %d more, %d fewer than in 1", "\nСекции: на %d больше, на %d меньше, чем в 1"), more, less);
            tip += "\n" + (s.flags.empty() ? std::string(T("All flags clear", "Все флаги сброшены")) : room_state_flags(s));
            ImGui::SetTooltip("%s", tip.c_str());
        }
        ImGui::EndCombo();
    }
    if (has_list && ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The room at a moment of the story: the sections the game shows then.\nAll states: every version at once.",
                                  "Комната в момент сюжета: секции, которые игра тогда показывает.\nВсе состояния: все версии сразу."));
    if (pick != -2 && pick != E.state_view) {
        E.state_view = pick;
        states_fresh(L);   // (S50) the scenes from it
        changed = true;
    }
    // (S50) Dynamic
    ImGui::SetCursorScreenPos(ImVec2(x + B.x[1], y + B.y[1]));
    bool d = view_dyn_;
    ImGui::PushStyleColor(ImGuiCol_Text, kDynText);
    const bool dch = checkbox("Dynamic###viewdyn", &d);
    ImGui::PopStyleColor();
    if (dch) {
        view_dyn_ = d;
        changed = true;
    }
    if (ImGui::IsItemHovered()) {
        int nd = 0, ns = 0;
        for (const json& p : E.pieces) (kind_dynamic(piece_kind(L, p)) ? nd : ns)++;
        std::string tip = strfmt("Pieces of this room the game changes: %d (static: %d)\n"
                                 "On: drawn (in Edit Mesh outlined pink; in All states a piece only a cutscene shows too).\n"
                                 "Off: hidden - the room shows only what never changes, the part to edit safely.\n"
                                 "The room's body (no script piece) is static\n\n",
                                 nd, ns);
        for (const char* k : {"moves", "story", "swap", "gone", "event", "entry", "item", "camera", "static"}) tip += kind_words(k) + "\n";
        tip += "\nThe kinds: the game's story file (RoomBake\\story); your new pieces - the studio's reading of the script";
        ImGui::SetTooltip("%s", tip.c_str());
    }
    if (B.w[2] > 0) {   // 16.11.2026 (S68, the audit's B11): Display's Show list - its panel's four ticks
        ImGui::SetCursorScreenPos(ImVec2(x + B.x[2], y + B.y[2]));
        if (!shot_path.empty() && std::getenv("DCME_PROBE_SHOW_LIST") && frame_no >= shot_after - 4) {   // checks: the list open for the shot
            const ImGuiID pid = ImHashStr("##ComboPopup", 0, ImGui::GetID("###dshow"));
            if (!ImGui::IsPopupOpen(pid, ImGuiPopupFlags_None)) ImGui::OpenPopupEx(pid);
        }
        disp_show_list(B.w[2]);
    }
    // 14.12.2026 (S130): the view's light (light_list)
    ImGui::SetCursorScreenPos(ImVec2(x + B.x[3], y + B.y[3]));
    light_list(B.w[3]);
    // (S50) the player's new pieces in a branch of the room's start
    if (B.w[4] > 0) {
        ImGui::SetCursorScreenPos(ImVec2(x + B.x[4], y + B.y[4]));
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.78f, 0.3f, 1.0f));
        const bool fix = ImGui::Button(fix_label(E.new_in_branch).c_str());
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", strfmt("%d of your new pieces stand in a branch of the room's start (past a flag test):\n"
                                           "the game makes them in some of its states only. Click: move them where the start\n"
                                           "always comes - the game makes them in every state",
                                           E.new_in_branch)
                                        .c_str());
        if (fix) {
            pieces_every_entry(L);
            changed = true;
        }
    }
    if (changed) {
        room_mesh(L, true);
        if (sel_.k == K_PIECES) placement_refresh(L, 2);
    }
}

// 14.12.2026 (S130, the player: "a light switch in the view, like Dynamic and the drop-down Show, to see it on every page: Unlit,
// my light, my light and the original light shown at once, just the original light, and that's all"; "my light - I set Painted
// shading to 0 there myself"; my light + original - his pick: "the painted light + my lamps"): the view's light on the bar of
// every room's view, one pick for all its pages (lights_game draws it as the game's shader; light_view: not picked yet - the
// Lights page My light, the other pages Original). The checks' own views (the lamps' table, the studio's shading) are not in it
namespace {
struct LightViewItem {
    const char* name;
    int mode;   // lights_lit_mode_
    const char* tip;
};
const LightViewItem kLightViews[5] = {
    {"Unlit", 5, "Each polygon's own colour: its texture as it is (a polygon with no texture - its colours); no light, no shade"},
    // 16.12.2026 (S160, the player: "And where is the view switch, to look only at the maps, the lightmaps only?")
    {"Light map", 7,
     "My light with every polygon grey: the light map alone - its light, shadows and bounces as the game takes them ready, its\n"
     "texels' steps; the painted light where the room has no map. The textures' see-through texels stay see-through"},
    {"My light", 0,
     "The new light as the game bakes it from this room's lamps (yours from the Lights page; a room you have not lit - the game's\n"
     "auto-light): the light map with its bounces and shadows and the Room look - its Painted shading mixes in the painted light\n"
     "(0: none of it); the moon in a room with sky, the glowing fixtures, the emissive areas. A room with no light file to bake\n"
     "keeps its painted light; a polygon's back the bake has not lit - only the ambient light"},
    {"My light + original", 6,
     "The painted light as in Original, and over it what My light's lamps add (its light over its ambient: the lamps, their\n"
     "shadows, the bounces); the moon in a room with sky, the glowing fixtures, the emissive areas. A polygon's back the bake\n"
     "has not lit: the painted light alone. Only the studio shows this - the game draws My light or Original"},
    {"Original", 3,
     "The room as the game draws it now: its painted light (the light and shade the disc has in the polygons' colours),\n"
     "none of the new light - the game's build has it off"},
};
}  // namespace

const char* App::light_view_name() const {
    if (!lights_lit_) return "Studio shading";   // the checks' own
    const int vm = light_view();
    for (const LightViewItem& v : kLightViews)
        if (v.mode == vm) return v.name;
    return vm == 1 ? "Lamps only" : "As on Regina";   // the checks' own (the lamps' table)
}

void App::light_list(float w) {
    if (lights_lit_mode_ < 0 && !shot_path.empty())   // checks: the view's light for the shot (DCME_PROBE_LIGHT_VIEW=5, 0, 6 or 3)
        if (const char* e = std::getenv("DCME_PROBE_LIGHT_VIEW")) lights_lit_mode_ = std::atoi(e);
    int vm = light_view();
    // 14.12.2026 (S138, the player: "just a tick to switch My light and Original. On - off. Turn my light on and turn my light off,
    // and then it changes to the original. A tick of its own like that, because now it is awkward to open it and click every
    // time"): on - My light, off - Original; on while the view shows My light (Unlit, My light + original: off - a click turns My
    // light on). The list beside it as before
    bool mine = lights_lit_ && vm == 0;
    if (checkbox("My light###viewmylight", &mine)) {
        lights_lit_ = true;
        lights_lit_mode_ = mine ? 0 : 3;
        vm = light_view();
    }
    const ImVec2 bx0 = ImGui::GetItemRectMin(), bx1 = ImGui::GetItemRectMax();
    mylight_box_[0] = bx0.x;
    mylight_box_[1] = bx0.y;
    mylight_box_[2] = bx1.x;
    mylight_box_[3] = bx1.y;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "On: the view shows My light. Off: Original (the room as the game draws it now).\n"
                                "The list beside it has all the views' lights. The view only: the game is not changed by it");
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine(0, gap);
    if (!shot_path.empty() && std::getenv("DCME_PROBE_LIGHT_LIST") && frame_no >= shot_after - 4) {   // checks: the list open for the shot
        const ImGuiID pid = ImHashStr("##ComboPopup", 0, ImGui::GetID("###viewlight"));
        if (!ImGui::IsPopupOpen(pid, ImGuiPopupFlags_None)) ImGui::OpenPopupEx(pid);
    }
    ImGui::SetNextItemWidth(std::max(w - light_box_w() - gap, ImGui::GetFrameHeight() * 2));
    const bool bare = scr_on_ && scm_no_ && lights_lit_ && (vm == 0 || vm == 6 || vm == 7);   // (S195) a scene of a room whose lights have no map yet
    const bool open = ImGui::BeginCombo("###viewlight", (std::string("Light: ") + light_view_name() + (bare ? ", not baked" : "")).c_str(), ImGuiComboFlags_HeightLargest);
    if (!open && ImGui::IsItemHovered()) {
        std::string tip = "How the view lights the room, on every page of it (the view only: the game is not changed by it)";
        for (const LightViewItem& v : kLightViews)
            if (lights_lit_ && v.mode == vm) tip += std::string("\n\n") + v.name + ": " + v.tip;
        if (bare) tip += "\n\nNow: the scene in the game's painted light - this room's lights have no light map yet (Light sources, Bake lights)";
        else if (lights_lit_ && vm != 1 && vm != 2 && !gb_status_.empty()) tip += "\n\nNow: " + gb_status_;
        ImGui::SetTooltip("%s", tip.c_str());
    }
    if (!open) return;
    for (const LightViewItem& v : kLightViews) {
        const bool cur = lights_lit_ && v.mode == vm;
        if (ImGui::Selectable(v.name, cur)) {
            lights_lit_ = true;
            lights_lit_mode_ = v.mode;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", v.tip);
        if (cur) ImGui::SetItemDefaultFocus();
    }
    ImGui::EndCombo();
}

// 14.12.2026 (S138) checks: DCME_PROBE_MYLIGHT_CLICKS=N (with --shot) - ImGui's mouse clicks the box My light N times (once the bar
// has drawn it: one click every 40 frames, the mouse away after each), then <shot>.mylight.txt: the clicks, the view's light, the box
void App::mylight_feed() {
    static int want = -1, f0 = -1;
    if (want < 0) {
        const char* e = shot_path.empty() ? nullptr : std::getenv("DCME_PROBE_MYLIGHT_CLICKS");
        want = e ? std::max(0, std::atoi(e)) : 0;
    }
    if (want <= 0 || frame_no < 40 || mylight_box_[2] <= mylight_box_[0]) return;
    if (f0 < 0) f0 = frame_no;
    const int f = frame_no - f0, k = f / 40, t = f % 40;
    ImGuiIO& io = ImGui::GetIO();
    if (k < want) {
        io.AddMouseViewportEvent(ImGui::GetMainViewport()->ID);
        if (t <= 2) io.AddMousePosEvent((mylight_box_[0] + mylight_box_[2]) * 0.5f, (mylight_box_[1] + mylight_box_[3]) * 0.5f);
        else if (t == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        else if (t == 6) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        else if (t == 8) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        return;
    }
    if (t < 10) return;
    const ImVec2 o = ImGui::GetMainViewport()->Pos;   // the box in the window's pixels (the shot's)
    write_text(u8path(shot_path + ".mylight.txt"),
               strfmt("clicks %d: Light: %s, the box %s; the box at %.0f %.0f %.0f %.0f\n", want, light_view_name(),
                      lights_lit_ && light_view() == 0 ? "on" : "off", mylight_box_[0] - o.x, mylight_box_[1] - o.y, mylight_box_[2] - o.x,
                      mylight_box_[3] - o.y));
    want = 0;
}

void App::view_image() {
    if (!img_tex_) return;
    ImVec2 p0 = ImGui::GetCursorScreenPos(), cs = ImGui::GetContentRegionAvail();
    float fit = std::min((cs.x - 20) / img_w_, (cs.y - 20) / img_h_);
    if (img_zoom_ <= 0) {
        img_zoom_ = std::max(0.25f, fit >= 1 ? floorf(fit) : fit);
        img_x_ = img_y_ = 0;
    }
    ImGui::SetNextItemAllowOverlap();   // 02.11.2026 (item 20, the rest): the Mods toggle over its corner
    ImGui::InvisibleButton("canvas", cs, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 c0(p0.x + cs.x * 0.5f + img_x_ - img_w_ * img_zoom_ * 0.5f, p0.y + cs.y * 0.5f + img_y_ - img_h_ * img_zoom_ * 0.5f);
    if (ImGui::IsItemHovered() && io.MouseWheel != 0) {
        float nz = std::clamp(img_zoom_ * powf(1.25f, io.MouseWheel), 0.1f, 64.0f);
        float mx = (io.MousePos.x - c0.x) / img_zoom_, my = (io.MousePos.y - c0.y) / img_zoom_;
        img_x_ += mx * (img_zoom_ - nz);
        img_y_ += my * (img_zoom_ - nz);
        img_zoom_ = nz;
    }
    if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Left) || ImGui::IsMouseDragging(ImGuiMouseButton_Right))) {
        img_x_ += io.MouseDelta.x;
        img_y_ += io.MouseDelta.y;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) img_zoom_ = 0;
    c0 = ImVec2(p0.x + cs.x * 0.5f + img_x_ - img_w_ * img_zoom_ * 0.5f, p0.y + cs.y * 0.5f + img_y_ - img_h_ * img_zoom_ * 0.5f);
    ImVec2 c1(c0.x + img_w_ * img_zoom_, c0.y + img_h_ * img_zoom_);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(p0, ImVec2(p0.x + cs.x, p0.y + cs.y), true);
    const float cell = 12;   // шахматка под прозрачным
    ImVec2 a(std::max(c0.x, p0.x), std::max(c0.y, p0.y)), b(std::min(c1.x, p0.x + cs.x), std::min(c1.y, p0.y + cs.y));
    for (float y = a.y; y < b.y; y += cell)
        for (float x = a.x; x < b.x; x += cell) {
            int ix = (int)((x - c0.x) / cell), iy = (int)((y - c0.y) / cell);
            dl->AddRectFilled(ImVec2(x, y), ImVec2(std::min(x + cell, b.x), std::min(y + cell, b.y)),
                              ((ix + iy) & 1) ? IM_COL32(58, 60, 64, 255) : IM_COL32(44, 46, 50, 255));
        }
    dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)img_tex_), c0, c1);
    dl->PopClipRect();
    if (sel_.k != K_TEXTURE) mods_media_corner(p0.x, p0.y);
}

void App::view_audio() {
    if (pcm_.empty()) { center_text(T("No sound", "Звука нет")); return; }
    const double secs = (double)(pcm_.size() / pcm_ch_) / pcm_rate_;
    bool playing = audio_.playing();
    double t = playing ? audio_.position() : play_from_;
    bool want = playing;
    ImVec2 p0 = ImGui::GetCursorScreenPos(), cs = ImGui::GetContentRegionAvail();
    cs.y -= ImGui::GetFrameHeightWithSpacing();
    ImGui::SetNextItemAllowOverlap();   // 02.11.2026 (item 20, the rest): the Mods toggle over its corner
    ImGui::InvisibleButton("wave", cs);
    if (ImGui::IsItemClicked()) {   // клик по волне — играть с этого места
        play_from_ = std::clamp((ImGui::GetIO().MousePos.x - p0.x) / cs.x, 0.0f, 1.0f) * secs;
        audio_.play(pcm_, pcm_ch_, pcm_rate_, play_from_);
        playing = want = true;
        t = play_from_;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + cs.x, p0.y + cs.y), IM_COL32(24, 26, 29, 255));
    float mid = p0.y + cs.y * 0.5f, amp = cs.y * 0.45f;
    dl->AddLine(ImVec2(p0.x, mid), ImVec2(p0.x + cs.x, mid), IM_COL32(60, 62, 66, 255));
    size_t frames = pcm_.size() / std::max(1, pcm_ch_);
    int cols = std::max(1, (int)cs.x);
    for (int x = 0; x < cols && frames; x++) {
        size_t a = (size_t)((double)x / cols * frames), b = std::max(a + 1, (size_t)((double)(x + 1) / cols * frames));
        int mn = 0, mx = 0;
        for (size_t i = a; i < b && i < frames; i++)
            for (int ch = 0; ch < pcm_ch_; ch++) {
                int v = pcm_[i * pcm_ch_ + ch];
                mn = std::min(mn, v); mx = std::max(mx, v);
            }
        dl->AddLine(ImVec2(p0.x + x, mid - mx / 32768.0f * amp), ImVec2(p0.x + x, mid - mn / 32768.0f * amp + 1), IM_COL32(220, 120, 60, 255));
    }
    float px = p0.x + (float)(t / secs) * cs.x;
    dl->AddLine(ImVec2(px, p0.y), ImVec2(px, p0.y + cs.y), IM_COL32(255, 255, 255, 200), 2);
    mods_media_corner(p0.x, p0.y);
    if (transport(want, t, secs)) {
        play_from_ = t;
        if (playing) audio_.play(pcm_, pcm_ch_, pcm_rate_, play_from_);
    } else if (want != playing) {
        if (want) audio_.play(pcm_, pcm_ch_, pcm_rate_, play_from_ >= secs - 0.01 ? 0 : play_from_);
        else { play_from_ = audio_.position(); audio_.stop(); }
    } else if (!playing && play_from_ > 0 && t >= secs - 0.01) {
        play_from_ = 0;
    }
}

void App::view_video() {
    if (vframes_.empty()) { center_text(T("No video", "Видео нет")); return; }
    const double total = vframes_.size() / kStrFps;
    if (vplay_ && !pcm_.empty()) {
        if (audio_.playing()) vtime_ = audio_.position();
        else vplay_ = false;   // звук кончился
    }
    if (vtime_ >= total) { vtime_ = total; vplay_ = false; }
    int fi = std::clamp((int)(vtime_ * kStrFps), 0, (int)vframes_.size() - 1);
    if (fi != vshown_) {
        std::vector<uint32_t> px;
        if (str_decode(disc_, vframes_[fi], px)) set_image(vframes_[fi].w, vframes_[fi].h, px.data());
        vshown_ = fi;
    }
    ImVec2 p0 = ImGui::GetCursorScreenPos(), cs = ImGui::GetContentRegionAvail();
    cs.y -= ImGui::GetFrameHeightWithSpacing();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + cs.x, p0.y + cs.y), IM_COL32(0, 0, 0, 255));
    if (img_tex_) {
        float s = std::min(cs.x / img_w_, cs.y / img_h_);
        ImVec2 sz(img_w_ * s, img_h_ * s), a(p0.x + (cs.x - sz.x) * 0.5f, p0.y + (cs.y - sz.y) * 0.5f);
        dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)img_tex_), a, ImVec2(a.x + sz.x, a.y + sz.y));
    }
    ImGui::SetNextItemAllowOverlap();   // 02.11.2026 (item 20, the rest): the Mods toggle over its corner
    ImGui::InvisibleButton("frame", cs);
    bool click = ImGui::IsItemClicked();
    mods_media_corner(p0.x, p0.y);
    bool want = vplay_ != click;
    double t = vtime_;
    if (transport(want, t, total)) {
        vtime_ = t;
        if (vplay_ && !pcm_.empty()) audio_.play(pcm_, pcm_ch_, pcm_rate_, vtime_);
    } else if (want != vplay_) {
        vplay_ = want;
        if (vplay_) {
            if (vtime_ >= total - 0.05) vtime_ = 0;
            if (!pcm_.empty()) audio_.play(pcm_, pcm_ch_, pcm_rate_, vtime_);
        } else {
            if (!pcm_.empty()) vtime_ = audio_.position();
            audio_.stop();
        }
    }
}

// таблицы программы игры (тексты, предметы, сцены дверей) и ростер этапа — только просмотр; правка — в JSON выгрузки
void App::view_table(const FileContent& c) {
    (void)c;
    if (!tab_key_of_sel().empty()) { tables_view(); return; }   // 02.11.2026 (4.2.18): Items, Door scenes, Dinosaurs - edited (ui_tables.cpp)
    struct Col { const char* key; const char* en; const char* ru; float w; };
    std::vector<Col> cols;
    std::vector<const json*> rows;
    std::vector<std::string> groups;   // подпись группы строки (пул текстов, вариант ростера)
    if (sel_.k == K_EXE_TEXTS) {
        cols = {{"index", "#", "#", 50}, {"text", "Text", "Текст", 0}};
        for (auto& p : table_["pools"])
            for (auto& t : p["texts"]) { rows.push_back(&t); groups.push_back(p["pool"].get<std::string>() == "main" ? "" : T("system", "системный")); }
    } else if (sel_.k == K_EXE_ITEMS) {
        cols = {{"id", "id", "id", 50}, {"name", "Name", "Имя", 0}, {"class", "Class", "Класс", 70}, {"name_text", "Text", "Текст", 70},
                {"description_text", "Description", "Описание", 90}};
        for (auto& t : table_["items"]) { rows.push_back(&t); groups.push_back(""); }
    } else if (sel_.k == K_EXE_DOORS) {
        cols = {{"index", "#", "#", 50}, {"name", "Name", "Имя", 110}, {"handler_name", "Action", "Действие", 120}, {"file", "File", "Файл", 60},
                {"camera_eye", "Camera", "Камера", 0}};
        for (auto& t : table_["scenes"]) { rows.push_back(&t); groups.push_back(""); }
    } else {
        cols = {{"index", "#", "#", 40}, {"room", "Room", "Комната", 90}, {"x", "x", "x", 70}, {"y", "y", "y", 70}, {"z", "z", "z", 70},
                {"hp", "HP", "HP", 60}, {"rotation", "Turn", "Поворот", 70}};
        int vi = 0;
        for (auto& v : table_["variants"]) {
            for (auto& d : v["dinosaurs"])
                if (!d.value("empty", false)) { rows.push_back(&d); groups.push_back(table_["variants"].size() > 1 ? strfmt("%d", vi + 1) : ""); }
            vi++;
        }
    }
    if (rows.empty()) { center_text(T("Nothing here", "Пусто")); return; }
    bool grp = std::any_of(groups.begin(), groups.end(), [](const std::string& s) { return !s.empty(); });
    int nc = (int)cols.size() + (grp ? 1 : 0);
    if (!ImGui::BeginTable("tbl", nc, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerV)) return;
    if (grp) ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 80);
    for (auto& col : cols)
        ImGui::TableSetupColumn(T(col.en, col.ru), col.w > 0 ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch, col.w);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    ImGuiListClipper clip;
    clip.Begin((int)rows.size());
    while (clip.Step())
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
            ImGui::TableNextRow();
            if (grp) { ImGui::TableNextColumn(); ImGui::TextDisabled("%s", groups[r].c_str()); }
            for (auto& col : cols) {
                ImGui::TableNextColumn();
                const json& v = (*rows[r]).value(col.key, json());
                std::string s = v.is_string() ? v.get<std::string>() : v.is_null() ? std::string() : v.dump();
                for (auto& ch : s) if (ch == '\n') ch = ' ';
                ImGui::TextUnformatted(s.c_str());
            }
        }
    ImGui::EndTable();
}

void App::view_file(const FileContent& c) {
    center_text(strfmt("%s   %u %s", sel_.f->name.c_str(), sel_.f->size, T("bytes", "байт")).c_str());
    // 08.11.2026 (audit: "the room's file - a name and a size, nothing to do"): what the file holds is a click away
    const Sel s = first_content(*sel_.f);
    if (s.k == K_FILE) return;
    const char* lbl = c.is_room ? T("Open the room", "Открыть комнату") : T("Open", "Открыть");
    const float bw = std::max(200.0f, ImGui::CalcTextSize(lbl).x + 40);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - bw) * 0.5f);
    if (ImGui::Button(lbl, ImVec2(bw, 0))) select(s);
}

// ---------------------------------------------------------------- строка состояния: что выбрано
std::string App::describe(const FileContent& c) {
    const DiscFile& f = *sel_.f;
    std::string s = f.stem + "  ·  ";
    auto secs = [](double v) { return strfmt("%.2f %s", v, T("s", "с")); };
    switch (sel_.k) {
    case K_MESH:
        if (sel_.a >= 0 && sel_.a < (int)c.meshes.size())
            s += mesh_label(c.meshes[sel_.a].kind) + strfmt("  ·  %d %s", (int)c.meshes[sel_.a].tris.size(), T("triangles", "треугольников"));
        break;
    case K_MODEL:
    case K_MOTION:
        if (sel_.a >= 0 && sel_.a < (int)c.actors.size()) {
            const ActorPart& a = c.actors[sel_.a];
            s += actor_label(a.kind) + strfmt("  ·  %d %s  ·  %d %s", (int)a.model.bones.size(), T("bones", "костей"), (int)a.model.prims.size(),
                                              T("triangles", "треугольников"));
            int si = sel_.b / 10000, mi = sel_.b % 10000;
            if (sel_.k == K_MOTION && si >= 0 && si < (int)c.motion_sets.size() && mi < (int)c.motion_sets[si].motions.size())
                s += strfmt("  ·  %s %s_%02d  ·  ", T("motion", "движение"), c.motion_sets[si].name.c_str(), mi) +
                     secs(c.motion_sets[si].motions[mi].ticks / 30.0);
        }
        break;
    case K_TEXTURE: s += strfmt("%s %d  ·  %d x %d", T("texture", "текстура"), sel_.a, img_w_, img_h_); break;
    case K_PTEX: {
        Loaded* L = load(sel_.f);
        const auto* cr = L ? &part_crops(*L, sel_.a) : nullptr;
        if (cr && sel_.b >= 0 && sel_.b < (int)cr->size()) s += (*cr)[sel_.b].file_name() + strfmt("  ·  %d x %d", (*cr)[sel_.b].w(), (*cr)[sel_.b].h());
        else if (L) {
            // 15.12.2026 (S141): the grid is Library's one row of a model, a mesh, a room - what it is first, as their own pages said
            if (sel_.a >= 0 && sel_.a < 10000 && sel_.a < (int)c.actors.size()) {
                const ActorPart& a = c.actors[sel_.a];
                s += actor_label(a.kind) + strfmt("  ·  %d %s  ·  %d %s  ·  ", (int)a.model.bones.size(), T("bones", "костей"),
                                                  (int)a.model.prims.size(), T("triangles", "треугольников"));
            } else if (sel_.a >= 10000 && sel_.a - 10000 < (int)c.meshes.size()) {
                const MeshPart& m = c.meshes[sel_.a - 10000];
                s += mesh_label(m.kind) + strfmt("  ·  %d %s  ·  ", (int)m.tris.size(), T("triangles", "треугольников"));
            }
            s += strfmt(T("textures: %d", "текстур: %d"), (int)owned_crops(*L, sel_.f, sel_.a).size());
        }
        break;
    }
    case K_IMAGE: s += strfmt("%d x %d", img_w_, img_h_); break;
    case K_UPLOAD: case K_VRAM: s += strfmt("%s  ·  %d x %d", T("video memory", "видеопамять"), img_w_, img_h_); break;
    case K_SAMPLE: s += strfmt("%s %03d  ·  ", T("sound", "звук"), sel_.b) + secs((double)pcm_.size() / pcm_rate_) + strfmt("  ·  %d %s", pcm_rate_, T("Hz", "Гц")); break;
    case K_SONG: s += strfmt("%s %02d  ·  ", T("song", "мелодия"), sel_.a) + secs((double)(pcm_.size() / std::max(1, pcm_ch_)) / pcm_rate_); break;
    case K_XA:
        if (sel_.a >= 0 && sel_.a < (int)c.xa.size())
            s += strfmt("%s %02d  ·  ", T("channel", "канал"), c.xa[sel_.a].chan) + secs((double)(pcm_.size() / std::max(1, pcm_ch_)) / pcm_rate_) +
                 strfmt("  ·  %d %s", pcm_rate_, T("Hz", "Гц"));
        break;
    case K_VIDEO:
        if (!vframes_.empty()) {
            int t = (int)(vframes_.size() / kStrFps);
            s += strfmt("%d x %d  ·  %d:%02d  ·  %d %s", vframes_[0].w, vframes_[0].h, t / 60, t % 60, (int)vframes_.size(), T("frames", "кадров"));
        }
        break;
    case K_COLL: {
        int nf = 0, nw = 0;
        // 01.11.2026 (4.2.13): as edited (the Collision view, ui_coll.cpp)
        Collision ce;
        auto it = cache_.find(c.file);
        const bool ed = it != cache_.end() && it->second->ed.loaded && it->second->ed.coll.size() >= 272 &&
                        parse_collision(it->second->ed.coll, 0, 0, (uint32_t)it->second->ed.coll.size(), ce);
        const Collision& cc = ed ? ce : c.room.coll;
        for (int i = 0; i < 17 && cc.floors.size() == 17; i++) { nf += (int)cc.floors[i].size(); nw += (int)cc.walls[i].size(); }
        s += strfmt("%s  ·  %s: %d, %s: %d", T("Collision", "Коллизия"), T("floors", "полов"), nf, T("walls", "стен"), nw);
        break;
    }
    case K_CAMS: {   // 01.11.2026 (batch1, review: it counted records, the panel cameras): the cameras by number, and their zones
        std::set<int> nums;
        for (const CameraRec& r : c.room.cameras) nums.insert(r.raw[2]);
        s += strfmt(T("Cameras (%d)  ·  zones: %d", "Камеры (%d)  ·  зон: %d"), (int)nums.size(), (int)c.room.cameras.size());
        break;
    }
    case K_TRIGS: {   // (4.2.13) as edited
        auto it = cache_.find(c.file);
        const bool ed = it != cache_.end() && it->second->ed.loaded;
        s += strfmt("%s  ·  %s: %d", T("Footsteps", "Звук шагов"), T("zones", "зон"), ed ? (int)(it->second->ed.steps.size() / 20) : (int)c.room.triggers.size());
        break;
    }
    case K_CCOLL: {   // 08.11.2026 (S22g): as edited
        auto it = cache_.find(c.file);
        const bool ed = it != cache_.end() && it->second->ed.loaded;
        s += "Camera collision";
        if (ed) s += strfmt("  ·  faces: %d", it->second->ed.ccam.nfaces());
        break;
    }
    case K_LIGHTS: {   // 09.11.2026 (S32): as edited
        auto it = cache_.find(c.file);
        const bool ed = it != cache_.end() && it->second->ed.loaded;
        s += "Light sources";
        if (ed) s += strfmt("  ·  %d", (int)it->second->ed.lights.size());
        break;
    }
    case K_ENEMIES: case K_ITEMS: case K_DOORS: case K_ZONES: {
        Loaded* L = load(sel_.f);
        if (!L) break;
        ensure_placement(*L);
        ensure_edit(*L);
        json a = json::array();
        for (auto& e : sel_.k == K_ENEMIES ? L->ed.enemies : sel_.k == K_ITEMS ? L->ed.items : sel_.k == K_DOORS ? L->doors : L->zones)
            if (!e.value("removed", false)) a.push_back(e);
        const char* w = sel_.k == K_ENEMIES ? T("Actors", "Враги") : sel_.k == K_ITEMS ? T("Items", "Предметы")
                        : sel_.k == K_DOORS ? T("Doors", "Двери") : T("Zones", "Зоны");
        s += strfmt("%s (%d)", w, (int)a.size());
        break;
    }
    case K_PIECES: {
        Loaded* L = load(sel_.f);
        int n = 0;
        if (L) {
            ensure_edit(*L);
            for (int i = 0; i < (int)L->ed.pieces.size(); i++)
                n += L->ed.pieces[i].value("placed", false) && L->ed.pieces[i].value("lead", i) == i ? 1 : 0;
        }
        s += strfmt(T("Placed pieces (%d)", "Поставленные куски (%d)"), n);
        break;
    }
    // 08.11.2026 (S17): the program's tables in the header as in the tree
    case K_EXE_TEXTS: s += T("Texts", "Тексты"); break;
    case K_EXE_ITEMS: s += T("Items", "Предметы"); break;
    case K_EXE_DOORS: s += T("Door scenes  ·  doors, stairs, lifts", "Сцены дверей, лестниц и лифтов"); break;
    case K_ROSTER: s += T("Dinosaurs of the stage", "Динозавры этапа"); break;
    case K_CODES: s += T("Codes  ·  keypads and safes", "Коды панелей и сейфов"); break;
    case K_TEXTS: s += strfmt("%s (%d)", T("Texts", "Тексты"), (int)c.room.strings.size()); break;
    case K_SCRIPT: s += strfmt("%s  ·  %s: %d", T("Script", "Скрипт"), T("subroutines", "подпрограмм"), (int)c.room.script_dir.size()); break;
    case K_DISPLAY: if (c.is_room) { s += T("Edit Mesh", "Показ"); break; } s += strfmt("%u %s", f.size, T("bytes", "байт")); break;
    default: s += strfmt("%u %s", f.size, T("bytes", "байт")); break;
    }
    return s;
}


// 08.11.2026 (S22b): --room-drawer <dir> (checks; --select <room> --item room): the room's lights, effects and sounds as the Room tab
// lists them; a click on one's mark in the view of Actors - Script with its line picked; the Script drawer under the view of Actors
// (the view over it, the panel beside both); a click on a line there - Script with that line picked, the drawer open; its top edge
// dragged up 80 px, then a double click there (its own height); Ctrl+J leaves it open (S73: the drawer has no button and no key,
// the check opens and shuts it itself). room_drawer_probe.txt and studio shots in <dir>
void App::rd_probe() {
    const fs::path dir = u8path(rd_probe_);
    const int n = ++rd_probe_n_;
    static const DiscFile* from = nullptr;
    static std::string want_key;
    static float h0 = 0, gx = -1, gy = -1;
    ImGuiIO& io = ImGui::GetIO();
    auto line = [&](const std::string& s) { rd_log_ += s + "\n"; };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "room_drawer_probe.txt").c_str(), "w")) {
            fputs(rd_log_.c_str(), t);
            fclose(t);
        }
        rd_probe_n_ = -1000;
    };
    auto page = [&]() { return sel_.k == K_ENEMIES ? "Actors" : sel_.k == K_SCRIPT ? "Script" : "another"; };
    auto verdict = [](bool b) { return b ? "ok" : "BAD"; };
    auto grip = [&]() {   // the mouse to the middle of the drawer's top edge
        const auto it = grip_at_.find("dgrip");
        gx = it != grip_at_.end() ? it->second[0] : -1;
        gy = it != grip_at_.end() ? it->second[1] : -1;
        if (gx >= 0) io.AddMousePosEvent(gx, gy);
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n == 40) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room) {
            line("no room picked (--select <room> --item room)");
            finish();
            return;
        }
        line(strfmt("room %s, the page %s, the drawer %s", room_label(*from).c_str(), page(), scn_drawer_on_ ? "open" : "shut"));
        for (int k = 5; k <= 6; k++) {
            std::vector<DzRow> rows;
            const bool rd = sl_titles(*L0, k, rows);
            line(strfmt("%s: %d lines%s", k == 5 ? "Lights" : "Effects and sounds", (int)rows.size(), rd ? "" : " (the script does not read: BAD)"));
            for (size_t i = 0; i < rows.size() && i < 8; i++) line("  " + rows[i].key + "  " + rows[i].title);
        }
        snap_path = path_u8(dir / "1_marks.png");
    }
    Loaded* L = n >= 40 && from ? load(from) : nullptr;
    if (!L) return;
    if (n == 50) {   // a light's mark in the view of Actors clicked (else an effect's or a sound's)
        want_key.clear();
        const float w = (float)v3d_.view_w(), h = (float)v3d_.view_h();
        for (int k = 5; k <= 6 && want_key.empty(); k++) {
            std::vector<int> rows;
            if (!sl_rows(*L, k, rows)) continue;
            for (int i : rows) {
                float x, y, z;
                if (!want_key.empty() || !sl_point(L->ed.scn_atoms[i], x, y, z)) continue;
                for (float up : {k == 5 ? 250.0f : 600.0f, 0.0f}) {
                    float sx, sy;
                    RoomHit rh;
                    if (!v3d_.project(x, y - up, z, sx, sy) || sx < 8 || sy < 8 || sx > w - 8 || sy > h - 8) continue;
                    if (!room_hit(*L, 0, sx, sy, rh) || rh.kind != k || rh.idx != i) continue;
                    want_key = rh.key;
                    line(strfmt("a click at (%.0f %.0f) in the view of Actors: %s %s (%s)", sx, sy, k == 5 ? "a light" : "an effect or a sound",
                                rh.key.c_str(), room_title(*L, k, i).c_str()));
                    room_pick(*L, 0, rh);
                    break;
                }
            }
        }
        if (want_key.empty()) line("no mark of a light, an effect or a sound in the view (not checked)");
    }
    if (n == 64 && !want_key.empty()) {
        const bool good = sel_.f == from && sel_.k == K_SCRIPT && L->ed.scn_sel == want_key;
        line(strfmt("  -> the page %s, the line picked %s (want %s): %s", page(), L->ed.scn_sel.c_str(), want_key.c_str(), verdict(good)));
        snap_path = path_u8(dir / "2_line_in_script.png");
    }
    if (n == 70) {   // back to Actors, the drawer open (its own height)
        ui_put(set_.ui, "drawer", "h", 0);
        keep_view_next_ = true;
        select(Sel{from, K_ENEMIES, -1, -1});
        scn_drawer_on_ = true;
    }
    if (n == 86) {
        const float vh = (float)v3d_.view_h();
        const bool good = sel_.k == K_ENEMIES && drawer_h_now_ >= 90 && fabsf(vh - drawer_view_h_) < 1.5f;
        line(strfmt("the drawer under the view of %s: the view %.0f px, the gap 6, the drawer %.0f px (%.0f in all): %s; its third line %s",
                    page(), vh, drawer_h_now_, drawer_view_h_ + 6 + drawer_h_now_, verdict(good), rd_row_key_.empty() ? "none" : rd_row_key_.c_str()));
        snap_path = path_u8(dir / "3_drawer_actors.png");
    }
    if (n == 92 && rd_row_xy_[0] >= 0) io.AddMousePosEvent(rd_row_xy_[0], rd_row_xy_[1]);   // that line clicked
    if (n == 94 && rd_row_xy_[0] >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (n == 96 && rd_row_xy_[0] >= 0) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 112) {
        if (rd_row_key_.empty()) line("no line in the drawer (not checked)");
        else {
            const bool good = sel_.f == from && sel_.k == K_SCRIPT && L->ed.scn_sel == rd_row_key_ && scn_drawer_on_ && drawer_h_now_ > 0;
            line(strfmt("a click on it: the page %s, the line picked %s, the drawer %s: %s", page(), L->ed.scn_sel.c_str(),
                        scn_drawer_on_ ? "open" : "SHUT", verdict(good)));
        }
        snap_path = path_u8(dir / "4_drawer_script.png");
    }
    if (n == 118) {   // its top edge dragged up 80 px
        h0 = drawer_h_now_;
        grip();
    }
    if (gx >= 0 && n == 120) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (gx >= 0 && n >= 121 && n <= 125) io.AddMousePosEvent(gx, gy - 16.0f * (n - 120));
    if (gx >= 0 && n == 127) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 132) {
        line(strfmt("its top edge dragged up 80 px: the drawer %.0f px (was %.0f): %s", drawer_h_now_, h0,
                    verdict(gx >= 0 && fabsf(drawer_h_now_ - h0 - 80) < 1.5f)));
        snap_path = path_u8(dir / "5_drawer_taller.png");
        grip();
    }
    if (gx >= 0 && (n == 136 || n == 140)) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);   // a double click there
    if (gx >= 0 && (n == 137 || n == 141)) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (n == 148) line(strfmt("a double click on it: the drawer %.0f px (its own %.0f): %s", drawer_h_now_, h0, verdict(fabsf(drawer_h_now_ - h0) < 1.5f)));
    if (n == 152) io.AddKeyEvent(ImGuiMod_Ctrl, true);   // Ctrl+J
    if (n == 153) io.AddKeyEvent(ImGuiKey_J, true);
    if (n == 154) io.AddKeyEvent(ImGuiKey_J, false);
    if (n == 155) io.AddKeyEvent(ImGuiMod_Ctrl, false);
    if (n == 164) {   // 16.11.2026 (S73): no key and no button of the drawer now - Ctrl+J leaves it as the check opened it
        line(strfmt("Ctrl+J (the drawer has no key since S73): the drawer %s: %s", scn_drawer_on_ ? "still open" : "SHUT",
                    verdict(scn_drawer_on_ && drawer_h_now_ > 0)));
        snap_path = path_u8(dir / "6_ctrl_j_nothing.png");
        scn_drawer_on_ = false;   // the check shuts it itself
    }
    if (n == 172) finish();
}

}  // namespace dc
