// The mod packages window (10.10.2026, player: "mods as packages: each mod in its own folder, a manager in the studio - on,
// off, order; a zip for itch.io and the like; maximally simple, no extra text"; 22.12.2026 (S187e): "neither build nor install zip is
// needed" - a mod is its folder in mods). The game reads the packages itself
// (dc_mods.c); here: which are on and in what order (mods\load_order.txt), which one the studio works in (Convert all and
// the room editors write there), a new package. A folder put into mods is in the list by itself.
#include "ui.h"

#include <imgui.h>

#include <cstring>   // (S108) _stricmp

#include "i18n.h"
#include "packs.h"

namespace dc {

// 22.12.2026 (S187e): the mods there are now, by their names and the times of mod.json and load_order.txt - a folder put into mods or taken
// out of it by hand changes it
static std::string mods_sig(const fs::path& mods) {
    std::string s;
    std::error_code ec;
    for (auto it = fs::directory_iterator(mods, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code e2;
        const std::string n = path_u8(it->path().filename());
        const bool dir = it->is_directory(e2);
        if (!dir && _stricmp(n.c_str(), "load_order.txt")) continue;
        const auto t = fs::last_write_time(dir ? it->path() / "mod.json" : it->path(), e2);
        if (!e2) s += n + "=" + std::to_string((long long)t.time_since_epoch().count()) + "|";
        else if (dir && pack_folder(it->path())) s += n + "=by hand|";   // (S198) no mod.json, a mod all the same
    }
    return s;
}

fs::path App::work_root() const {
    if (!mode_dir_.empty()) return mode_dir_;   // 13.12.2026 (S124): a game mode worked in (ui_modes.cpp)
    return work_pack();
}

fs::path App::work_pack() const {   // (S182) the package under a game mode worked in: "Back to the game" goes there
    const fs::path m = mods_root();
    if (set_.work.empty()) return m;
    std::error_code ec;
    const fs::path p = m / u8path(set_.work);
    return pack_folder(p) ? p : m;
}

std::string App::work_label() const {
    if (!mode_dir_.empty()) return "mode: " + (mode_.title.empty() ? mode_.id : mode_.title);   // (S124)
    if (set_.work.empty()) return "mods";
    const int i = packs_.find(set_.work);
    return "mods: " + (i >= 0 ? packs_.packs[(size_t)i].name : set_.work);
}

// 07.12.2026 (S108, the player: "the studio should recognize it too, so this pack's display can be turned on in the studio
// itself"): the folders of mods the textures and the 3D view take pictures from, the first that has one wins - the game's layers
// turned over (dc_mods.c, mods_scan.cpp game_layers: the own files of mods under every package, a later package over an earlier
// one): the packages that are on, the later first (so Texture Packs while it is on in Mod packages), then the own files of mods.
// The package worked in first, even when it is off (its pictures are the ones edited, as before S108); mods itself worked in
// stays last, as in the game (a picture Texture Packs has over it - "Replace the N kept" - is the one shown). Looked at again only
// when something changed (the player 07.12: "only when the player changed something"): Mod packages (packs_rescan), an HD import,
// the studio's window taken again (tl_at_ = 0: what Explorer or the game's start did in mods meanwhile), another mods, base or
// work folder (tl_key_)
std::vector<fs::path> App::tex_layers() {
    const std::string key = set_.mods + "\n" + set_.base + "\n" + set_.work + "\n" + path_u8(mode_dir_);
    if (tl_at_ && key == tl_key_) return tex_layers_;
    tl_at_ = 1;
    tl_key_ = key;
    tex_layers_.clear();
    if (set_.mods.empty() && set_.base.empty()) return tex_layers_;
    const fs::path m = mods_root(), w = work_root();
    if (w != m) tex_layers_.push_back(w);
    // 13.12.2026 (S124): the game's layers turned over (packs.cpp mods_layers - in a game mode the mode's: the mode, the packages it
    // uses, the game's own under them)
    const auto ls = mods_layers(m);
    auto same = [](const fs::path& a, const fs::path& b) { return !_wcsicmp(a.lexically_normal().c_str(), b.lexically_normal().c_str()); };
    for (size_t i = ls.size(); i-- > 0;)
        if (same(w, m) || !same(ls[i].first, w)) tex_layers_.push_back(ls[i].first);
    if (ls.empty()) tex_layers_.push_back(m);
    return tex_layers_;
}

void App::packs_rescan() {
    packs_.scan(mods_root());
    packs_sig_ = mods_sig(mods_root());
    packs_look_ = SDL_GetTicks();
    tl_at_ = 0;   // (S108) the views look at the folders of mods again
    door_in_stale();   // 01.11.2026: the rooms the game reads may be others (Test in game's doors)
    // 08.11.2026: the merged rooms are not a package to work in (Merge makes them again)
    if (!set_.work.empty() && (packs_.find(set_.work) < 0 || is_merged_pack(set_.work))) { set_.work.clear(); save_settings(); work_changed(); }
    // 08.11.2026 (review item 24): what of the rooms two or more packages change goes together (only those rooms are read)
    merge_plan_ = disc_.is_open() && !set_.mods.empty() ? merge_plan(disc_, mods_root()) : MergePlan();
}

void App::packs_order_changed() {
    std::string err;
    if (!packs_.save_order(err)) packs_msg_ = err;
    packs_rescan();
    if (merge_plan_.pack && merge_plan_.pack_on) start_merge();   // 08.11.2026: the merged rooms follow the packages that are on
}

// 08.11.2026 (review item 24): a line of the conflicts ("rooms\ST10D.DAT  <  B") whose room the merged package holds, built and on:
// the room file, its mark (rooms\.dcme), its edits, the kinds of other rooms its build brings, its scenes' animations - not the
// room's mesh and pictures (they go by index.txt, not merged)
static bool conflict_merged(const MergePlan& mp, const std::string& line) {
    if (!mp.pack || !mp.pack_on) return false;
    std::string r = upper(line.substr(0, line.find("  ")));
    if (r.compare(0, 6, "ROOMS\\") != 0) return false;
    r = r.substr(6);
    std::string stem;
    if (r.compare(0, 6, ".DCME\\") == 0) {
        r = r.substr(6);
        stem = r.substr(0, r.find('.'));
    } else if (r.find('\\') == std::string::npos) {
        if (r.size() < 5 || r.compare(r.size() - 4, 4, ".DAT") != 0) return false;
        stem = r.substr(0, r.size() - 4);
    } else {
        stem = r.substr(0, r.find('\\'));
        const std::string in = r.substr(stem.size() + 1);
        static const char* const kOurs[] = {"TEXTS.JSON", "ENEMIES.JSON", "ITEMS.JSON", "CAMERAS.JSON", "COLLISION.JSON", "FOOTSTEPS.JSON",
                                            "TRIGGERS.JSON", "SCRIPT.TXT", "SCRIPT.JSON", "DOORS.JSON", "ZONES.JSON"};
        bool ours = in.compare(0, 6, "KINDS\\") == 0 || in.compare(0, 6, "SCENE\\") == 0;
        for (const char* n : kOurs) ours = ours || in == n;
        if (!ours) return false;
    }
    if (stem.empty()) return false;
    for (auto& m : mp.rooms)
        if (m.stem == stem) return m.why_not.empty() && m.fresh;
    return false;
}

// 22.12.2026 (S187, the audit: "the menu Mod, Mod packages and My mod repeat New, Build .zip, Open folder ... one window Mods: the packages,
// what it changes, the build"; the player: "what to merge - I agree with all you propose"): on the left the packages in the game's
// order (on, off, up, down, the one worked in) and what makes a new one; on the right the one worked in - its card, Rebuild,
// its folder, and what it changes in the game, each change with Show and Remove (ui_mymod.cpp mm_changes)
void App::win_mods() {
    if (packs_.mods != mods_root()) packs_rescan();
    else if (SDL_GetTicks() - packs_look_ > 1000) {   // (S187e) a mod put into the folder while the window is open
        packs_look_ = SDL_GetTicks();
        if (mods_sig(mods_root()) != packs_sig_) packs_rescan();
    }
    win_keep("mods", ImVec2(1040, 660));   // 30.11.2026 (S94): the size the player dragged it to
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin("Mods###mods", &show_packs_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::End();
        return;
    }
    win_esc(show_packs_);
    win_kept("mods");
    // 13.12.2026 (S127, GitHub issue 39): the game does not read this mods folder (or packages in it lie too deep) - said first
    if (const ModsRead& mr = mods_read(); mr.st) {
        ImGui::TextColored(ImVec4(0.95f, 0.62f, 0.30f, 1), "%s", mr.line.c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", mr.tip.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Game and folders...")) folders_open();
    }
    const ImGuiStyle& st = ImGui::GetStyle();
    const float fh = ImGui::GetFrameHeight(), row = fh + st.ItemSpacing.y;
    const ImVec4 dim(0.62f, 0.62f, 0.62f, 1);
    const ImVec4 warn(0.95f, 0.62f, 0.30f, 1);
    const ImVec4 gold(1.0f, 0.85f, 0.3f, 1);
    int wi = packs_.find(set_.work);
    // ---------------- the left: the packages
    ImGui::BeginChild("##modsl", ImVec2(std::clamp(ImGui::GetContentRegionAvail().x * 0.42f, 300.0f, 560.0f), 0));
    ImGui::TextColored(dim, "%s", "The game takes every mod that is on. The lower one wins");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s\n%s", path_u8(mods_root()).c_str(), "A mod is a folder here: put one in, and it is in the list, on, below the others");
    // the list: the own files of mods first (always on), then the packages in the game's order
    const float list_h = ImGui::GetContentRegionAvail().y - row * (merge_plan_.rooms.empty() ? 2.0f : 3.0f) - (packs_msg_.empty() ? 0.0f : ImGui::GetTextLineHeightWithSpacing() * 2);
    ImGui::BeginChild("##packs", ImVec2(0, std::max(fh * 4, list_h)), ImGuiChildFlags_Borders);
    if (ImGui::BeginTable("##pt", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("on", ImGuiTableColumnFlags_WidthFixed, fh + 4);
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("files", ImGuiTableColumnFlags_WidthFixed, 44);
        ImGui::TableSetupColumn("order", ImGuiTableColumnFlags_WidthFixed, fh * 2 + 8);
        ImGui::TableSetupColumn("conf", ImGuiTableColumnFlags_WidthFixed, 44);
        // the mods folder itself
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(1);
        if (ImGui::Selectable(T("mods (own files)", "mods (свои файлы)"), set_.work.empty() && !mode_on(), ImGuiSelectableFlags_SpanAllColumns) && !switch_stop(mods_root())) {
            if (mode_on()) { set_.work.clear(); mode_set(fs::path()); }   // 13.12.2026 (S124): out of the game mode
            else if (!set_.work.empty()) { set_.work.clear(); work_changed(); }
            save_settings();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("Files put straight into mods. The packages below go on top of them.",
                                      "Файлы прямо в mods. Пакеты ниже ложатся поверх них."));
        ImGui::TableSetColumnIndex(2);
        ImGui::TextColored(dim, "%d", packs_.own_files);
        int move_from = -1, move_to = -1;
        bool order_dirty = false;                 // applied after the list: a rescan rebuilds packs_.packs
        for (size_t i = 0; i < packs_.packs.size(); i++) {
            ModPack& p = packs_.packs[i];
            if (p.merged && !p.files) continue;   // 08.11.2026: the merged package with no room now - not shown
            ImGui::PushID((int)i);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (p.mode) {   // 13.12.2026 (S124): a game mode - a layer only in its mode (MODES_SPEC 1), never on for the game
                ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.35f, 1), "mode");
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "A game mode: the game reads it only when the mode is chosen in its menu");
            } else if (checkbox("##on", &p.on)) order_dirty = true;
            if (!p.mode && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.on ? T("On", "Включён") : T("Off", "Выключен"));
            ImGui::TableSetColumnIndex(1);
            if (p.mode) {   // (S124) clicked: the studio works in the mode (Mod > Game modes... does the same)
                const fs::path md = mods_root() / u8path(p.dir);
                const bool now = mode_on() && !_wcsicmp(md.lexically_normal().c_str(), mode_dir_.lexically_normal().c_str());
                const std::string ml = p.name + "   (game mode " + (p.mode_title.empty() ? p.dir : p.mode_title) + ")";
                if (ImGui::Selectable(ml.c_str(), now, ImGuiSelectableFlags_AllowOverlap) && !now && !switch_stop(md)) mode_set(md);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Click: work in this game mode - everything you save goes into it");
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(dim, "%d", p.files);
                ImGui::PopID();
                continue;
            }
            if (p.merged) {   // 08.11.2026 (review item 24): made by Merge rooms - always last, not a package to work in
                ImGui::TextColored(p.on ? ImVec4(0.55f, 0.80f, 0.95f, 1) : dim, "%s", T("Merged rooms", "Слитые комнаты"));
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted(T("Made by Merge rooms: the rooms two or more packages change, with the changes of each. Always last.",
                                             "Сделан кнопкой Merge rooms: комнаты, которые меняют два пакета и больше, с правками каждого. Всегда последний."));
                    for (auto& r : merge_plan_.rooms) {
                        if (!r.why_not.empty()) continue;
                        std::string who;
                        for (auto& l : r.layers) who += (who.empty() ? "" : " + ") + l.name;
                        ImGui::TextColored(r.fresh ? dim : warn, "%s: %s%s", r.stem.c_str(), who.c_str(), r.fresh ? "" : T(" - out of date", " - устарела"));
                        for (auto& c : r.clashes) ImGui::TextColored(warn, "    %s %s", T("both:", "у обоих:"), c.c_str());
                    }
                    ImGui::EndTooltip();
                }
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(dim, "%d", p.files);
                ImGui::PopID();
                continue;
            }
            std::string label = p.name;
            if (!p.version.empty()) label += "   " + p.version;
            // 16.12.2026 (S158): the disc its game files were built on (mod.json "made_on") - another version than the open disc: said
            const bool other_disc = !p.made_on.empty() && !disc_.version_id.empty() && p.made_on != disc_.version_id;
            if (other_disc) label += "   [" + p.made_on + "]";
            if (!p.on) ImGui::PushStyleColor(ImGuiCol_Text, dim);
            if (ImGui::Selectable(label.c_str(), set_.work == p.dir && !mode_on(), ImGuiSelectableFlags_AllowOverlap) && !switch_stop(mods_root() / u8path(p.dir))) {
                if (mode_on()) { set_.work = p.dir; mode_set(fs::path()); }   // 13.12.2026 (S124): out of the game mode, into the package
                else if (set_.work != p.dir) { set_.work = p.dir; work_changed(); }   // 01.11.2026: the rooms show that package
                save_settings();
            }
            if (!p.on) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered() && (!p.author.empty() || !p.description.empty() || !p.made_on.empty() || p.by_hand)) {
                ImGui::BeginTooltip();
                if (p.by_hand) ImGui::TextUnformatted("A folder put in by hand, with no mod.json: the game takes it all the same");   // (S198)
                if (!p.author.empty()) ImGui::TextUnformatted(p.author.c_str());
                if (!p.description.empty()) ImGui::TextUnformatted(p.description.c_str());
                if (!p.made_on.empty()) {   // (S158)
                    const std::string nm = p.made_on_name.empty() ? p.made_on : p.made_on_name;
                    ImGui::TextColored(other_disc ? warn : dim, "%s %s", T("Built on:", "Собран на:"), nm.c_str());
                    if (other_disc)
                        ImGui::TextColored(warn, "%s", T("The open disc is another version: Save builds its rooms and game files again on this disc's",
                                                         "Открыт диск другой версии: Save соберёт комнаты и файлы игры пакета заново на файлах этого диска"));
                }
                ImGui::EndTooltip();
            }
            ImGui::TableSetColumnIndex(2);
            ImGui::TextColored(dim, "%d", p.files);
            ImGui::TableSetColumnIndex(3);
            ImGui::BeginDisabled(i == 0);
            if (ImGui::ArrowButton("##up", ImGuiDir_Up)) { move_from = (int)i; move_to = (int)i - 1; }
            ImGui::EndDisabled();
            ImGui::SameLine(0, 4);
            ImGui::BeginDisabled(i + 1 == packs_.packs.size() || packs_.packs[i + 1].merged);   // 08.11.2026: the merged one stays last
            if (ImGui::ArrowButton("##dn", ImGuiDir_Down)) { move_from = (int)i; move_to = (int)i + 1; }
            ImGui::EndDisabled();
            ImGui::TableSetColumnIndex(4);
            const size_t nc = p.wins.size() + p.loses.size();
            if (p.on && nc) {
                size_t nm = 0;   // 08.11.2026 (review item 24): rooms the merged package holds with the changes of both
                for (auto& s : p.wins) nm += conflict_merged(merge_plan_, s);
                for (auto& s : p.loses) nm += conflict_merged(merge_plan_, s);
                if (nm < nc) ImGui::TextColored(warn, "! %d", (int)(nc - nm));
                else ImGui::TextColored(dim, "= %d", (int)nc);
                if (ImGui::IsItemHovered()) {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted(T("The same files as another package. The lower one in the list wins.",
                                             "Те же файлы, что у другого пакета. Берётся у того, кто ниже в списке."));
                    if (nm) ImGui::TextColored(dim, "%s", T("= a room in Merged rooms: the changes of both are there",
                                                            "= комната в Merged rooms: там правки обоих"));
                    // 09.12.2026 (S116, the main session: "one room in two packages that are on: the game takes the later package's bake
                    // whole ... worth showing in the mods manager")
                    bool bakes = false;
                    for (const auto* v : {&p.wins, &p.loses})
                        for (auto& s : *v) bakes = bakes || (s.size() > 5 && !_strnicmp(s.c_str(), "bake", 4) && (s[4] == '\\' || s[4] == '/'));
                    if (bakes)
                        ImGui::TextColored(dim, "%s", T("bake\\...: a room's bake (Save in Edit Mesh, Bake lights). The game takes the lower one's whole, nothing of the other's",
                                                        "bake\\...: бейк комнаты (Save в Edit Mesh, Bake lights). Игра берёт бейк нижнего целиком, от другого ничего"));
                    int k = 0;
                    for (auto& s : p.wins) if (k++ < 12) ImGui::TextColored(dim, "%s%s", conflict_merged(merge_plan_, s) ? "= " : "", s.c_str());
                    for (auto& s : p.loses)
                        if (k++ < 12) {
                            const bool m = conflict_merged(merge_plan_, s);
                            ImGui::TextColored(m ? dim : warn, "%s%s", m ? "= " : "", s.c_str());
                        }
                    if (k > 12) ImGui::TextColored(dim, "... %d", k - 12);
                    ImGui::EndTooltip();
                }
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (move_from >= 0 && move_to >= 0) {
            std::swap(packs_.packs[(size_t)move_from], packs_.packs[(size_t)move_to]);
            order_dirty = true;
        }
        if (order_dirty) packs_order_changed();
    }
    if (packs_.packs.empty()) ImGui::TextColored(dim, "%s", T("No packages yet.", "Пакетов пока нет."));
    ImGui::EndChild();
    // 08.11.2026 (review item 24): rooms that two or more packages that are on change - the game takes the lower one's file whole
    if (!merge_plan_.rooms.empty()) {
        const int can = merge_plan_.mergeable(), stale = merge_plan_.stale(), cant = (int)merge_plan_.rooms.size() - can;
        bool line = false;
        if (stale || (can && !merge_plan_.pack_on)) {
            ImGui::BeginDisabled(job_ != nullptr);
            if (ImGui::Button(strfmt(T("Merge rooms (%d)", "Слить комнаты (%d)"), stale ? stale : can).c_str())) {
                if (merge_plan_.pack && !merge_plan_.pack_on) {   // pressed: the merged package on again
                    for (auto& p : packs_.packs) if (p.merged) p.on = true;
                    std::string err;
                    if (!packs_.save_order(err)) packs_msg_ = err;
                }
                start_merge();
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 34);
                ImGui::TextUnformatted(T("These rooms are changed by two or more packages: the game takes the lower one's file whole, the other "
                                         "one's changes are lost. Merge builds each room with the changes of all of them (texts, enemies, items, "
                                         "cameras, collision, steps, lines of the script) into the package Merged rooms, kept last, and builds it "
                                         "again when the packages change. The same thing changed by two: the lower one's.",
                                         "Эти комнаты меняют два пакета и больше: игра берёт файл нижнего целиком, правки остальных пропадают. "
                                         "Merge собирает каждую комнату с правками всех (тексты, враги, предметы, камеры, коллизия, шаги, строки "
                                         "скрипта) в пакет Merged rooms, он всегда последний и собирается заново, когда пакеты меняются. Одно и то "
                                         "же у двух: берётся нижнего."));
                ImGui::PopTextWrapPos();
                for (auto& r : merge_plan_.rooms) {
                    if (!r.why_not.empty()) continue;
                    std::string who;
                    for (auto& l : r.layers) who += (who.empty() ? "" : " + ") + l.name;
                    ImGui::TextColored(dim, "%s: %s", r.stem.c_str(), who.c_str());
                    for (auto& c : r.clashes) ImGui::TextColored(warn, "    %s %s", T("both:", "у обоих:"), c.c_str());
                }
                ImGui::EndTooltip();
            }
            line = true;
        } else if (can) {
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(dim, T("Rooms merged: %d", "Слито комнат: %d"), can);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Two or more packages change them: Merged rooms has the changes of each.",
                                                                  "Их меняют два пакета и больше: в Merged rooms правки каждого."));
            line = true;
        }
        if (cant) {
            if (line) ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(warn, T("Can't merge: %d", "Не слить: %d"), cant);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(T("The game takes the lower package's file of these rooms whole:", "У этих комнат игра берёт файл нижнего пакета целиком:"));
                for (auto& r : merge_plan_.rooms)
                    if (!r.why_not.empty()) ImGui::TextColored(warn, "%s: %s", r.stem.c_str(), r.why_not.c_str());
                ImGui::EndTooltip();
            }
        }
    }
    // a new one, an HD pack, the game's modes
    const float x_max = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    auto next = [&](const char* label) {   // on the row while it fits
        if (ImGui::GetItemRectMax().x + st.ItemSpacing.x + ImGui::CalcTextSize(label).x + st.FramePadding.x * 2 <= x_max) ImGui::SameLine();
    };
    if (ImGui::Button("New...")) mod_new();   // 08.11.2026 (S20, D1)
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "A mod of your own: name it, and everything you save goes into it");
    next("Import HD pack...");
    // 15.12.2026 (S140, the audit 15.12 A3): an HD pack from here too (it was only over the textures' grid): its folder or its
    // archive into the package Third-Party Texture Packs, then the build (as one dropped on the window)
    ImGui::BeginDisabled(job_ != nullptr || !lib_.ready.load());
    if (ImGui::Button("Import HD pack...")) ImGui::OpenPopup("modshd");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", "Textures of the whole game from an HD pack (a folder or an archive) into the package Third-Party Texture Packs");
    if (ImGui::BeginPopup("modshd")) {
        hd_pack_items();
        ImGui::EndPopup();
    }
    next("Game modes...");
    if (ImGui::Button("Game modes...")) { modes_scan(); show_modes_ = true; }   // 13.12.2026 (S124, MODES_SPEC 11 S1)
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "Lines of the game's menu under EASY / NORMAL: make one, name it, work in it - every room set up for it");
    if (!packs_msg_.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(warn, "%s", packs_msg_.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    wi = packs_.find(set_.work);   // (S187, the review) the list may be read anew by now
    // ---------------- the right: the one worked in
    ImGui::BeginChild("##modsr", ImVec2(0, 0));
    ImGui::TextColored(gold, "%s", mode_on() ? ("Game mode: " + (mode_.title.empty() ? mode_.id : mode_.title)).c_str() : wi >= 0 ? "What you save goes into this mod" : "What you save goes into the mods folder itself");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_u8(work_root()).c_str());
    if (wi >= 0 && !mode_on()) {
        ModPack& p = packs_.packs[(size_t)wi];
        static char nm[128], ver[32], au[96], ds[512];
        static std::string for_dir;
        if (for_dir != p.dir) {
            for_dir = p.dir;
            snprintf(nm, sizeof nm, "%s", p.name.c_str());
            snprintf(ver, sizeof ver, "%s", p.version.c_str());
            snprintf(au, sizeof au, "%s", p.author.c_str());
            snprintf(ds, sizeof ds, "%s", p.description.c_str());
        }
        bool ch = false;
        const float lw = ImGui::CalcTextSize("Description").x + 12;
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(T("Name", "Имя")); ImGui::SameLine(lw);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 150);
        ch |= ImGui::InputText("##nm", nm, sizeof nm);
        ImGui::SameLine(); ImGui::TextUnformatted(T("Version", "Версия")); ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        ch |= ImGui::InputText("##ver", ver, sizeof ver);
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(T("Author", "Автор")); ImGui::SameLine(lw);
        ImGui::SetNextItemWidth(-1);
        ch |= ImGui::InputText("##au", au, sizeof au);
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(T("Description", "Описание")); ImGui::SameLine(lw);
        ImGui::SetNextItemWidth(-1);
        ch |= ImGui::InputText("##ds", ds, sizeof ds);
        if (ch) {
            p.name = nm; p.version = ver; p.author = au; p.description = ds;
            std::string err;
            if (!pack_save_info(packs_.mods, p, err)) packs_msg_ = err;
            else p.by_hand = false;
            packs_sig_ = mods_sig(mods_root());   // its own change: the list is as it is
        }
    } else if (!mode_on())
        ImGui::TextColored(dim, "%s", "The packages go on top of it. A mod of your own: New, or a click on a package");
    // Rebuild: 01.11.2026: what the editors show is what the game gets; (S182) all of it saved, else no build
    ImGui::BeginDisabled(job_ != nullptr);
    if (ImGui::Button("Rebuild###modsrb") && !mod_ask(MOD_REBUILD)) {   // S20: no mod - its name first
        if (save_all(false) >= 0) start_convert();
    }
    ImGui::EndDisabled();
    // 08.11.2026 (audit: "Convert all - what into what?"): what it builds and from where
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", strfmt("Builds the game's files again from every change in %s and checks them.\n"
                                       "Save does it for what it saves; changes not saved yet are saved first.\n"
                                       "Textures need no rebuild: the studio updates textures\\index.txt by itself (Replace,\n"
                                       "Remove, and when you come back to its window after a PNG was edited elsewhere);\n"
                                       "for them this is a repair.",
                                       work_label().c_str()).c_str());
    ImGui::SameLine();
    if (ImGui::Button(T("Open folder", "Открыть папку"))) {
        std::error_code ec;
        fs::create_directories(work_root(), ec);
        open_in_explorer(work_root());
    }
    if (ImGui::IsItemHovered())   // (S187e) how a mod goes to another player
        ImGui::SetTooltip("%s%s", path_u8(work_root()).c_str(), wi >= 0 && !mode_on() ? "\nThe whole mod is this folder: copied into the mods folder of a game, it works there" : "");
    ImGui::Separator();
    mm_changes();
    ImGui::EndChild();
    ImGui::End();
}

// 08.11.2026 (S20, audit D1): a mod of one's own. Create New Mod (the top bar while the studio writes into mods itself, the mods
// menu) and the first save with no mod ask its name: the package is made (mods\<name>, mod.json, on), the studio works in it,
// the changes not saved yet stay and go into it; then what waited (the save, the build, the test, the quit) goes on
bool App::mod_changes() {
    for (auto& kv : cache_) {
        const RoomEdit& E = kv.second->ed;
        if (!kv.second->c.file) continue;
        if (E.unsaved()) return true;
        // 09.12.2026 (S116): a public studio's Edit Mesh Save goes into the mod too (his studio's into RoomBake, the mod's own data)
        if (E.loaded && E.disp_on && E.disp != E.disp_saved && bakes_in_mod()) return true;
    }
    return texts_dirty() || tables_dirty() || (bakes_in_mod() && base_dirty());   // (S182) a public studio's base of all rooms is the mod's
}

bool App::mod_ask(int after, const TestReq& tr) {
    if (!set_.work.empty() || mode_on() || mod_skip_ || !mod_changes()) return false;   // (S124) a game mode is a folder of its own
    mod_after_ = after;
    mod_test_ = tr;
    mod_image_.clear();
    mod_name_[0] = 0;
    mod_msg_.clear();
    mod_open_ = true;
    return true;
}

void App::mod_new() {
    mod_after_ = MOD_NONE;
    mod_name_[0] = 0;
    mod_msg_.clear();
    mod_open_ = true;
}

void App::mod_run(int after) {
    if (job_ && (after == MOD_TEST || after == MOD_REPLACE)) {   // (S182, the review) the merged rooms are being made: both refused it and were lost
        mod_later_ = after;
        return;
    }
    switch (after) {
    case MOD_SAVE: save_all(true); break;
    case MOD_REBUILD:
        if (save_all(false) >= 0) start_convert();   // (S182) one did not save: its editor says why, no build of the old files over it
        break;
    case MOD_TEST: test_ask(mod_test_); break;
    case MOD_QUIT: quit_after_save_ = 1; break;
    case MOD_IMAGE: {
        const std::string p = mod_image_;
        mod_image_.clear();
        if (!p.empty() && save_all(false) >= 0) { image_asked_ = true; open_image(p); }
        break;
    }
    case MOD_REPLACE: {   // 08.11.2026 (S23): Replace... asked the name first
        const std::string f = rep_file_;
        rep_file_.clear();
        replace_start(f, true);
        break;
    }
    default: break;
    }
}

void App::mod_popup() {
    const char* id = "###modname";
    if (mod_open_) { ImGui::OpenPopup(id); mod_open_ = false; }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    const bool saving = mod_after_ != MOD_NONE;
    if (!ImGui::BeginPopupModal(strfmt("%s%s", saving ? "Name your mod" : "New mod", id).c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 22);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputTextWithHint("##modname", "Name", mod_name_, sizeof mod_name_, ImGuiInputTextFlags_EnterReturnsTrue);
    std::string nm = mod_name_;
    while (!nm.empty() && (nm.back() == ' ' || nm.back() == '\t')) nm.pop_back();
    while (!nm.empty() && (nm[0] == ' ' || nm[0] == '\t')) nm.erase(0, 1);
    // where everything goes: the folder made for it in the game's mods
    if (!nm.empty() && !set_.mods.empty())
        ImGui::TextDisabled("Everything you save goes into mods\\%s", pack_dir_name(mods_root(), nm).c_str());
    else ImGui::TextDisabled("%s", "Everything you save goes into it");
    if (!mod_msg_.empty()) ImGui::TextColored(ImVec4(0.95f, 0.62f, 0.30f, 1), "%s", mod_msg_.c_str());
    const bool press = mod_probe_press_ == 1;   // --mod-probe: the main button pressed
    if (press) mod_probe_press_ = 0;
    const bool rep = mod_after_ == MOD_REPLACE;   // 08.11.2026 (S23): Replace... waits for it
    const bool go = primary_button(rep ? "Create and replace" : saving ? "Create and save" : "Create", !nm.empty()) || ((enter || press) && !nm.empty());
    if (go) {
        if (set_.mods.empty() && !choose_mods()) mod_msg_ = "Choose the game's mods folder first";
        else {
            std::string dir, err;
            if (pack_create(mods_root(), nm, dir, err)) {
                packs_rescan();
                packs_order_changed();
                set_.work = dir;
                work_changed();   // the changes not saved yet stay: the save writes them into it
                save_settings();
                const int after = mod_after_;
                mod_after_ = MOD_NONE;
                mod_msg_.clear();
                ImGui::CloseCurrentPopup();
                status_ = "Mod " + nm + ": everything you save goes into it";
                mod_run(after);
            } else mod_msg_ = err;
        }
    }
    if (saving) {
        ImGui::SameLine();
        if (ImGui::Button(rep ? "Replace without a mod" : "Save without a mod")) {
            mod_skip_ = true;
            const int after = mod_after_;
            mod_after_ = MOD_NONE;
            ImGui::CloseCurrentPopup();
            mod_run(after);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Straight into the mods folder, as before: not asked again until the studio is closed");
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (mod_after_ == MOD_REPLACE) rep_file_.clear();
        mod_after_ = MOD_NONE;
        mod_msg_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// 08.11.2026 (S20): --mod-probe <dir> with --all-texts and --mods <an empty folder>: no mod - the top bar's Create New Mod; a text
// changed and Save pressed - the box asks the name; Create and save - the package made, the text saved into it and built;
// Create New Mod again - a second package, the studio in it. mod_probe.txt and studio shots in <dir>
void App::mod_probe() {
    const fs::path dir = u8path(mod_probe_);
    const int n = ++mod_probe_n_;
    static int st = 0, at = 0;
    auto line = [&](const std::string& s) { mod_log_ += s + "\n"; };
    auto list = [&](const fs::path& root) {
        std::error_code ec;
        int k = 0;
        for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file(ec) && k++ < 40) line("    " + path_u8(fs::relative(it->path(), root, ec)));
        if (k > 40) line(strfmt("    ... %d files", k));
    };
    auto finish = [&]() {
        if (FILE* t = fopen(path_u8(dir / "mod_probe.txt").c_str(), "w")) {
            fputs(mod_log_.c_str(), t);
            fclose(t);
        }
        mod_probe_n_ = -1000;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        line("mods: " + path_u8(mods_root()) + "; the studio saves into: " + work_label() +
             (set_.work.empty() ? " (no mod of its own: New in Mods)" : ""));
    }
    if (st == 0 && n >= 30 && !tx_rows_.empty() && !job_) {
        snap_path = path_u8(dir / "1_no_mod.png");
        st = 1;
        at = n;
    }
    if (st == 1 && n == at + 4) {
        int k = -1;   // a room's text as the game has it, no codes: a word added
        for (size_t i = 0; i < tx_rows_.size() && i < tx_saved_.size() && k < 0; i++) {
            const TextRow& r = tx_rows_[i];
            if (!r.room.empty() && !r.text.empty() && r.text == r.game && r.text == tx_saved_[i] && r.text.size() < 80 &&
                r.text.find('{') == std::string::npos)
                k = (int)i;
        }
        if (k < 0) {
            line("no text to change");
            finish();
            return;
        }
        tx_rows_[(size_t)k].text += " probe";
        line("text " + tx_rows_[(size_t)k].id + " changed; not saved: " + (texts_dirty() ? "yes" : "no"));
        const bool asked = mod_ask(MOD_SAVE);   // what the header's Save and Ctrl+S do first
        line(std::string("Save pressed: ") + (asked ? "the box asks the mod's name" : "saved at once, no box"));
        if (!asked) save_all(true);
        else snprintf(mod_name_, sizeof mod_name_, "%s", "Probe Mod");   // typed before the field takes the keys: it shows it
        st = 2;
        at = n;
    }
    if (st == 2 && n == at + 8) snap_path = path_u8(dir / "2_name_your_mod.png");
    if (st == 2 && n == at + 10) {
        mod_probe_press_ = 1;   // Create and save
        st = 3;
        at = n;
    }
    if (st == 3 && n > at + 4 && !job_) {
        line("after Create and save: the studio saves into " + work_label() + " (" + path_u8(work_root()) + ")");
        line(std::string("not saved now: ") + (texts_dirty() ? "yes" : "no") + "; the status line: " + status_);
        line("the package's files:");
        list(work_root());
        Bytes mj;
        if (read_file(work_root() / "mod.json", mj)) line("  mod.json: " + std::string(mj.begin(), mj.end()));
        snap_path = path_u8(dir / "3_saved.png");
        st = 4;
        at = n;
    }
    if (st == 4 && n == at + 4) {
        mod_new();
        snprintf(mod_name_, sizeof mod_name_, "%s", "Second Mod");
    }
    if (st == 4 && n == at + 10) snap_path = path_u8(dir / "4_create_new_mod.png");
    if (st == 4 && n == at + 12) {
        mod_probe_press_ = 1;   // Create
        st = 5;
        at = n;
    }
    if (st == 5 && n == at + 4) {
        line("after Create New Mod: the studio saves into " + work_label());
        for (auto& p : packs_.packs) line("  package " + p.dir + " (" + p.name + ")" + (p.on ? ", on" : ", off") + strfmt(", %d files", p.files));
        snap_path = path_u8(dir / "5_second.png");
        st = 6;
        at = n;
    }
    if (st == 6 && n == at + 4) finish();
}

// 08.11.2026 (review item 24): --packs-probe <dir> with --mods <a folder of test packages>: the packages window and what goes
// together, Merge rooms pressed, the window again once it is built; packs_probe.txt and studio shots in <dir>
void App::packs_probe() {
    const fs::path dir = u8path(packs_probe_);
    const int n = ++packs_probe_n_;
    static int done_at = -1;
    auto plan_lines = [&](const char* when) {
        packs_log_ += strfmt("%s: rooms of two or more packages %d, merge %d, out of date %d; Merged rooms %s%s\n", when,
                             (int)merge_plan_.rooms.size(), merge_plan_.mergeable(), merge_plan_.stale(), merge_plan_.pack ? "there" : "none",
                             merge_plan_.pack ? (merge_plan_.pack_on ? " (on)" : " (off)") : "");
        for (auto& r : merge_plan_.rooms) {
            packs_log_ += "  " + r.stem + ": " + (r.why_not.empty() ? (r.fresh ? std::string("merged") : std::string("to merge")) : "not merged - " + r.why_not) + "\n";
            for (auto& c : r.clashes) packs_log_ += "    both: " + c + "\n";
        }
        for (auto& p : packs_.packs) {
            size_t nm = 0;
            for (auto& x : p.wins) nm += conflict_merged(merge_plan_, x);
            for (auto& x : p.loses) nm += conflict_merged(merge_plan_, x);
            packs_log_ += strfmt("  package %s%s%s: files %d, the same files as another %d (in Merged rooms %d)\n", p.dir.c_str(), p.on ? "" : " (off)",
                                 p.merged ? " [merged]" : "", p.files, (int)(p.wins.size() + p.loses.size()), (int)nm);
        }
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        show_packs_ = true;
        packs_rescan();
    }
    if (n == 40) {
        plan_lines("before");
        snap_path = path_u8(dir / "1_packs.png");
    }
    if (n == 44) {
        packs_log_ += "Merge rooms pressed\n";
        start_merge();
    }
    if (n > 46 && done_at < 0 && !job_ && !merge_pending_) {
        done_at = n;
        packs_log_ += "the job: " + status_ + "\n";
        for (auto& l : conv_.lines) packs_log_ += "  | " + l + "\n";
        plan_lines("after");
    }
    if (done_at > 0 && n == done_at + 20) snap_path = path_u8(dir / "2_merged.png");
    if (done_at > 0 && n == done_at + 24) {
        if (FILE* t = fopen(path_u8(dir / "packs_probe.txt").c_str(), "w")) {
            fputs(packs_log_.c_str(), t);
            fclose(t);
        }
        packs_probe_n_ = -1000;
    }
}

}  // namespace dc
