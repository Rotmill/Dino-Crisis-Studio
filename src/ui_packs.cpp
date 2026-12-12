// The mod packages window (10.10.2026, player: "mods as packages: each mod in its own folder, a manager in the studio - on,
// off, order; a zip for itch.io and the like; maximally simple, no extra text"). The game reads the packages itself
// (dc_mods.c); here: which are on and in what order (mods\load_order.txt), which one the studio works in (Convert all and
// the room editors write there), a new package, a zip of one and a downloaded zip back into mods.
#include "ui.h"

#include <imgui.h>

#include <cstring>   // (S108) _stricmp

#include <SDL_syswm.h>

#include "i18n.h"
#include "packs.h"

#ifdef _WIN32
#include <shobjidl.h>
#endif

namespace dc {

static HWND hwnd_pk(SDL_Window* w) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (w && SDL_GetWindowWMInfo(w, &info)) return info.info.win.window;
    return nullptr;
}

// a zip to install (open) or the zip to write (save)
static std::string zip_dialog(SDL_Window* w, bool save, const std::string& name, const fs::path& start) {
    std::string out;
    IFileDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg))))
        return out;
    DWORD opt = 0;
    dlg->GetOptions(&opt);
    dlg->SetOptions(opt | FOS_FORCEFILESYSTEM | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    COMDLG_FILTERSPEC spec[] = {{L"Zip (*.zip)", L"*.zip"}};
    dlg->SetFileTypes(1, spec);
    dlg->SetDefaultExtension(L"zip");
    dlg->SetTitle(save ? L"Build the mod as a zip" : L"Install a mod from a zip");
    if (save && !name.empty()) dlg->SetFileName(u8path(name).wstring().c_str());
    if (!start.empty()) {
        IShellItem* si = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(start.wstring().c_str(), nullptr, IID_PPV_ARGS(&si)))) {
            dlg->SetFolder(si);
            si->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd_pk(w)))) {
        IShellItem* it = nullptr;
        if (SUCCEEDED(dlg->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                out = path_u8(fs::path(p));
                CoTaskMemFree(p);
            }
            it->Release();
        }
    }
    dlg->Release();
    return out;
}

fs::path App::work_root() const {
    const fs::path m = mods_root();
    if (set_.work.empty()) return m;
    std::error_code ec;
    const fs::path p = m / u8path(set_.work);
    return fs::is_regular_file(p / "mod.json", ec) ? p : m;
}

std::string App::work_label() const {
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
    const std::string key = set_.mods + "\n" + set_.base + "\n" + set_.work;
    if (tl_at_ && key == tl_key_) return tex_layers_;
    tl_at_ = 1;
    tl_key_ = key;
    tex_layers_.clear();
    if (set_.mods.empty() && set_.base.empty()) return tex_layers_;
    const fs::path m = mods_root(), w = work_root();
    if (w != m) tex_layers_.push_back(w);
    const auto order = pack_order(m);
    for (size_t i = order.size(); i-- > 0;)
        if (order[i].second && !(w != m && !_stricmp(order[i].first.c_str(), set_.work.c_str())))
            tex_layers_.push_back(m / u8path(order[i].first));
    tex_layers_.push_back(m);
    return tex_layers_;
}

// Build .zip... of a package (the packs window, My mod): where the zip goes, then the check (zip_check_popup builds it)
void App::pack_zip_ask(int wi) {
    if (wi < 0 || wi >= (int)packs_.packs.size()) return;
    const ModPack& p = packs_.packs[(size_t)wi];
    std::string base = p.name.empty() ? p.dir : p.name;
    if (!p.version.empty()) base += " " + p.version;
    for (char& c : base) if (strchr("<>:\"/\\|?*", c)) c = '_';
    const std::string z = zip_dialog(win_, true, base + ".zip", mods_root().parent_path());
    if (!z.empty()) start_zip_check(p.dir, z);   // 31.10.2026: checked first, the box below builds it (zip_check_popup)
}

void App::packs_rescan() {
    packs_.scan(mods_root());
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

void App::win_packs() {
    if (packs_.mods != mods_root()) packs_rescan();
    win_keep("packs", ImVec2(660, 470));   // 30.11.2026 (S94): the size the player dragged it to
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::Begin(T("Mod packages", "Пакеты модов"), &show_packs_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::End();
        return;
    }
    win_kept("packs");
    const float fh = ImGui::GetFrameHeight();
    const ImVec4 dim(0.62f, 0.62f, 0.62f, 1);
    const ImVec4 warn(0.95f, 0.62f, 0.30f, 1);
    // the list: the own files of mods first (always on), then the packages in the game's order
    const float list_h = ImGui::GetContentRegionAvail().y - fh * (merge_plan_.rooms.empty() ? 5.6f : 6.8f);
    ImGui::BeginChild("##packs", ImVec2(0, std::max(fh * 4, list_h)), ImGuiChildFlags_Borders);
    if (ImGui::BeginTable("##pt", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("on", ImGuiTableColumnFlags_WidthFixed, fh + 4);
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("files", ImGuiTableColumnFlags_WidthFixed, 80);
        ImGui::TableSetupColumn("order", ImGuiTableColumnFlags_WidthFixed, fh * 2 + 8);
        ImGui::TableSetupColumn("conf", ImGuiTableColumnFlags_WidthFixed, 44);
        // the mods folder itself
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(1);
        if (ImGui::Selectable(T("mods (own files)", "mods (свои файлы)"), set_.work.empty(), ImGuiSelectableFlags_SpanAllColumns)) {
            if (!set_.work.empty()) { set_.work.clear(); work_changed(); }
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
            if (checkbox("##on", &p.on)) order_dirty = true;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", p.on ? T("On", "Включён") : T("Off", "Выключен"));
            ImGui::TableSetColumnIndex(1);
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
            if (!p.on) ImGui::PushStyleColor(ImGuiCol_Text, dim);
            if (ImGui::Selectable(label.c_str(), set_.work == p.dir, ImGuiSelectableFlags_AllowOverlap)) {
                if (set_.work != p.dir) { set_.work = p.dir; work_changed(); }   // 01.11.2026: the rooms show that package
                save_settings();
            }
            if (!p.on) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered() && (!p.author.empty() || !p.description.empty()))
                ImGui::SetTooltip("%s%s%s", p.author.c_str(), (!p.author.empty() && !p.description.empty()) ? "\n" : "",
                                  p.description.c_str());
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
    // the package the studio works in: its card
    const int wi = packs_.find(set_.work);
    if (wi >= 0) {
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
        }
    } else {
        ImGui::Dummy(ImVec2(0, fh * 0.5f));
        ImGui::TextColored(dim, "%s", T("The studio saves into the highlighted line: Save and Rebuild mod.",
                                       "Студия пишет в выделенную строку: Save и Rebuild mod."));
        ImGui::Dummy(ImVec2(0, fh * 2.0f));
    }
    // buttons
    ImGui::Separator();
    if (ImGui::Button(T("New", "Новый"))) { new_pack_name_[0] = 0; ImGui::OpenPopup("##newpack"); }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("A new empty package; the studio works in it", "Новый пустой пакет; студия работает в нём"));
    ImGui::SameLine();
    if (ImGui::Button(T("Install .zip...", "Установить .zip..."))) {
        const std::string z = zip_dialog(win_, false, "", fs::path());
        if (!z.empty()) {
            std::string dir, err;
            bool exists = false;
            if (pack_install_zip(u8path(z), mods_root(), false, dir, exists, err)) {
                packs_rescan();
                packs_order_changed();
                packs_msg_ = std::string(T("Installed: ", "Установлен: ")) + dir;
            } else if (exists) {
                ask_replace_zip_ = z;
                ask_replace_dir_ = dir;
                ImGui::OpenPopup("##replace");
            } else packs_msg_ = err;
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(wi < 0 || job_ != nullptr || !lib_.ready.load());
    if (ImGui::Button(T("Build .zip...", "Собрать .zip..."))) pack_zip_ask(wi);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", T("The highlighted package as a zip: unpacked into mods, it is a package again. It is checked first",
                                  "Выделенный пакет в zip: распакованный в mods, он снова пакет. Сначала он проверяется"));
    ImGui::SameLine();
    if (ImGui::Button(T("Open folder", "Открыть папку"))) {
        std::error_code ec;
        fs::create_directories(work_root(), ec);
        open_in_explorer(work_root());
    }
    if (!packs_msg_.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(warn, "%s", packs_msg_.c_str());
    }
    zip_check_popup();
    // a new package: its name
    if (ImGui::BeginPopup("##newpack")) {
        ImGui::TextUnformatted(T("Name", "Имя"));
        ImGui::SetNextItemWidth(320);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("##nn", new_pack_name_, sizeof new_pack_name_, ImGuiInputTextFlags_EnterReturnsTrue);
        if ((ImGui::Button(T("Create", "Создать")) || enter) && new_pack_name_[0]) {
            std::string dir, err;
            if (pack_create(mods_root(), new_pack_name_, dir, err)) {
                packs_rescan();
                packs_order_changed();
                set_.work = dir;
                work_changed();   // 01.11.2026: an empty package - the rooms show the game's (changes not saved stay)
                save_settings();
                packs_msg_.clear();
            } else packs_msg_ = err;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##replace")) {
        ImGui::Text(T("%s is in mods already. Replace it?", "%s уже есть в mods. Заменить?"), ask_replace_dir_.c_str());
        if (ImGui::Button(T("Replace", "Заменить"))) {
            std::string dir, err;
            bool exists = false;
            if (pack_install_zip(u8path(ask_replace_zip_), mods_root(), true, dir, exists, err)) {
                packs_rescan();
                packs_order_changed();
                packs_msg_ = std::string(T("Installed: ", "Установлен: ")) + dir;
            } else packs_msg_ = err;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(T("Cancel", "Отмена"))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::End();
}

// 31.10.2026: the package checked before its zip (start_zip_check, modcheck.h): what is in it, the errors, what may stay out
void App::zip_check_popup() {
    if (zip_check_open_) {
        ImGui::OpenPopup("###zipcheck");
        zip_check_open_ = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(strfmt("%s###zipcheck", T("Build .zip", "Собрать .zip")).c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        return;
    if (job_) {   // a job started under the box (a pack dropped on the window): the report is being written anew
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const ImVec4 warn(0.95f, 0.62f, 0.30f, 1);
    ImGui::TextUnformatted(zip_out_.c_str());
    ImGui::Text(T("%s: %d files, %s", "%s: файлов %d, %s"), zip_dir_.c_str(), chk_.files, human_bytes(chk_.bytes).c_str());
    if (chk_.errors) ImGui::TextColored(warn, T("Errors: %d - in the report below", "Ошибок: %d - в отчёте ниже"), chk_.errors);
    else ImGui::TextUnformatted(T("No errors", "Ошибок нет"));
    ImGui::BeginDisabled(!chk_.game);
    checkbox(strfmt(T("Leave out the game's own files: %d (%s)", "Не класть файлы самой игры: %d (%s)"), chk_.game,
                           human_bytes(chk_.game_bytes).c_str()).c_str(), &zip_drop_game_);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", T("Copies of the disc's files, untouched exports, textures and pictures with the game's own pixels: every "
                                  "player has them, the game does not need them from a mod",
                                  "Копии файлов диска, нетронутые выгрузки, текстуры и картинки с пикселями самой игры: они есть у "
                                  "каждого игрока, из мода игре не нужны"));
    ImGui::BeginDisabled(!chk_.junk);
    checkbox(strfmt(T("Leave out junk: %d (%s)", "Не класть мусор: %d (%s)"), chk_.junk, human_bytes(chk_.junk_bytes).c_str()).c_str(),
                    &zip_drop_junk_);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", T("Thumbs.db, desktop.ini, backups (.bak, .blend1), archives, folders like .git: nothing reads them",
                                  "Thumbs.db, desktop.ini, бэкапы (.bak, .blend1), архивы, папки вроде .git: их никто не читает"));
    if (chk_.notes) ImGui::Text(T("Remarks: %d (in the report)", "Замечаний: %d (в отчёте)"), chk_.notes);
    if (chk_.errors) ImGui::SetNextItemOpen(true, ImGuiCond_Appearing);   // errors: the report open at once
    if (ImGui::TreeNode(T("Report", "Отчёт"))) {
        const std::vector<std::string> ls = chk_.lines();
        // 30.11.2026 (S94, the player: "windows with lists must stretch... so the whole list shows"): its bottom edge drags the
        // report taller or lower (at first as before, at most 320 px)
        const ImVec2 z0 = ImGui::GetCursorScreenPos();
        const float zh = list_h("zclines", 8 + ImGui::GetTextLineHeightWithSpacing() * (ls.size() + 1), 320.0f);
        ImGui::BeginChild("zc_lines", ImVec2(640, zh), true);
        for (auto& l : ls) ImGui::TextWrapped("%s", l.c_str());
        ImGui::EndChild();
        list_grip("zclines", z0.x, z0.y + zh, 640, zh);
        ImGui::TreePop();
    }
    if (ImGui::Button(T("Build", "Собрать"), ImVec2(120, 0))) {
        std::set<std::string> skip;
        if (zip_drop_game_) skip.insert(chk_.game_paths.begin(), chk_.game_paths.end());
        if (zip_drop_junk_) skip.insert(chk_.junk_paths.begin(), chk_.junk_paths.end());
        std::string err;
        int n = 0;
        if (pack_build_zip(mods_root(), zip_dir_, u8path(zip_out_), err, &n, &skip)) {
            packs_msg_ = strfmt("%s %s (%d)", T("Built", "Собран"), zip_out_.c_str(), n);
            if (!skip.empty()) packs_msg_ += strfmt(T(", left out %d", ", не положено %d"), (int)skip.size());
        } else packs_msg_ = err;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel", "Отмена"), ImVec2(120, 0))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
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
    return texts_dirty() || tables_dirty();
}

bool App::mod_ask(int after, const TestReq& tr) {
    if (!set_.work.empty() || mod_skip_ || !mod_changes()) return false;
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
    switch (after) {
    case MOD_SAVE: save_all(true); break;
    case MOD_REBUILD:
        if (!job_) {
            save_all(false);
            start_convert();
        }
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
    if (!ImGui::BeginPopupModal(strfmt("%s%s", saving ? "Name your mod" : "Create New Mod", id).c_str(), nullptr,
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
             (set_.work.empty() ? " (no mod of its own: Create New Mod in the Mod menu)" : ""));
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
