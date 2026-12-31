// 09.11.2026 (S24, D9 "the My mod panel - yes"; the critic of 08.11: "the package and the list of what the mod changes (rooms,
// tables, texts, files), Show and Revert at each row, Save, Test in game, Build .zip... next to it; now only the * in the tree and
// the steps in History show it"): the My mod window. Its rows - mymod.h (a look on a thread of its own, about every 3 s while the
// window is open and at once after a save, a build, Replace or Revert); Show picks the thing in the studio, Revert... puts its
// files into the Recycle Bin (after a box that names them) and makes the studio's state the game's again, then builds the mod
// when the game takes the change from the build.
#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "export.h"
#include "ui.h"

namespace dc {

namespace {

std::string lower_s(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

// the text cut to w pixels ("..." at its end)
std::string fit(const std::string& s, float w) {
    if (w <= 0) return std::string();
    if (ImGui::CalcTextSize(s.c_str()).x <= w) return s;
    std::string t = s;
    while (!t.empty() && ImGui::CalcTextSize((t + "...").c_str()).x > w) t.pop_back();
    return t.empty() ? std::string() : t + "...";
}

// the part of a room editor a row is (revert_edit's what; -1 none)
int edit_part(const MmRow& r) {
    // 09.11.2026 (S32): the lamps' row is part 11, their editor's 8. 10.12.2026 (S118): the edits of Edit Mesh (13) - no editor's
    // part (mm_revert reads the room again)
    if (r.kind == MMK_PART) return r.a == 11 ? 8 : r.a == 12 ? 9 : r.a == 13 ? -1 : r.a;
    if (r.kind == MMK_CCOLL) return 7;
    return -1;
}

}  // namespace

void App::mymod_stop() {
    if (!mm_job_) return;
    mm_cancel_ = true;
    if (mm_job_->joinable()) mm_job_->join();
    mm_job_.reset();
    mm_done_.reset();
    mm_check_out_.reset();
    mm_running_ = false;
    mm_cancel_ = false;
}

// once a frame: the look's result taken; another look while the window is open (every ~3 s; at once when mm_want_)
void App::mymod_tick() {
    if (mm_job_ && !mm_running_) {
        mm_job_->join();
        mm_job_.reset();
        if (mm_done_ && !set_.mods.empty() && mm_done_->root == work_root()) {
            mm_done_->under.clear();   // the window's counts, once per look (an HD pack: thousands of rows)
            for (auto& r : mm_done_->rows) {
                std::string k = strfmt("%d", r.group);
                for (auto& p : r.path) mm_done_->under[k += "|" + p]++;
            }
            mm_ = mm_done_;
            if (!(mm_check_ && mm_check_->key == 0)) mm_check_ = mm_check_out_;   // a build's check came meanwhile: it is newer
            mm_looks_++;
        }
        mm_done_.reset();
        mm_check_out_.reset();
    }
    const bool want = show_packs_ || (!mm_probe_.empty() && mm_probe_step_ < 100);
    if (!want || mm_job_ || job_ || !disc_.is_open() || set_.mods.empty() || !lib_.ready.load()) return;
    if (mm_ && mm_->root != work_root()) mm_want_ = true;   // another mod picked: at once
    const double t = ImGui::GetTime();
    if (!mm_want_ && t - mm_t_ < 3.0) return;
    mm_want_ = false;
    mm_t_ = t;
    MmIn in;
    in.root = work_root();
    in.source = source_root();
    in.last = mm_ && mm_->root == in.root ? mm_ : nullptr;
    in.check = mm_check_;
    std::error_code ec;
    if (fs::is_directory(in.root / "collision", ec)) in.manifest = ccam_base().manifest;   // the rooms camera collision files are for
    mm_running_ = true;
    mm_stage_ = 0;
    mm_job_ = std::make_unique<std::thread>([this, in] {
        std::shared_ptr<const MmCheck> chk;
        std::shared_ptr<MmLook> r = mm_look(disc_, lib_, in, chk, &mm_cancel_, &mm_stage_);
        mm_done_ = r;
        mm_check_out_ = chk;
        mm_running_ = false;
    });
}

// a build ended: its check of the folder is My mod's too (the same files, no second check)
void App::mymod_after_job() {
    find_stale_ = true;   // 09.11.2026 (S25): Find in game reads the rooms again (when it is used)
    if (!log_.cancel && !set_.mods.empty() && !chk_.root.empty() && chk_.root == work_root()) {
        auto c = std::make_shared<MmCheck>();
        c->root = chk_.root;
        c->game = chk_.game_paths;
        c->tex = chk_.tex_paths;
        c->pic = chk_.pic_paths;
        mm_check_ = c;   // key 0: the next look stamps it
    }
    mm_want_ = true;
}

// ---------------------------------------------------------------- Show: the thing picked in the studio
void App::mm_show(const MmRow& r) {
    if (r.kind == MMK_UI) {   // 15.12.2026 (S140): the element on the Interface's page (Library)
        room_tab_ = false;
        pick_folder(iface_page_of(r.id));   // (S150) an icon: the icons' page
        return;
    }
    if (r.kind == MMK_UI_COLORS) {   // (S187d) the page with the list of the colors
        room_tab_ = false;
        pick_folder(kPageIfaceMap);
        return;
    }
    if (!r.f) return;
    const DiscFile* f = r.f;
    auto in_room = [&](Kind k, int a) {
        room_tab_ = true;
        room_tab_f_ = f;
        if (sel_.f == f) keep_view_next_ = true;   // the same room: the camera stays where it looks
        select(Sel{f, k, a, -1});
    };
    auto in_library = [&](const Sel& s) {
        room_tab_ = false;
        open_req_ = f;
        select(s);
    };
    switch (r.kind) {
    case MMK_PART: {
        static const Kind k_of[7] = {K_TEXTS, K_ENEMIES, K_ITEMS, K_SCRIPT, K_CAMS, K_COLL, K_TRIGS};
        in_room(r.a == 11 ? K_LIGHTS : r.a == 12 ? K_PIECES : r.a == 13 ? K_DISPLAY : r.a >= 0 && r.a < 7 ? k_of[r.a] : K_ENEMIES, -1);
        break;
    }
    case MMK_OLD: in_room(r.a == 8 ? K_DOORS : r.a == 9 ? K_ZONES : K_SCRIPT, -1); break;
    case MMK_CCOLL: in_room(K_CCOLL, -1); break;
    case MMK_SCENE: room_open(f); break;
    case MMK_ROOM_MODEL: {
        Loaded* L = load(f);
        int mi = -1;
        if (L)
            for (size_t i = 0; i < L->c.meshes.size() && mi < 0; i++)
                if (L->c.meshes[i].kind == "room") mi = (int)i;
        if (mi >= 0) in_room(K_PTEX, 10000 + mi);   // 15.12.2026 (S141): the room's model is its Textures' page (Room body went)
        else room_open(f);
        break;
    }
    case MMK_MODEL: in_library(Sel{f, r.b == 0 ? K_MODEL : K_MESH, r.a, -1}); break;
    case MMK_FACE: faces_show(r.id, r.b); break;   // (S191) the contours of a face; (S192) their page
    case MMK_TEX: {   // its window in its part (a room: the body first, then the other meshes and the models)
        Loaded* L = load(f);
        Sel s = first_content(*f);
        if (L) {
            std::vector<int> parts;
            if (r.a >= 0) parts.push_back(r.a);
            else {
                for (int pass = 0; pass < 2; pass++)
                    for (size_t i = 0; i < L->c.meshes.size(); i++)
                        if ((L->c.meshes[i].kind == "room") == (pass == 0)) parts.push_back(10000 + (int)i);
                for (size_t i = 0; i < L->c.actors.size(); i++) parts.push_back((int)i);
            }
            const std::string want = lower_s(r.id);
            bool hit = false;
            for (size_t q = 0; q < parts.size() && !hit; q++) {
                const auto& cr = part_crops(*L, parts[q]);
                for (size_t c = 0; c < cr.size() && !hit; c++)
                    if (lower_s(cr[c].file_name()) == want) {
                        s = Sel{f, K_PTEX, parts[q], (int)c};
                        hit = true;
                    }
            }
            if (!hit && !parts.empty()) s = Sel{f, K_PTEX, parts[0], -1};   // the part's textures
        }
        if (L && L->c.is_room && s.k == K_PTEX && s.a >= 10000) {   // a room's textures: in the Room tab
            room_tab_ = true;
            room_tab_f_ = f;
            select(s);
        } else in_library(s);
        break;
    }
    case MMK_PIC: {
        Loaded* L = load(f);
        int ii = -1;
        if (L)
            for (size_t i = 0; i < L->c.images.size() && ii < 0; i++)
                if (lower_s(L->c.images[i].name) == lower_s(r.id)) ii = (int)i;
        texlib_show(f, ii >= 0 ? ii : 0);   // 15.12.2026 (S147): the items' and the screens' pictures are in All textures only
        break;
    }
    case MMK_SAMPLE: in_library(Sel{f, K_SAMPLE, r.a, r.b}); break;
    case MMK_SONG: in_library(Sel{f, K_SONG, r.a, -1}); break;
    case MMK_XA: {   // a - the channel; the selection - its place in the file's list
        Loaded* L = load(f);
        int xi = -1;
        if (L)
            for (size_t i = 0; i < L->c.xa.size() && xi < 0; i++)
                if (L->c.xa[i].chan == r.a) xi = (int)i;
        in_library(xi >= 0 ? Sel{f, K_XA, xi, -1} : first_content(*f));
        break;
    }
    case MMK_MOVIE: in_library(Sel{f, K_VIDEO, -1, -1}); break;
    case MMK_TABLE: {
        const Kind k = r.id == "items" ? K_EXE_ITEMS : r.id == "door_scenes" ? K_EXE_DOORS : r.id == "codes" ? K_CODES : K_ROSTER;
        in_library(Sel{f, k, -1, -1});
        break;
    }
    case MMK_EXE_TEXTS:   // 16.12.2026 (S149): no page Program texts - All texts, the changed ones (the program's among them)
        room_tab_ = false;
        texts_find("");
        tx_changed_only_ = true;
        break;
    default:   // a whole file, your own file under the build: the file
        if (f->cat != "rooms") room_tab_ = false;
        room_open(f);
        break;
    }
}

// ---------------------------------------------------------------- Revert: the files into the Recycle Bin, the game's own again
bool App::mm_revert(const MmRow& r, std::string& msg) {
    const fs::path root = work_root();
    int away = 0;
    std::string err;
    if (r.kind == MMK_MODEL || r.kind == MMK_ROOM_MODEL) {   // every model the game could take there and the files they name
        int extra = 0;
        away = rep_drop_models(r.dir, r.id, fs::path(), extra, err);
        away += extra;
    } else
        for (const fs::path& p : r.files) {
            if (rep_bin(p)) away++;
            else { err = "cannot put away " + path_u8(p); break; }
        }
    // the studio's state as the game's: the room's editor (its part), the table, the texts
    const int what = edit_part(r);
    if (what >= 0 && r.f) {
        auto it = cache_.find(r.f);
        if (it != cache_.end() && it->second && it->second->ed.loaded) revert_edit(*it->second, what, false);
    }
    // 10.12.2026 (S118): a public studio's edits of the room gone (rooms\<room>\edit_mesh.json) - Edit Mesh holds the room as the
    // game lays it (Undo brings the edits back, Save writes them again); its view reads the room again by itself (room_bake_key).
    // His studio's Edit Mesh is RoomBake's - the file never was under it
    if (r.kind == MMK_PART && r.a == 13 && r.f && away > 0 && bakes_in_mod()) {
        auto it = cache_.find(r.f);
        if (it != cache_.end() && it->second && it->second->ed.loaded && it->second->ed.disp_on) {
            RoomEdit& E = it->second->ed;
            json f;
            E.disp = room_bake_doc(room_st(r.f->stem), f) && f.is_object() ? bake_doc_of_file(f) : bake_doc_new();
            E.disp_saved = E.disp;
            E.hist_next = "Mesh edits as in the game";
        }
    }
    if (r.kind == MMK_TABLE) tab_reverted(r.id, away > 0);
    if (r.kind == MMK_EXE_TEXTS || (r.kind == MMK_PART && r.a == 0)) texts_fresh();
    // 15.12.2026 (S146, the audit's O2): a texture, an Interface picture - out of textures\index.txt by the studio itself, no Rebuild
    const bool tex = (r.kind == MMK_TEX || r.kind == MMK_UI || r.kind == MMK_FACE) && away > 0;
    const bool build = r.build && away > 0 && !tex;
    rep_after(build, tex);
    mm_want_ = true;
    msg = err.empty() ? strfmt("Reverted: %d file(s) into the Recycle Bin, the game's own %s again", away, lower_s(r.label).c_str())
                      : "Revert: " + err;
    if (build || tex) {
        status_ = msg + (tex ? ". Taking it out of textures\\index.txt" : ". The mod is being built");
        rep_note_ = msg;
    } else status_ = msg;
    if (!mm_probe_.empty()) mm_log_ += "  " + msg + "\n";
    return err.empty();
}

// ---------------------------------------------------------------- the rows (22.12.2026, S187: the right half of the window Mods,
// ui_packs.cpp win_mods, under the package's card; it was a window of its own, My mod)
void App::mm_changes() {
    const ImGuiStyle& st = ImGui::GetStyle();
    const fs::path root = work_root();
    // ---- what is not saved yet
    std::string names;
    const int n = unsaved_all(&names);
    if (n) ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.3f, 1), "%s", fit("Not saved yet: " + names, ImGui::GetContentRegionAvail().x).c_str());
    if (!mm_msg_.empty()) ImGui::TextDisabled("%s", fit(mm_msg_, ImGui::GetContentRegionAvail().x).c_str());
    const bool here = mm_ && mm_->root == root;
    if (!lib_.ready.load()) ImGui::TextDisabled("%s", "The catalog of models is still being made");
    else if (mm_running_ && mm_stage_.load() == 2)   // the check (pictures, whole files) may take a while; the walk alone does not
        ImGui::TextDisabled("%s", "Looking at the mod: which pictures and files are not the game's own...");
    else if (!here) ImGui::TextDisabled("%s", "Looking at the mod...");
    else if (job_) ImGui::TextDisabled("%s", "After the build: looked at again");
    else ImGui::TextDisabled("What it changes: %d", (int)mm_->rows.size());
    // ---- the rows by group; in a group by its lines (a room, a texture's owner, a file of the game)
    ImGui::BeginChild("##mmrows", ImVec2(0, 0), ImGuiChildFlags_None);
    if (here && mm_->rows.empty()) ImGui::TextDisabled("%s", "Nothing changed yet: what you save goes here");
    if (here) {
        const std::vector<MmRow>& rows = mm_->rows;
        const float bw = ImGui::CalcTextSize("Open").x + ImGui::CalcTextSize("Remove...").x + st.FramePadding.x * 4 + st.ItemSpacing.x * 2;
        for (int g = 0; g < MMG_COUNT; g++) {
            int cnt = 0;
            for (auto& r : rows) cnt += r.group == g;
            if (!cnt) continue;
            ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            const bool gopen = ImGui::CollapsingHeader(strfmt("%s (%d)###mmg%d", mm_group_name(g), cnt, g).c_str());
            if (!gopen) continue;
            std::vector<std::string> stack;
            std::vector<bool> open;
            auto pop_to = [&](size_t k) {
                while (stack.size() > k) {
                    if (open.back()) ImGui::TreePop();
                    stack.pop_back();
                    open.pop_back();
                }
            };
            for (size_t i = 0; i < rows.size(); i++) {
                const MmRow& r = rows[i];
                if (r.group != g) continue;
                size_t k = 0;
                while (k < stack.size() && k < r.path.size() && stack[k] == r.path[k]) k++;
                pop_to(k);
                std::string key = strfmt("%d", g);
                for (size_t q = 0; q < k; q++) key += "|" + r.path[q];
                for (size_t q = k; q < r.path.size(); q++) {
                    const bool parent = open.empty() || open.back();
                    key += "|" + r.path[q];
                    bool o = false;
                    if (parent) {
                        auto u = mm_->under.find(key);   // the rows under this line
                        const int in = u == mm_->under.end() ? 0 : u->second;
                        std::string lbl = q == 0 && g == MMG_ROOMS ? room_label(r.path[q]) : r.path[q];
                        lbl += strfmt(" (%d)###mmn%d_%s", in, g, r.path[q].c_str());
                        ImGui::SetNextItemOpen(in <= 40, ImGuiCond_Once);   // a long list (an HD pack's textures) starts closed
                        o = ImGui::TreeNodeEx(lbl.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth);
                    }
                    stack.push_back(r.path[q]);
                    open.push_back(parent && o);
                }
                if (!(open.empty() || open.back())) continue;
                ImGui::PushID((int)i);
                ImGui::AlignTextToFramePadding();
                ImGui::Bullet();
                ImGui::SameLine();
                const float x0 = ImGui::GetCursorPosX(), right = ImGui::GetWindowContentRegionMax().x - bw;
                const std::string lab = fit(r.label, right - x0);
                ImGui::TextUnformatted(lab.c_str());
                if (ImGui::IsItemHovered() && lab != r.label) ImGui::SetTooltip("%s", r.label.c_str());
                if (!r.hint.empty()) {
                    ImGui::SameLine();
                    const std::string h = fit(r.hint, right - ImGui::GetCursorPosX() - st.ItemSpacing.x);
                    if (!h.empty()) {
                        ImGui::TextDisabled("%s", h.c_str());
                        if (ImGui::IsItemHovered() && h != r.hint) ImGui::SetTooltip("%s", r.hint.c_str());
                    }
                }
                ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right + st.ItemSpacing.x));
                if (ImGui::SmallButton("Open###mmshow")) mm_show(r);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Pick it in the studio");
                ImGui::SameLine();
                ImGui::BeginDisabled(job_ != nullptr);
                if (ImGui::SmallButton("Remove...")) {   // (S187) was Revert...: Revert is the header's, back to the saved
                    mm_ask_row_ = r;
                    mm_ask_open_ = true;
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", job_ ? "After the job that runs now" : "Out of the mod: its files into the Recycle Bin, the game's own again");
                ImGui::PopID();
            }
            pop_to(0);
        }
    }
    ImGui::EndChild();
    // ---- Remove...: what goes, then it goes
    if (mm_ask_open_) {
        ImGui::OpenPopup("Remove from the mod?###mmrevert");
        mm_ask_open_ = false;
    }
    if (ImGui::BeginPopupModal("Remove from the mod?###mmrevert", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const MmRow& r = mm_ask_row_;
        std::string what = r.label;
        if (!r.path.empty()) what = (r.group == MMG_ROOMS ? room_label(r.path[0]) : r.path[0]) + ": " + what;
        ImGui::TextUnformatted(("The game's own again: " + what).c_str());
        ImGui::TextDisabled("%s", "Into the Recycle Bin:");
        // 30.11.2026 (S94, the player: "windows with lists must stretch... so the whole list shows"): every file (were the first
        // 12), in a list as wide as its longest path (at most most of the screen), 12 rows tall at first; its bottom edge drags it
        // taller or lower
        std::vector<std::string> mf_rels;
        float mf_fw = 0;
        for (const fs::path& pf : r.files) {
            std::string rel = path_u8(pf.lexically_relative(root));
            if (rel.empty() || rel == ".") rel = path_u8(pf);
            mf_fw = std::max(mf_fw, ImGui::CalcTextSize(rel.c_str()).x);
            mf_rels.push_back(rel);
        }
        if (!mf_rels.empty()) {
            const float mf_row = ImGui::GetTextLineHeightWithSpacing();
            const float mf_w = std::max(240.0f, std::min(mf_fw + ImGui::GetTreeNodeToLabelSpacing() + st.WindowPadding.x * 2 + st.ScrollbarSize + 2,
                                                         ImGui::GetMainViewport()->WorkSize.x * 0.8f));
            const float mf_h = list_h("mmfiles", rows_h((int)mf_rels.size(), mf_row), rows_h(12, mf_row));
            const ImVec2 mf0 = ImGui::GetCursorScreenPos();
            if (ImGui::BeginChild("##mmfiles", ImVec2(mf_w, mf_h), ImGuiChildFlags_Borders)) {
                ImGuiListClipper clip;
                clip.Begin((int)mf_rels.size());
                while (clip.Step())
                    for (int j = clip.DisplayStart; j < clip.DisplayEnd; j++) ImGui::BulletText("%s", mf_rels[(size_t)j].c_str());
            }
            ImGui::EndChild();
            list_grip("mmfiles", mf0.x, mf0.y + mf_h, mf_w, mf_h);
        }
        if (r.kind == MMK_MODEL || r.kind == MMK_ROOM_MODEL) ImGui::TextDisabled("%s", "and the files only they name (a material, pictures, a .bin)");
        const int part = edit_part(r);
        if (part >= 0 && r.f) {
            auto it = cache_.find(r.f);
            const RoomEdit* E = it != cache_.end() && it->second && it->second->ed.loaded ? &it->second->ed : nullptr;
            const bool dirty = E && (part == 0 ? E->dirty_texts : part == 1 ? E->dirty_enemies : part == 2 ? E->dirty_items : part == 3 ? E->dirty_script
                                   : part == 4 ? E->dirty_cams : part == 5 ? E->dirty_coll : part == 6 ? E->dirty_steps
                                   : part == 8 ? E->dirty_lights : part == 9 ? E->dirty_polys : E->dirty_ccam);
            if (dirty) ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.3f, 1), "%s", "Its changes not saved yet go too");
        }
        if (r.kind == MMK_TEX || r.kind == MMK_UI || r.kind == MMK_FACE) ImGui::TextDisabled("%s", "Then the studio takes it out of textures\\index.txt (no Rebuild)");
        else if (r.build) ImGui::TextDisabled("%s", "Then the mod is built");
        ImGui::Spacing();
        if (primary_button("Remove###mmrv", job_ == nullptr)) {
            mm_revert(r, mm_msg_);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel###mmcancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        keep_on_screen();   // 30.11.2026 (S94): its list of files dragged taller - the window still on the screen
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------- --mymod-probe <dir> (checks)
// With --mods <a temporary folder>: changes made in it by hand (a room's texts, the codes, a song, a model, a changed texture and
// one with the game's pixels, a whole file changed and one the same as the disc's, a camera collision), the window looked at
// (the rows there and not there), Show of each row (what the studio picks), Revert... of the song and of the texts (the files in
// <dir>\bin, the build after the texts, the rows gone). mymod_probe.txt and studio shots in <dir>
void App::mymod_probe() {
    if (mm_probe_step_ >= 100) return;
    if (mm_probe_wait_ > 0) { mm_probe_wait_--; return; }
    const fs::path dir = u8path(mm_probe_);
    std::error_code ec;
    auto log = [&](const std::string& s) { mm_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) mm_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", mm_probe_fail_ ? "RESULT FAIL" : "RESULT OK", mm_probe_fail_));
        write_text(dir / "mymod_probe.txt", mm_log_);
        mm_probe_step_ = 100;
    };
    auto find_row = [&](int kind, const std::string& label_has, const DiscFile* f) -> const MmRow* {
        if (!mm_) return nullptr;
        for (auto& r : mm_->rows)
            if (r.kind == kind && (!f || r.f == f) && (label_has.empty() || r.label.find(label_has) != std::string::npos)) return &r;
        return nullptr;
    };
    auto looked = [&] { return mm_looks_ > mm_probe_looks_ && !mm_job_ && !job_; };
    static bool mp_ui = false;   // (S140) the Interface picture written
    switch (mm_probe_step_) {
    case 0: {   // the changes, by hand
        if (!lib_.ready.load() || job_ || set_.mods.empty()) return;
        const fs::path root = work_root();
        fs::create_directories(root, ec);
        log("mods: " + path_u8(root));
        for (auto& df : disc_.files) {
            const std::string x = upper(path_u8(u8path(df.name).extension()));
            if (!mp_room_ && df.cat == "rooms" && x == ".DAT" && df.stem.rfind("ST1", 0) == 0) {
                Loaded* L = load(&df);
                if (!L || !L->c.is_room) continue;
                int mi = -1;
                for (size_t i = 0; i < L->c.meshes.size() && mi < 0; i++) if (L->c.meshes[i].kind == "room") mi = (int)i;
                if (mi < 0 || part_crops(*L, 10000 + mi).size() < 2) continue;
                mp_room_ = &df;
                mp_part_ = 10000 + mi;
            }
            if (!mp_song_ && df.cat == "sound\\bgm" && x == ".DAT" && !df.stream) mp_song_ = &df;
            // whole files: two small ones of two kinds (not rooms, not music: their rows are others)
            if (!df.stream && df.size >= 64 && df.size <= 600000 && x == ".DAT" && !df.cat.empty() && df.cat != "rooms" && df.cat != "sound\\bgm") {
                if (!mp_same_) mp_same_ = &df;
                else if (!mp_other_ && df.cat != mp_same_->cat) mp_other_ = &df;
            }
        }
        log(strfmt("found: room %s, song %s, the disc's copy %s, changed %s", mp_room_ ? mp_room_->name.c_str() : "-", mp_song_ ? mp_song_->name.c_str() : "-",
                   mp_same_ ? (mp_same_->cat + "\\" + mp_same_->name).c_str() : "-", mp_other_ ? (mp_other_->cat + "\\" + mp_other_->name).c_str() : "-"));
        check(mp_room_ && mp_song_ && mp_same_ && mp_other_, "a room with textures, a song file, two small files of the disc");
        if (!mp_room_ || !mp_song_ || !mp_same_ || !mp_other_) { finish(); return; }
        const std::string stem = mp_room_->stem;
        // a room's texts
        const json tj = {{"format", "dc-texts-1"}, {"room", stem}, {"texts", json::array({{{"index", 0}, {"text", "My mod probe"}}})}};
        write_text(root / "rooms" / u8path(stem) / "texts.json", tj.dump(1));
        // the codes, as in the game (the build changes nothing with them)
        json codes = json::array();
        if (TabState* t = tab_get("codes"))
            if (!t->game.empty()) codes.push_back({{"index", 0}, {"digits", t->game[0].value("digits", "")}});
        fs::create_directories(root / "other", ec);
        write_text(root / "other" / "codes.json", json({{"format", "dc-codes-1"}, {"codes", codes}}).dump(1));
        // a song: 1 s of 440 Hz
        std::vector<int16_t> pcm(44100 * 2);
        for (size_t i = 0; i < pcm.size(); i++) pcm[i] = (int16_t)(6000 * std::sin((i / 2) * 2 * 3.14159265 * 440 / 44100));
        const fs::path song = root / "sound" / "bgm" / u8path(mp_song_->stem) / "song_0.wav";
        fs::create_directories(song.parent_path(), ec);
        write_wav(song, pcm.data(), pcm.size() / 2, 2, 44100);
        // a model: an OBJ triangle for the first character of the catalog
        mp_actor_ = lib_.actor("regina") ? "regina" : (!lib_.actors.empty() ? lib_.actors[0].id : std::string());
        if (!mp_actor_.empty()) {
            const fs::path md = root / "characters" / u8path(mp_actor_);
            fs::create_directories(md, ec);
            write_text(md / u8path(mp_actor_ + ".obj"), "o tri\nv 0 0 0\nv 100 0 0\nv 0 100 0\nf 1 2 3\n");
        }
        // two textures of the room's body: one with other pixels, one with the game's
        {
            Loaded* L = load(mp_room_);
            const auto& cr = part_crops(*L, mp_part_);
            const fs::path td = root / u8path(tex_dir(mp_room_, mp_part_));
            fs::create_directories(td, ec);
            TexCrop a = cr[0];
            for (auto& p : a.rgba) p = 0xFF000000u | (~p & 0x00FFFFFFu);
            write_png(td / u8path(cr[0].file_name()), a.w(), a.h(), a.rgba.data());
            write_png(td / u8path(cr[1].file_name()), cr[1].w(), cr[1].h(), cr[1].rgba.data());
            mp_tex_changed_ = cr[0].file_name();
            mp_tex_same_ = cr[1].file_name();
            log("textures in " + path_u8(td.lexically_relative(root)) + ": changed " + mp_tex_changed_ + ", the game's " + mp_tex_same_);
        }
        // a screen picture with other pixels (TITLE.DAT's first)
        if (const DiscFile* tf = disc_.find("TITLE.DAT")) {
            Loaded* L = load(tf);
            if (L && !L->c.images.empty()) {
                ImagePart im = L->c.images[0];
                for (auto& p : im.rgba) p = 0xFF000000u | (~p & 0x00FFFFFFu);
                const fs::path pd = root / "screens" / u8path(tf->stem);
                fs::create_directories(pd, ec);
                write_png(pd / u8path(im.name + ".png"), im.w, im.h, im.rgba.data());
                mp_pic_ = im.name;
                mp_pic_f_ = tf;
                log("screen picture: screens\\" + tf->stem + "\\" + im.name + ".png");
            }
        }
        {   // 15.12.2026 (S140, the audit 15.12 Sh4): a picture of the Interface's map screen (Tab MAP), of its own pixels and size
            std::vector<uint32_t> px(64 * 32, 0xFF2080E0u);
            const fs::path ud = root / "textures" / "ui" / "map";
            fs::create_directories(ud, ec);
            mp_ui = write_png(ud / "frame_tab_map.png", 64, 32, px.data());
            log("interface picture: textures\\ui\\map\\frame_tab_map.png");
        }
        // whole files: one the same as the disc's, one with a byte changed
        {
            Bytes b;
            disc_.read_file(*mp_same_, b);
            fs::create_directories(root / u8path(mp_same_->cat), ec);
            write_file(root / u8path(mp_same_->cat) / u8path(mp_same_->name), b.data(), b.size());
            Bytes c;
            disc_.read_file(*mp_other_, c);
            if (!c.empty()) c[c.size() / 2] ^= 0x5A;
            fs::create_directories(root / u8path(mp_other_->cat), ec);
            write_file(root / u8path(mp_other_->cat) / u8path(mp_other_->name), c.data(), c.size());
            log("whole files: " + mp_same_->cat + "\\" + mp_same_->name + " (the disc's), " + mp_other_->cat + "\\" + mp_other_->name + " (changed)");
        }
        // the room's camera collision under its own name
        {
            CcFind cf;
            ccam_find(cf, stem);
            mp_ccoll_ = !cf.names.empty();
            if (mp_ccoll_) {
                fs::create_directories(root / "collision", ec);
                write_text(root / "collision" / u8path(cf.names.back()), "o box\nv 0 0 0\nv 1000 0 0\nv 0 1000 0\nf 1 2 3\n");
                log("camera collision: collision\\" + cf.names.back());
            } else log("camera collision: the room has no name in the room library (not checked)");
        }
        show_packs_ = true;
        mm_want_ = true;
        mm_probe_looks_ = mm_looks_;
        mm_probe_step_ = 1;
        return;
    }
    case 1: {   // the rows
        if (!looked()) return;
        for (auto& r : mm_->rows) {
            std::string p;
            for (auto& x : r.path) p += x + " / ";
            log(strfmt("row: group %d kind %d a %d b %d build %d: %s%s [%s] files %d", r.group, r.kind, r.a, r.b, r.build ? 1 : 0, p.c_str(),
                       r.label.c_str(), r.hint.c_str(), (int)r.files.size()));
        }
        log(strfmt("look: %d files, checked %d, %.0f ms", mm_->files, mm_->checked ? 1 : 0, mm_->ms));
        check(find_row(MMK_PART, "Texts", mp_room_) != nullptr, "the room's texts are a row");
        check(find_row(MMK_TABLE, "Keypad codes", nullptr) != nullptr, "the codes are a row");
        check(find_row(MMK_SONG, "Song 0", mp_song_) != nullptr, "the song is a row");
        check(mp_actor_.empty() || find_row(MMK_MODEL, mp_actor_, nullptr) != nullptr, "the model is a row: characters\\" + mp_actor_);
        check(find_row(MMK_TEX, mp_tex_changed_, mp_room_) != nullptr, "the changed texture is a row (under the room)");
        check(find_row(MMK_TEX, mp_tex_same_, nullptr) == nullptr, "the texture with the game's pixels is not");
        check(find_row(MMK_FILE, mp_other_->name, mp_other_) != nullptr, "the changed whole file is a row");
        check(find_row(MMK_FILE, mp_same_->name, mp_same_) == nullptr, "the copy of the disc's file is not");
        if (mp_ccoll_) check(find_row(MMK_CCOLL, "Camera collision", mp_room_) != nullptr, "the camera collision is a row");
        if (mp_pic_f_) check(find_row(MMK_PIC, mp_pic_, mp_pic_f_) != nullptr, "the changed screen picture is a row");
        if (mp_ui) {   // (S140)
            const MmRow* u = find_row(MMK_UI, "Tab MAP", nullptr);
            check(u && u->group == MMG_TEXTURES && u->id == "frame_tab_map" && u->build,
                  "the Interface picture is a row (Textures, Interface: map screen)" + (u ? ": " + u->label + " [" + u->hint + "]" : std::string()));
        }
        const MmRow* t = find_row(MMK_TEX, mp_tex_changed_, mp_room_);
        check(t && t->group == MMG_ROOMS && t->path.size() == 2 && t->path[1] == "Textures", "the room's texture is under the room, in Textures");
        snap_path = path_u8(dir / "1_mymod.png");
        mm_probe_step_ = 2;
        mm_probe_wait_ = 3;
        return;
    }
    case 2: {   // Show of each row
        struct Want { int kind; std::string has; const DiscFile* f; Kind k; };
        std::vector<Want> ws = {{MMK_PART, "Texts", mp_room_, K_TEXTS}, {MMK_TABLE, "Keypad codes", nullptr, K_CODES},
                                {MMK_SONG, "Song 0", mp_song_, K_SONG}, {MMK_TEX, mp_tex_changed_, mp_room_, K_PTEX},
                                {MMK_FILE, mp_other_->name, mp_other_, K_NONE}};
        if (!mp_actor_.empty()) ws.push_back({MMK_MODEL, mp_actor_, nullptr, K_MODEL});
        if (mp_ccoll_) ws.push_back({MMK_CCOLL, "Camera collision", mp_room_, K_CCOLL});
        // (S147) the changed picture's Show: after this loop (All textures with it picked, not its file's page)
        for (auto& w : ws) {
            const MmRow* r = find_row(w.kind, w.has, w.f);
            if (!r) continue;
            const MmRow row = *r;
            mm_show(row);
            bool ok = sel_.f == row.f && (w.k == K_NONE || sel_.k == w.k);
            std::string more;
            if (w.k == K_SONG || w.k == K_IMAGE) ok = ok && sel_.a == 0;
            if (w.k == K_PTEX) {   // the very window of its picture
                Loaded* L = load(sel_.f);
                const auto* cr = L && sel_.b >= 0 ? &part_crops(*L, sel_.a) : nullptr;
                ok = ok && cr && sel_.b < (int)cr->size() && (*cr)[(size_t)sel_.b].file_name() == mp_tex_changed_ && room_tab_;
            }
            if (w.k == K_TEXTS || w.k == K_CCOLL) ok = ok && room_tab_;
            check(ok, strfmt("Show %s: picked %s kind %d a %d b %d, the Room tab %d", row.label.c_str(), sel_.f ? sel_.f->name.c_str() : "-", (int)sel_.k,
                             sel_.a, sel_.b, room_tab_ ? 1 : 0));
        }
        if (mp_pic_f_)
            if (const MmRow* r = find_row(MMK_PIC, mp_pic_, mp_pic_f_)) {   // (S147) Show: All textures, that picture asked for
                const MmRow row = *r;
                mm_show(row);
                check(!sel_.f && sel_folder_ == kPageTexLib && tl_want_f_ == row.f && tl_want_part_ == 0,
                      "Show " + row.label + ": All textures with it picked (the page " + sel_folder_ + ")");
            }
        if (mp_ui)
            if (const MmRow* r = find_row(MMK_UI, "Tab MAP", nullptr)) {   // (S140) Show: its element on the Interface's page
                const MmRow row = *r;
                mm_show(row);
                check(!sel_.f && iface_pic_picked() == "frame_tab_map", "Show " + row.label + ": the page " + sel_folder_);
            }
        mm_probe_step_ = 3;
        mm_probe_wait_ = 2;
        return;
    }
    case 3: {   // Revert... of the song: no build, the file in the bin, the row gone
        const MmRow* r = find_row(MMK_SONG, "Song 0", mp_song_);
        if (!r) { check(false, "the song's row for Revert"); finish(); return; }
        const MmRow row = *r;
        std::string msg;
        const bool ok = mm_revert(row, msg);
        check(ok, "Revert of the song: " + msg);
        check(!fs::exists(row.files[0], ec) && !job_, "the WAV left the mod, no build");
        mm_probe_looks_ = mm_looks_;
        mm_probe_step_ = 4;
        return;
    }
    case 4: {   // the song's row gone; Revert... of the texts: the build after it
        if (!looked()) return;
        check(find_row(MMK_SONG, "Song 0", mp_song_) == nullptr, "the song's row is gone");
        const MmRow* r = find_row(MMK_PART, "Texts", mp_room_);
        if (!r) { check(false, "the texts' row for Revert"); finish(); return; }
        const MmRow row = *r;
        std::string msg;
        const bool ok = mm_revert(row, msg);
        check(ok, "Revert of the texts: " + msg);
        check(!fs::exists(row.files[0], ec), "texts.json left the mod");
        check(job_ != nullptr, "the mod is being built");
        mm_probe_looks_ = mm_looks_;
        mm_probe_step_ = 5;
        return;
    }
    case 5: {   // after the build: the row gone, the build's check taken
        if (!looked()) return;
        check(find_row(MMK_PART, "Texts", mp_room_) == nullptr, "the texts' row is gone");
        check(find_row(MMK_TEX, mp_tex_changed_, mp_room_) != nullptr, "the other rows stay (the changed texture)");
        check(mm_ && !mm_->checked, "the look took the build's check (no check of its own)");
        int bin = 0;
        for (auto& e : fs::directory_iterator(dir / "bin", ec)) bin += e.is_regular_file(ec);
        check(bin == 2, strfmt("the bin holds the 2 files reverted: %d", bin));
        snap_path = path_u8(dir / "2_reverted.png");
        mm_probe_step_ = 6;
        mm_probe_wait_ = 3;
        return;
    }
    default:
        finish();
        return;
    }
}

}  // namespace dc
