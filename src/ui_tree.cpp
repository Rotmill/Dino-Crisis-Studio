// Дерево слева: разделы — как папки mods и source; в каждом — содержимое игры ПО ОДНОМУ РАЗУ (каталог library.h):
// персонаж, оружие, предмет, звук, который лежит в данных игры во многих файлах, — одна запись; подмена из mods игра узнаёт
// по содержимому и ставит везде. Фильтр — по подписям (русские и английские), папкам и файлам, без учёта регистра.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <imgui.h>

#include <algorithm>
#include <map>

#include "i18n.h"
#include "placement.h"
#include "ui.h"
#include "anim_packs.h"
#include "ui_names.h"
#include "iface_map.h"

#include <set>

namespace dc {

static std::wstring lowerw(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    if (!w.empty()) CharLowerBuffW(&w[0], (DWORD)w.size());
    return w;
}

bool App::fmatch(std::initializer_list<std::string> parts) const {
    if (flt_.empty()) return true;
    for (auto& p : parts)
        if (lowerw(p).find(flt_) != std::wstring::npos) return true;
    return false;
}

// 06.10.2026: the right-click menu of a node is opened from its name and from the grey hint after it (BeginPopupContextItem
// after the hint caught only the hint: right-clicking a name showed nothing - the player never found Export there)
static std::string ctx_id(const char* id) { return std::string("##ctx_") + id; }

// узел-лист (выбор по клику); menu - правая кнопка открывает меню ctx_id(id)
// hov (11.11.2026, S37r): the row is under the mouse
static bool leaf(const char* id, const std::string& label, const std::string& hint, bool selected, bool menu = false,
                 bool* hov = nullptr) {
    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (selected) fl |= ImGuiTreeNodeFlags_Selected;
    ImGui::TreeNodeEx(id, fl, "%s", label.c_str());
    bool clicked = ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen();
    bool h = ImGui::IsItemHovered();
    if (menu) ImGui::OpenPopupOnItemClick(ctx_id(id).c_str(), ImGuiPopupFlags_MouseButtonRight);
    if (!hint.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", hint.c_str());
        if (ImGui::IsItemClicked()) clicked = true;
        h = h || ImGui::IsItemHovered();
        if (menu) ImGui::OpenPopupOnItemClick(ctx_id(id).c_str(), ImGuiPopupFlags_MouseButtonRight);
    }
    if (hov) *hov = h;
    return clicked;
}

// ветка; clicked - щелчок по имени или подписи (не по стрелке); menu - как у leaf
static bool branch(const char* id, const std::string& label, const std::string& hint, bool selected, bool* clicked = nullptr,
                   bool menu = false, bool* hov = nullptr) {   // hov (11.11.2026, S37r): as leaf's
    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (selected) fl |= ImGuiTreeNodeFlags_Selected;
    const ImGuiID nid = ImGui::GetID(id);
    bool op = ImGui::TreeNodeEx(id, fl, "%s", label.c_str());
    // 06.10.2026 (player: "clicking the name must open it too, not only the arrow"): a click on the name opens or closes the
    // branch as well; the caller still picks the item on that click
    bool lc = ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen();
    bool h = ImGui::IsItemHovered();
    if (lc) ImGui::GetStateStorage()->SetInt(nid, op ? 0 : 1);
    if (menu) ImGui::OpenPopupOnItemClick(ctx_id(id).c_str(), ImGuiPopupFlags_MouseButtonRight);
    if (!hint.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", hint.c_str());
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) lc = true;
        h = h || ImGui::IsItemHovered();
        if (menu) ImGui::OpenPopupOnItemClick(ctx_id(id).c_str(), ImGuiPopupFlags_MouseButtonRight);
    }
    if (clicked) *clicked = lc;
    if (hov) *hov = h;
    return op;
}

// раздел (папка mods и подпись); при фильтре — раскрыт. req - что в нём (щелчок выбирает раздел, правая кнопка - Export)
bool App::section(const char* key, const char* folder, const char* en, const char* ru, const ExportReq* req) {
    if (!flt_.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    else if (start_open_.find("," + std::string(key) + ",") != std::string::npos) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    const std::string fkey = std::string("sec:") + key;
    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_SpanAvailWidth;
    if (req && sel_folder_ == fkey) fl |= ImGuiTreeNodeFlags_Selected;
    bool op = ImGui::TreeNodeEx(key, fl, "%s", folder);
    bool lc = ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen();
    if (req) ImGui::OpenPopupOnItemClick(ctx_id(key).c_str(), ImGuiPopupFlags_MouseButtonRight);
    // 08.11.2026 (audit: "rooms Rooms, sound Sound"): the name after the folder only when it says more (the Russian one, All texts)
    const char* nm = T(en, ru);
    bool dup = true;
    for (const char *a = nm, *b = folder;; a++, b++) {
        const char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a, cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) { dup = false; break; }
        if (!ca) break;
    }
    if (!dup) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", nm);
    }
    if (req) {
        if (!dup && ImGui::IsItemClicked(ImGuiMouseButton_Left)) lc = true;
        if (!dup) ImGui::OpenPopupOnItemClick(ctx_id(key).c_str(), ImGuiPopupFlags_MouseButtonRight);
        ExportReq& r = folder_req_[fkey];
        r = *req;
        if (r.label.empty()) r.label = folder;
        if (lc) pick_folder(fkey);
        if (ImGui::BeginPopup(ctx_id(key).c_str())) { export_menu(r); ImGui::EndPopup(); }
    }
    return op;
}

// группа внутри раздела (Dinosaurs, Handgun, Music...): как раздел - щелчок выбирает её, правая кнопка - Export
bool App::folder_branch(const std::string& key, const char* id, const std::string& label, const std::string& hint, const ExportReq& req) {
    ExportReq& r = folder_req_[key];
    r = req;
    if (r.label.empty()) r.label = label;
    bool clicked = false;
    const bool op = branch(id, label, hint, sel_folder_ == key, &clicked, true);
    if (clicked) pick_folder(key);
    if (ImGui::BeginPopup(ctx_id(id).c_str())) { export_menu(r); ImGui::EndPopup(); }
    return op;
}

// where a picture of an owner of Library::tex_owner goes under source: a<actor>, m<mesh>, r<room stem>
std::string owner_dir(const Library& lib, const std::string& owner) {
    if (owner.size() < 2) return "textures";
    if (owner[0] == 'a') { const int i = atoi(owner.c_str() + 1); if (i >= 0 && i < (int)lib.actors.size()) return "characters/" + lib.actors[i].id; }
    if (owner[0] == 'm') { const int i = atoi(owner.c_str() + 1); if (i >= 0 && i < (int)lib.meshes.size()) return lib.meshes[i].cat + "/" + lib.meshes[i].id; }
    if (owner[0] == 'r') return "rooms/" + owner.substr(1);
    return "textures";
}

// 31.10.2026: the textures of this part its grid shows (Library's row of its owner, the Room tab's Textures): a picture shared
// with an owner earlier in the tree is there (Library::tex_owner). No catalog yet or no owner - all of the part
std::vector<int> App::owned_crops(Loaded& L, const DiscFile* f, int part) {
    const auto& cr = part_crops(L, part);
    std::string owner, owner2;   // owner2 (S141): a room's twin
    if (lib_.ready.load()) {
        if (part >= 0 && part < 10000) {
            for (size_t i = 0; i < lib_.actors.size() && owner.empty(); i++)
                if (lib_.actors[i].at.f == f && lib_.actors[i].at.part == part) owner = strfmt("a%d", (int)i);
        } else if (part >= 10000) {
            const int mi = part - 10000;
            if (mi < (int)L.c.meshes.size() && L.c.meshes[mi].kind == "room") {
                owner = "r" + f->stem;
                // 15.12.2026 (S141): a room with the body of one before it in the list (Library::rooms, twin): that body's textures
                // are that room's - its grid shows them too (it was empty: 23 rooms of the stages 3, 5 to 9)
                if (const LibRoom* lr = lib_.room(f))
                    if (lr->twin) owner2 = "r" + lr->twin->stem;
            } else
                for (size_t i = 0; i < lib_.meshes.size() && owner.empty(); i++)
                    if (lib_.meshes[i].at.f == f && lib_.meshes[i].at.part == mi) owner = strfmt("m%d", (int)i);
        }
    }
    std::vector<int> v;
    for (size_t k = 0; k < cr.size(); k++) {
        if (!owner.empty()) {
            auto it = lib_.tex_owner.find(cr[k].hash);
            if (it == lib_.tex_owner.end() || (it->second != owner && it->second != owner2)) continue;
        }
        v.push_back((int)k);
    }
    return v;
}

// ---------------------------------------------------------------- каталог
void App::start_library() {
    texlib_stop();   // 15.12.2026 (S142): All textures are the new catalog's
    if (lib_job_ && lib_job_->joinable()) lib_job_->join();
    lib_job_.reset();
    lib_.ready = false;
    owner_win_.clear();   // 31.10.2026: owners of textures are the new catalog's
    lib_fx_.clear();
    lib_ins_.clear();
    lib_done_ = 0;
    lib_total_ = 0;
    if (!disc_.is_open()) return;
    flags_ready_ = false;
    fdict_ready_ = false;   // 02.11.2026 (4.2.16)
    lib_job_ = std::make_unique<std::thread>([this] {
        lib_.build(disc_, &lib_done_, &lib_total_);
        // 06.10.2026: flags in use (a new item / enemy gets a free one) and the kinds each stage can run
        PlacementCtx c;
        c.ensure(disc_);
        flags7_ = c.used7;
        flags45_ = c.used45;
        flags_bits7_ = c.bits7;
        core_item_ = c.core_item.size() >= 44 ? item_record_json(c.core_item.data()) : json();
        core_item_b_ = c.core_item;
        for (int s = 1; s <= 9; s++) {
            stage_kinds_[s] = 0x7u;
            const DiscFile* f = disc_.find(strfmt("ST%d.BIN", s));
            Bytes ovl;
            if (f && disc_.read_file(*f, ovl)) stage_kinds_[s] = stage_kinds(ovl);
        }
        flags_ready_ = true;
        // 02.11.2026 (STUDIO_REVIEW_1101 4.2.16): every use of each flag, for their names (ui_flags.cpp)
        fdict_build();
        fdict_ready_ = true;
    });
}

int App::ext_set(Loaded& L, int si) {
    if (si < 0 || si >= (int)lib_.sets.size()) return -1;
    auto it = L.ext_set.find(si);
    if (it != L.ext_set.end()) return it->second;
    const LibSet& s = lib_.sets[si];
    int idx = -1;
    if (s.at.f == L.c.file) {                 // набор этого же файла
        idx = s.at.part;
        if (idx >= 0 && idx < (int)L.c.motion_sets.size()) L.c.motion_sets[idx].name = s.id;
    }
    else {
        FileContent fc;
        if (analyze(disc_, *s.at.f, fc) && s.at.part >= 0 && s.at.part < (int)fc.motion_sets.size()) {
            MotionSet ms = fc.motion_sets[s.at.part];
            L.ext_blocks.push_back(std::make_unique<Bytes>(std::move(fc.blocks[ms.block].data)));
            ms.ext = L.ext_blocks.back().get();
            ms.name = s.id;
            idx = (int)L.c.motion_sets.size();
            L.c.motion_sets.push_back(ms);
        }
    }
    L.ext_set[si] = idx;
    return idx;
}

const std::vector<TexCrop>& App::part_crops(Loaded& L, int part) {
    auto it = L.part_crops.find(part);
    if (it != L.part_crops.end()) return it->second;
    std::vector<TexCrop> v;
    if (part < 10000 && part >= 0 && part < (int)L.c.actors.size()) v = crops_for_model(L.c.vram, L.c.actors[part].model);
    else if (part >= 10000 && part - 10000 < (int)L.c.meshes.size()) v = crops_for_mesh(L.c.vram, L.c.meshes[part - 10000].tris);
    return L.part_crops.emplace(part, std::move(v)).first->second;
}

// ---------------------------------------------------------------- персонажи
// 06.10.2026 (игрок: «у Регины в каждом костюме повторил все её анимации… одна вещь — одно место, логично размещено»;
// «в персонажах human — это варианты конкретных персонажей: Гейл, Кирк…»). Персонаж — один узел: модели (костюмы, варианты)
// внутри, движения — один раз, у владельца (library.cpp own_motions), текстура — у первого по дереву (tex_owner). Движения
// сцен, где играют вместе Регина и люди, — в комнате (её скрипт решает, кто что играет).
std::string char_title(const LibChar& c, const Library& lib) {
    if (!c.en.empty()) return T(c.en.c_str(), c.ru.c_str());
    if (!c.actors.empty() && (c.kind == "prop" || c.kind == "model")) return actor_title(lib.actors[c.actors[0]]);
    return actor_label(c.kind);
}
std::string model_title(const LibActor& a) {
    if (a.kind == "regina") {
        if (a.id.rfind("regina_costume", 0) == 0) return strfmt(g_lang == LANG_RU ? "Костюм %s" : "Costume %s", a.id.substr(14).c_str());
        return T("Main costume", "Основной костюм");
    }
    if (a.var_en == "unarmed") return T("Unarmed", "Без оружия");
    if (a.var_en == "wounded") return T("Wounded", "Раненый");
    if (!a.var_en.empty()) return strfmt(g_lang == LANG_RU ? "Вариант %s" : "Variant %s", a.var_en.c_str());
    return T("Model", "Модель");
}

// движения (по группам наборов: общие, оружие, комнаты, переходы), показ — на модели on
void App::tree_motions(const LibActor& on, const std::vector<int>& mots, const char* id, const char* en, const char* ru,
                       const ExportReq& req) {
    if (mots.empty()) return;
    if (start_open_.find(",motions,") != std::string::npos) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    // the motions go out with the model that carries them (its glTF) or with the room's scene - Export of any of them takes that
    const bool mop = branch(id, T(en, ru), strfmt("%d", (int)mots.size()), false, nullptr, true);
    if (ImGui::BeginPopup(ctx_id(id).c_str())) { export_menu(req); ImGui::EndPopup(); }
    if (!mop) return;
    std::map<int, std::vector<int>> by_set;   // набор первого места → движения
    std::vector<int> order;
    int on_ai = -1;                           // the model that shows them (the owner's main model, Regina for scenes)
    for (size_t i = 0; i < lib_.actors.size(); i++) if (&lib_.actors[i] == &on) on_ai = (int)i;
    for (int m : mots) {
        const int si = lib_.motions[m].set;
        if (!by_set.count(si)) order.push_back(si);
        by_set[si].push_back(m);
    }
    const char* gname[4][2] = {{"Common", "Общие"}, {"Weapons", "Оружие"}, {"Rooms", "Комнаты"}, {"Doors", "Переходы"}};
    std::vector<int> grp[4];
    for (int si : order) {
        const LibSet& s = lib_.sets[si];
        int g = weapon_set_file(s.at.f->stem) ? 1 : s.at.f->cat == "rooms" ? 2 : s.at.f->cat == "doors" ? 3 : 0;
        grp[g].push_back(si);
    }
    int ngroups = 0;
    for (auto& g : grp) ngroups += !g.empty();
    for (int g = 0; g < 4; g++) {
        if (grp[g].empty()) continue;
        int n = 0;
        for (int si : grp[g]) n += (int)by_set[si].size();
        const std::string gid = strfmt("g%d", g);
        bool gop = ngroups == 1 || branch(gid.c_str(), T(gname[g][0], gname[g][1]), strfmt("%d", n), false, nullptr, true);
        if (ngroups > 1 && ImGui::BeginPopup(ctx_id(gid.c_str()).c_str())) {
            std::vector<int> gm;
            for (int si : grp[g]) gm.insert(gm.end(), by_set[si].begin(), by_set[si].end());
            static const char* gtag[4] = {"common", "weapons", "rooms", "doors"};
            export_menu(motions_req(gm, on_ai, T(gname[g][0], gname[g][1]), gtag[g]));
            ImGui::EndPopup();
        }
        if (!gop) continue;
        for (int si : grp[g]) {
            const LibSet& s = lib_.sets[si];
            const std::string sid = strfmt("s%d", si);
            const bool sop = branch(sid.c_str(), set_title(s), strfmt("%d", (int)by_set[si].size()), false, nullptr, true);
            if (ImGui::BeginPopup(ctx_id(sid.c_str()).c_str())) { export_menu(motions_req(by_set[si], on_ai, s.id, s.id)); ImGui::EndPopup(); }
            if (!sop) continue;
            Loaded* L = load(on.at.f);
            const int fi = L ? ext_set(*L, si) : -1;
            if (fi >= 0 && fi < (int)L->c.motion_sets.size()) {
                const MotionSet& ms = L->c.motion_sets[fi];
                for (int m : by_set[si]) {
                    const LibMotion& lm = lib_.motions[m];
                    const int mi = lm.at.motion;
                    if (mi < 0 || mi >= (int)ms.motions.size()) continue;
                    Sel sm{on.at.f, K_MOTION, on.at.part, fi * 10000 + mi};
                    std::string hint = strfmt("%.2f %s", ms.motions[mi].ticks / 30.0f, T("s", "с"));
                    if (!lm.also.empty()) hint += strfmt("  +%d", (int)lm.also.size());
                    const std::string lid = strfmt("m%d", m);
                    if (leaf(lid.c_str(), lm.name, hint, sel_ == sm, true)) { select(sm); pick_req_ = motions_req({m}, on_ai, lm.name, lm.name); }
                    if (ImGui::BeginPopup(ctx_id(lid.c_str()).c_str())) { export_menu(motions_req({m}, on_ai, lm.name, lm.name)); ImGui::EndPopup(); }
                    if (!lm.also.empty() && ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", strfmt(T("The same motion is in %d more place(s): an edit goes everywhere",
                                                         "То же движение ещё в %d местах: правка расходится везде"),
                                                       (int)lm.also.size()).c_str());
                }
            }
            ImGui::TreePop();
        }
        if (ngroups > 1) ImGui::TreePop();
    }
    ImGui::TreePop();
}

// 08.10.2026 (player: "by clicking an animation - only it with the picked mesh when it is a common one, else with the character
// it is made for"): these motions with the model picked last when they fit it (Regina's costumes, people - the same build),
// else with the model that shows them
ExportReq App::motions_req(const std::vector<int>& mots, int owner, const std::string& what, const std::string& tag) {
    ExportReq r;
    if (mots.empty()) return r;
    bool fits = last_actor_ >= 0;
    for (int m : mots) fits = fits && motion_fits(lib_, m, last_actor_);
    const int tgt = fits ? last_actor_ : owner >= 0 ? owner : motion_model(lib_, mots[0]);
    if (tgt < 0 || tgt >= (int)lib_.actors.size()) return r;
    if (actor_is_dino(lib_.actors[tgt])) {        // player: dinosaurs - no animation or all of it (the list up top decides)
        r.label = lib_.actors[tgt].id;
        r.actors.push_back(tgt);
        return r;
    }
    r.label = what + " " + T("with", "с") + " " + lib_.actors[tgt].id;
    r.actors.push_back(tgt);
    r.actor_mots[tgt] = mots;
    r.mots_tag = tag;
    return r;
}

// 15.12.2026 (S141, the player: "to get to each texture takes me several clicks... DOOR00 is the mesh already: I click it - the
// mesh, and on the right the tab with its texture, that's all. One click instead of several"; "look through all these hierarchies
// in the library, in the room's editors: where there is no need of another level - cut it"): a character, a model of it, a mesh,
// a room - one row; a click shows it with its textures on the right (the grid its Textures showed; a click on one there - it
// alone, Replace... then takes it; none picked - Replace... takes the model, the mesh, the room's model). Mesh, Textures and Room
// body under them went. A row of a model, a mesh or a room's body is lit while its view is up (its grid, a texture of it, it alone)
static bool part_shown(const Sel& s, const DiscFile* f, int part) {
    if (!f || s.f != f) return false;
    return ((s.k == K_PTEX || s.k == K_MODEL) && s.a == part) || (s.k == K_MESH && 10000 + s.a == part);
}

// a model of a character that has more than one (a costume, a variant)
void App::tree_model(int ai) {
    const LibActor& a = lib_.actors[ai];
    ImGui::PushID(("a_" + a.id).c_str());
    ExportReq req;   // this one model (06.10.2026, player: "I pick only the mesh - only it goes out")
    req.label = a.id;
    req.actors.push_back(ai);
    if (leaf("n", model_title(a), places_hint(a.at, a.also.size()), part_shown(sel_, a.at.f, a.at.part), true)) {
        select(Sel{a.at.f, K_PTEX, a.at.part, -1});
        pick_req_ = req;
        last_actor_ = ai;
    }
    if (ImGui::BeginPopup(ctx_id("n").c_str())) { export_menu(req); ImGui::EndPopup(); }
    ImGui::PopID();
}

// the character: a click - its first model; under it its models when more than one, its motions (Regina: the scenes' too)
void App::tree_char(int ci) {
    const LibChar& c = lib_.chars[ci];
    if (c.actors.empty()) return;
    const LibActor& a0 = lib_.actors[c.actors[0]];
    ImGui::PushID(("c_" + c.id).c_str());
    const Sel ms{a0.at.f, K_MODEL, a0.at.part, -1};
    if (start_open_.find("," + c.id + ",") != std::string::npos) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    std::string hint = places_hint(a0.at, a0.also.size());
    if (c.actors.size() > 1)
        hint = strfmt(g_lang == LANG_RU ? "%d модели" : "%d models", (int)c.actors.size());
    ExportReq req;   // the character: all its models (the motions go with the main one)
    req.label = char_title(c, lib_);
    req.actors = c.actors;
    // (S141) the motions of the rooms' scenes (Regina and people together; who plays what - the room's script) are shown on Regina:
    // under her now, room by room (they were under each room, and a room is one row)
    const LibActor* rg = c.kind == "regina" ? lib_.actor("regina") : nullptr;
    std::vector<const DiscFile*> scenes;
    if (rg)
        for (auto& kv : lib_.scene_motions)
            if (!kv.second.empty()) scenes.push_back(kv.first);
    std::sort(scenes.begin(), scenes.end(), [](const DiscFile* x, const DiscFile* y) { return x->name < y->name; });
    const bool lit = part_shown(sel_, a0.at.f, a0.at.part);
    bool clicked = false, op = false;
    if (c.actors.size() > 1 || !c.motions.empty() || !scenes.empty()) op = branch("n", char_title(c, lib_), hint, lit, &clicked, true);
    else clicked = leaf("n", char_title(c, lib_), hint, lit, true);
    if (clicked) { select(Sel{a0.at.f, K_PTEX, a0.at.part, -1}); pick_req_ = req; last_actor_ = c.actors[0]; }
    if (!anim_open_.empty() && anim_open_ == c.id && !pick_req_.count()) { select(ms); pick_req_ = req; last_actor_ = c.actors[0]; }
    if (ImGui::BeginPopup(ctx_id("n").c_str())) { export_menu(req); ImGui::EndPopup(); }
    if (op) {
        if (c.actors.size() > 1)
            for (int ai : c.actors) tree_model(ai);
        ExportReq mreq;
        mreq.label = a0.id;
        mreq.actors.push_back(c.actors[0]);
        tree_motions(a0, c.motions, "mot", "Motions", "Движения", mreq);
        if (!scenes.empty()) {
            int n = 0;
            ExportReq all;   // every room's scenes
            all.label = "scene motions";
            for (const DiscFile* f : scenes) {
                n += (int)lib_.scene_motions.at(f).size();
                all.scenes.push_back(f);
            }
            if (start_open_.find(",scenes,") != std::string::npos) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
            const bool sop = branch("scm", T("Scene motions", "Движения сцен"), strfmt("%d", n), false, nullptr, true);
            if (ImGui::BeginPopup(ctx_id("scm").c_str())) { export_menu(all); ImGui::EndPopup(); }
            if (sop) {
                for (const DiscFile* f : scenes) {
                    ImGui::PushID(f);
                    ExportReq sreq;
                    sreq.label = f->stem + ": scene motions";
                    sreq.scenes.push_back(f);
                    tree_motions(*rg, lib_.scene_motions.at(f), "r", f->stem.c_str(), f->stem.c_str(), sreq);
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

// a still mesh: a weapon, a weapon in the hand, an item, a model of a door
void App::tree_mesh(int i) {
    const LibMesh& m = lib_.meshes[i];
    ImGui::PushID(("m_" + m.id).c_str());
    ExportReq req;
    req.label = m.id;
    req.meshes.push_back(i);
    if (leaf("n", mesh_title(m), places_hint(m.at, m.also.size()), part_shown(sel_, m.at.f, 10000 + m.at.part), true)) {
        select(Sel{m.at.f, K_PTEX, 10000 + m.at.part, -1});
        pick_req_ = req;
    }
    if (ImGui::BeginPopup(ctx_id("n").c_str())) { export_menu(req); ImGui::EndPopup(); }
    ImGui::PopID();
}

// a room (the player: "in Rooms leave only that one level with the rooms' names: I click one and the room shows, its preview,
// here in Library, and its textures on the right... I can page through the rooms"; "the switch to the Room tab on a click on the
// room's name - not needed; from the map to the room - that one stays"): a click shows its body with its textures on the right
// (the page of its Textures in the Room tab), Library stays; the Room tab takes the room shown when it is clicked. Its pieces,
// display, cameras and the rest are the Room tab's (S22a, D8); the motions of its scenes are Regina's
void App::tree_room(const DiscFile& f) {
    ImGui::PushID(&f);
    ExportReq req;   // the room: its file (body, data, the game file as is) and the motions of its scenes
    req.label = f.stem;
    req.files.push_back(&f);
    if (lib_.ready.load() && lib_.scene_motions.count(&f)) req.scenes.push_back(&f);
    // 01.11.2026: a room with changes not saved - a * after its name
    auto ci = cache_.find(&f);
    const bool unsaved = ci != cache_.end() && ci->second->ed.unsaved();
    const LibRoom* lr = lib_.ready.load() ? lib_.room(&f) : nullptr;
    std::string hint = file_hint(f);
    if (lr && lr->twin) hint += "  = " + lr->twin->stem;   // its body is that room's (was said on Room body)
    bool hov = false;
    bool clicked = leaf("f", unsaved ? f.stem + " *" : f.stem, hint, sel_.f == &f, true, &hov);
    if (hov && unsaved) ImGui::SetTooltip("%s", "Changes not saved (Save, Ctrl+S)");
    else if (hov && lr && lr->twin)
        ImGui::SetTooltip("%s", strfmt(T("The same room body as %s: an edit of either goes to both",
                                         "То же тело комнаты, что у %s: правка одной идёт в обе"), lr->twin->stem.c_str()).c_str());
    if (yours_tags(f.stem)) clicked = true;   // 10.11.2026 (S37c): baked by the player - "baked", "lights", "collision" (ui_yours.cpp)
    if (clicked) {
        Loaded* L = load(&f);
        int mi = -1;
        for (size_t i = 0; L && i < L->c.meshes.size() && mi < 0; i++)
            if (L->c.meshes[i].kind == "room") mi = (int)i;
        const Sel s = mi >= 0 ? Sel{&f, K_PTEX, 10000 + mi, -1} : first_content(f);
        if (sel_.f == &f && s != sel_) keep_view_next_ = true;   // the same room (a page of its Room tab): the camera stays
        select(s);
        pick_req_ = req;
    }
    if (ImGui::BeginPopup(ctx_id("f").c_str())) { export_menu(req); ImGui::EndPopup(); }
    ImGui::PopID();
}

// звук: мелодии и сэмплы — без повторов; речь и шумы — по файлам XA
void App::tree_sound() {
    if (lib_fx_.empty() && lib_ins_.empty())
        for (size_t i = 0; i < lib_.samples.size(); i++) (lib_.samples[i].bgm ? lib_ins_ : lib_fx_)[lib_.samples[i].at.f].push_back((int)i);
    std::vector<int> songs;
    for (size_t i = 0; i < lib_.songs.size(); i++)
        if (fmatch({lib_.songs[i].at.f->stem, "song", "мелодия", "music", "музыка"})) songs.push_back((int)i);
    auto files_match = [&](const std::map<const DiscFile*, std::vector<int>>& m, const char* w1, const char* w2) {
        std::vector<const DiscFile*> out;
        for (auto& kv : m) if (fmatch({kv.first->stem, w1, w2})) out.push_back(kv.first);
        return out;
    };
    auto fx = files_match(lib_fx_, "effects", "эффекты");
    auto ins = files_match(lib_ins_, "instruments", "инструменты");
    std::vector<const DiscFile*> voice, noise;
    for (auto& f : disc_.files) {
        if (f.cat == "sound\\voice" && fmatch({f.stem, "voice", "речь"})) voice.push_back(&f);
        if (f.cat == "sound\\se" && fmatch({f.stem, "noise", "шумы"})) noise.push_back(&f);
    }
    if (songs.empty() && fx.empty() && ins.empty() && voice.empty() && noise.empty()) return;
    // 06.10.2026: what each folder of the sound holds (Export of the folder / the section)
    ExportReq rsongs, rfx, rins, rvoice, rnoise, rall;
    rsongs.label = T("Music", "Музыка");
    for (int i : songs) rsongs.songs.insert(i);
    auto add_samples = [&](ExportReq& r, const std::vector<const DiscFile*>& files, std::map<const DiscFile*, std::vector<int>>& by) {
        for (auto* f : files) for (int i : by[f]) r.samples.insert(i);
    };
    rfx.label = T("Effects", "Эффекты");
    add_samples(rfx, fx, lib_fx_);
    rins.label = T("Instruments", "Инструменты");
    add_samples(rins, ins, lib_ins_);
    rvoice.label = T("Voice", "Речь");
    rvoice.files = voice;
    rnoise.label = T("Noises", "Шумы");
    rnoise.files = noise;
    rall.label = "sound";
    rall.songs = rsongs.songs;
    rall.samples = rfx.samples;
    rall.samples.insert(rins.samples.begin(), rins.samples.end());
    rall.files = voice;
    rall.files.insert(rall.files.end(), noise.begin(), noise.end());
    if (!section("sound", "sound", "Sound", "Звук", &rall)) return;
    if (!songs.empty() && folder_branch("sound/songs", "songs", T("Music", "Музыка"), strfmt("%d", (int)songs.size()), rsongs)) {
        for (int i : songs) {
            const LibSong& sg = lib_.songs[i];
            Sel s{sg.at.f, K_SONG, sg.index, -1};
            const std::string id = strfmt("q%d", i);
            if (leaf(id.c_str(), strfmt("%s %02d", sg.at.f->stem.c_str(), sg.index), sg.also.empty() ? "" : strfmt("+%d", (int)sg.also.size()), sel_ == s, true))
                select(s);
            if (ImGui::BeginPopup(ctx_id(id.c_str()).c_str())) {
                ExportReq r;
                r.label = strfmt("%s song %d", sg.at.f->stem.c_str(), sg.index);
                r.songs.insert(i);
                export_menu(r);
                ImGui::EndPopup();
            }
        }
        ImGui::TreePop();
    }
    auto samples = [&](const char* id, const char* en, const char* ru, const std::vector<const DiscFile*>& files,
                       std::map<const DiscFile*, std::vector<int>>& by, const ExportReq& rgroup) {
        if (files.empty()) return;
        int total = 0;
        for (auto* f : files) total += (int)by[f].size();
        if (!folder_branch(std::string("sound/") + id, id, T(en, ru), strfmt("%d", total), rgroup)) return;
        for (const DiscFile* f : files) {
            ImGui::PushID(f);
            ExportReq rf;
            rf.label = f->stem;
            for (int i : by[f]) rf.samples.insert(i);
            if (folder_branch(std::string("sound/") + id + "/" + f->stem, "f", f->stem, strfmt("%d", (int)by[f].size()), rf)) {
                for (int i : by[f]) {
                    const LibSample& sm = lib_.samples[i];
                    Sel s{f, K_SAMPLE, sm.bank, sm.index};
                    std::string lbl = sm.nbanks > 1 ? strfmt("%d-%03d", sm.bank + 1, sm.index) : strfmt("%03d", sm.index);
                    std::string hint = strfmt("%.2f %s", sm.secs, T("s", "с"));
                    if (!sm.also.empty()) hint += strfmt("  +%d", (int)sm.also.size());
                    const std::string sid = strfmt("s%d", i);
                    if (leaf(sid.c_str(), lbl, hint, sel_ == s, true)) select(s);
                    if (ImGui::BeginPopup(ctx_id(sid.c_str()).c_str())) {
                        ExportReq r;
                        r.label = f->stem + " " + lbl;
                        r.samples.insert(i);
                        export_menu(r);
                        ImGui::EndPopup();
                    }
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    };
    samples("fx", "Effects", "Эффекты", fx, lib_fx_, rfx);
    samples("ins", "Instruments", "Инструменты", ins, lib_ins_, rins);
    if (!voice.empty() && folder_branch("sound/voice", "voice", T("Voice", "Речь"), strfmt("%d", (int)voice.size()), rvoice)) {
        for (auto* f : voice) tree_file(*f);
        ImGui::TreePop();
    }
    if (!noise.empty() && folder_branch("sound/noise", "noise", T("Noises", "Шумы"), "", rnoise)) {
        for (auto* f : noise) tree_file(*f);
        ImGui::TreePop();
    }
    ImGui::TreePop();
}

void App::tree() {
    static char buf[96] = "";
    if (!start_filter_.empty()) {
        snprintf(buf, sizeof buf, "%s", start_filter_.c_str());
        flt_ = lowerw(buf);
        start_filter_.clear();
    }
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##flt", T("Filter", "Фильтр"), buf, sizeof buf)) flt_ = lowerw(buf);
    folder_req_.clear();   // gathered again while the tree is drawn (what each shown folder holds, under the filter)
    yours_tags_drawn_ = 0;   // (S37c) the rooms whose marks this frame drew (--yours-probe)
    ImGui::BeginChild("treelist");
    const bool ready = lib_.ready.load();
    if (!ready) ImGui::TextDisabled("%s %d / %d", T("Cataloguing the disc...", "Каталог диска..."), lib_done_.load(), lib_total_.load());
    // 15.12.2026 (S142, the player: "all the textures in one place, click them and nothing takes me anywhere: a library of the
    // textures by filters"): All textures - one page (ui_textures.cpp view_texlib), the first row
    // (S147) the screens' and the items' pictures are only there now: the filter finds the row by those words too
    if (fmatch({"textures", "All textures", "Все текстуры", "pictures", "картинки", "screens", "экраны", "items", "предметы", "icons", "иконки"})) {
        if (leaf("alltex", "textures", T("All textures", "Все текстуры"), !sel_.f && sel_folder_ == kPageTexLib, true)) pick_folder(kPageTexLib);
        // 15.12.2026 (S144, the player: "the right button on this textures row - export all the textures; all the weapons', all
        // the items'"): its menu - all of them, or one filter's (ui_textures.cpp texlib_export_menu)
        if (ImGui::BeginPopup(ctx_id("alltex").c_str())) {
            texlib_export_menu(-1);
            ImGui::EndPopup();
        }
    }
    if (ready) {
        // персонажи (library.h chars — по порядку): Регина; динозавры; люди; прочие модели со скелетом
        std::vector<int> grp[4];
        for (size_t ci = 0; ci < lib_.chars.size(); ci++) {
            const LibChar& c = lib_.chars[ci];
            bool ok = fmatch({char_title(c, lib_), c.id, c.kind, actor_label(c.kind)});
            for (int ai : c.actors) {
                const LibActor& a = lib_.actors[ai];
                ok = ok || fmatch({model_title(a), a.id, a.at.f->stem});
            }
            if (!ok) continue;
            const int g = c.kind == "regina" ? 0 : c.kind == "human" ? 2 : (c.kind == "prop" || c.kind == "model") ? 3 : 1;
            grp[g].push_back((int)ci);
        }
        // 06.10.2026: what the section and each group hold - every model of every character shown there
        ExportReq rchars, rgrp[4];
        rchars.label = "characters";
        for (int g = 0; g < 4; g++)
            for (int ci : grp[g])
                for (int ai : lib_.chars[ci].actors) { rgrp[g].actors.push_back(ai); rchars.actors.push_back(ai); }
        if ((!grp[0].empty() || !grp[1].empty() || !grp[2].empty() || !grp[3].empty()) &&
            section("characters", "characters", "Characters", "Персонажи", &rchars)) {
            for (int ci : grp[0]) tree_char(ci);
            const char* gname[4][2] = {{"", ""}, {"Dinosaurs", "Динозавры"}, {"People", "Люди"}, {"Other", "Прочие"}};
            const char* gid[4] = {"", "dinos", "people", "others"};
            for (int g = 1; g < 4; g++) {
                if (grp[g].empty()) continue;
                if (!flt_.empty() || start_open_.find(std::string(",") + gid[g] + ",") != std::string::npos)
                    ImGui::SetNextItemOpen(true, flt_.empty() ? ImGuiCond_Once : ImGuiCond_Always);
                if (!folder_branch(std::string("characters/") + gid[g], gid[g], T(gname[g][0], gname[g][1]), strfmt("%d", (int)grp[g].size()), rgrp[g]))
                    continue;
                for (int ci : grp[g]) tree_char(ci);
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        tree_faces();   // 25.12.2026 (S192): the faces the mod moves (ui_faces.cpp)
        auto meshes_of = [&](const char* cat) {
            std::vector<int> v;
            for (size_t i = 0; i < lib_.meshes.size(); i++) {
                const LibMesh& m = lib_.meshes[i];
                if (m.cat == cat && fmatch({mesh_title(m), m.id, m.kind, m.at.f->stem})) v.push_back((int)i);
            }
            return v;
        };
        auto wp = meshes_of("weapons");
        ExportReq rwp;
        rwp.label = "weapons";
        rwp.meshes = wp;
        if (!wp.empty() && section("weapons", "weapons", "Weapons", "Оружие", &rwp)) {
            // вид оружия: модель (на полу, в ящике) и «в руке» Регины по костюмам — P/H<вид><костюм>
            auto wkind = [&](const LibMesh& m) {
                if (m.kind == "in_hand") { const std::string& st = m.at.f->stem; return st.size() > 1 ? st[1] - '0' : 9; }
                return m.kind == "shotgun" ? 1 : m.kind == "handgun" ? 2 : m.kind == "grenade_gun" ? 3 : m.kind == "dart" ? 4 : 9;
            };
            std::map<int, std::vector<int>> byk;
            for (int i : lib_.meshes_of("weapons")) {
                const LibMesh& m = lib_.meshes[i];
                if (std::find(wp.begin(), wp.end(), i) == wp.end()) continue;
                byk[wkind(m)].push_back(i);
            }
            for (auto& kv : byk) {
                const char* kn[2] = {"Weapon", "Оружие"};
                if (kv.first == 1) { kn[0] = "Shotgun"; kn[1] = "Дробовик"; }
                else if (kv.first == 2) { kn[0] = "Handgun"; kn[1] = "Пистолет"; }
                else if (kv.first == 3) { kn[0] = "Grenade gun"; kn[1] = "Гранатомёт"; }
                else if (kv.first == 4) { kn[0] = "Dart"; kn[1] = "Дротик"; }
                if (!flt_.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                ExportReq rk;
                rk.label = T(kn[0], kn[1]);
                rk.meshes = kv.second;
                if (!folder_branch(strfmt("weapons/wk%d", kv.first), strfmt("wk%d", kv.first).c_str(), T(kn[0], kn[1]),
                                   strfmt("%d", (int)kv.second.size()), rk))
                    continue;
                for (int i : kv.second) tree_mesh(i);
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        // 15.12.2026 (S147, the player: "instead of the whole items tab let there be one item box; all the textures of the
        // subfolders ITEM and ITEM2 just as now in textures - why this duplicate, a section of its own for the same textures"):
        // the items' pictures (ITEM, ITEM2 - the inventory's: the weapons, the ammo and the rest) are in All textures only (its
        // Items filter: Replace, Revert, Export, the game takes them as before); here only the items' models - one is a row of the
        // top level (the item box), more (another disc) a section of them
        std::vector<int> it;
        for (size_t i = 0; i < lib_.meshes.size(); i++) {
            const LibMesh& m = lib_.meshes[i];
            if (m.cat == "items" && fmatch({mesh_title(m), m.id, m.kind, m.at.f->stem, "items", "предметы"})) it.push_back((int)i);
        }
        if (it.size() == 1) tree_mesh(it[0]);
        else if (!it.empty()) {
            ExportReq rit;
            rit.label = "items";
            rit.meshes = it;
            if (section("items", "items", "Items", "Предметы", &rit)) {
                for (int i : it) tree_mesh(i);
                ImGui::TreePop();
            }
        }
    }
    {
        std::vector<const DiscFile*> rooms;
        for (auto& f : disc_.files)   // (S37c) "yours", "baked", "lights", "collision": the rooms the player baked
            if (f.cat == "rooms" && fmatch({f.stem, f.name, file_hint(f), "rooms", "комнаты", yours_words(f.stem)})) rooms.push_back(&f);
        std::sort(rooms.begin(), rooms.end(), [](const DiscFile* a, const DiscFile* b) { return a->name < b->name; });
        ExportReq rrm;   // the rooms with the motions of their scenes
        rrm.label = "rooms";
        rrm.files = rooms;
        if (ready) for (auto* f : rooms) if (lib_.scene_motions.count(f)) rrm.scenes.push_back(f);
        if (!rooms.empty() && section("rooms", "rooms", "Rooms", "Комнаты", &rrm)) {
            for (auto* f : rooms) tree_room(*f);
            ImGui::TreePop();
        }
    }
    if (ready) {
        std::vector<int> dr;
        for (size_t i = 0; i < lib_.meshes.size(); i++) {
            const LibMesh& m = lib_.meshes[i];
            if (m.cat == "doors" && fmatch({mesh_title(m), m.id, "doors", "переходы", "двери"})) dr.push_back((int)i);
        }
        ExportReq rdr;
        rdr.label = "doors";
        rdr.meshes = dr;
        if (!dr.empty() && section("doors", "doors", "Doors, stairs, lifts", "Переходы", &rdr)) {   // 08.11.2026 (S16, D6)
            for (int i : dr) tree_mesh(i);
            ImGui::TreePop();
        }
    }
    auto plain = [&](const char* cat, const char* en, const char* ru) {
        std::vector<const DiscFile*> v;
        for (auto& f : disc_.files) if (f.cat == cat && fmatch({f.stem, f.name, file_hint(f), cat, en, ru})) v.push_back(&f);
        std::sort(v.begin(), v.end(), [](const DiscFile* a, const DiscFile* b) { return a->name < b->name; });
        ExportReq r;
        r.label = cat;
        r.files = v;
        if (v.empty() || !section(cat, cat, en, ru, &r)) return;
        for (auto* f : v) tree_file(*f);
        ImGui::TreePop();
    };
    // 15.12.2026 (S147, the player: "what is Video memory in screens, does the user need it, what can he replace there at all;
    // the rest of it are screens, textures again - all of it can go, kept in textures"): no section screens - its pictures are in
    // All textures (the Screens filter: Replace, Revert, Export, the game takes them as before); its files' video memory was a
    // view only (Replace never took it)
    plain("movie", "Movies", "Ролики");
    if (ready) tree_sound();
    // 15.12.2026 (S148, the player: "take out of Other what Tables and Texts have too; on the whole this section seems useless -
    // is anything in it unique at all?"): no section other - the program (SLUS_009.22) and the stage files (ST1-ST9) opened the
    // tables of Game tables (Program texts, the dinosaurs of the stage; the texts are in All texts too), DEMO1-DEMO4 the studio
    // does not read (nothing in them to see or change)
    tree_tables();   // 08.11.2026 (S21, audit D8): the game's tables under one root (S65: no longer under their files too)
    // 31.10.2026: every text of the game on one page, CSV out and in (ui_texts.cpp)
    if (fmatch({"texts", "All texts", "Все тексты", "csv", "translation", "перевод"}) &&
        leaf("alltexts", "texts", T("All texts, CSV", "Все тексты, CSV"), sel_folder_ == kPageTexts)) {
        pick_folder(kPageTexts);
        texts_fresh();   // a room editor may have saved texts since
        tx_room_.clear();   // 08.11.2026 (S22e): every text (the Room tab's Texts shows one room's)
    }
    tree_iface();   // 21.11.2026: the section Interface - the map screen's elements (ui_iface.cpp)
    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.11): the rooms and their doors on one page (ui_doors.cpp); 11.11.2026 (S37r): a tab of
    // its own now (Map, Ctrl+M: left_column), not a row here
    ImGui::EndChild();
}

// 15.12.2026 (S142): a picture made smaller (a box of k x k pixels each), its longest side maxs at most
static void tl_small(const std::vector<uint32_t>& px, int w, int h, int maxs, std::vector<uint32_t>& out, int& ow, int& oh) {
    const int k = std::max(1, (std::max(w, h) + maxs - 1) / maxs);
    ow = std::max(1, w / k);
    oh = std::max(1, h / k);
    out.assign((size_t)ow * (size_t)oh, 0);
    for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) {
            uint32_t s[4] = {0, 0, 0, 0};
            uint32_t n = 0;
            for (int j = 0; j < k; j++)
                for (int i = 0; i < k; i++) {
                    const int sx = x * k + i, sy = y * k + j;
                    if (sx >= w || sy >= h) continue;
                    const uint32_t p = px[(size_t)sy * (size_t)w + (size_t)sx];
                    for (int c = 0; c < 4; c++) s[c] += (p >> (8 * c)) & 255u;
                    n++;
                }
            uint32_t o = 0;
            for (int c = 0; c < 4; c++) o |= (s[c] / std::max(1u, n)) << (8 * c);
            out[(size_t)y * (size_t)ow + (size_t)x] = o;
        }
}

// 15.12.2026 (S142): All textures' list (ui_textures.cpp view_texlib), read in the background the first time the page is up: every
// texture once under its owner (Library::tex_owner) in Library's order - the characters, the weapons, the items and their pictures,
// the rooms (a twin's are its first one's), the doors - then the screens' pictures (made smaller; the whole one is read when picked)
// and the Interface's (the map screen, out of its video memory)
void App::texlib_start() {
    texlib_stop();
    if (!disc_.is_open() || !lib_.ready.load()) return;
    struct Own { int group; std::string owner, where; const DiscFile* f; int part; };
    std::vector<Own> own;
    auto looks = [&](const std::vector<LibTex>& tex) {   // 25.12.2026 (S192): the other looks of the model just put, with their files' names
        const Own o = own.back();
        for (const LibTex& t : tex)
            if (t.f != o.f && (own.back().f != t.f || own.back().part != t.part)) own.push_back({o.group, o.owner, o.where + " (" + t.f->stem + ")", t.f, t.part});
    };
    for (const LibChar& c : lib_.chars)
        for (int ai : c.actors) {
            const LibActor& a = lib_.actors[(size_t)ai];
            own.push_back({TL_CHARS, strfmt("a%d", ai), char_title(c, lib_) + (c.actors.size() > 1 ? ", " + model_title(a) : std::string()),
                           a.at.f, a.at.part});
            looks(a.tex);
        }
    auto meshes = [&](const char* cat, int g) {
        for (int mi : lib_.meshes_of(cat)) {
            const LibMesh& m = lib_.meshes[(size_t)mi];
            own.push_back({g, strfmt("m%d", mi), mesh_title(m), m.at.f, 10000 + m.at.part});
            looks(m.tex);
        }
    };
    meshes("weapons", TL_WEAPONS);
    meshes("items", TL_ITEMS);
    std::vector<const LibRoom*> rs;
    for (const LibRoom& r : lib_.rooms)
        if (r.f && !r.tex.empty() && !r.twin) rs.push_back(&r);
    std::sort(rs.begin(), rs.end(), [](const LibRoom* x, const LibRoom* y) { return x->f->name < y->f->name; });
    for (const LibRoom* r : rs) own.push_back({TL_ROOMS, "r" + r->f->stem, r->f->stem, r->f, r->tex[0].part});
    meshes("doors", TL_DOORS);
    std::vector<const DiscFile*> pics, screens;
    for (const DiscFile& f : disc_.files) {
        if (f.cat == "items") pics.push_back(&f);
        if (f.cat == "screens") screens.push_back(&f);
    }
    auto by_name = [](const DiscFile* x, const DiscFile* y) { return x->name < y->name; };
    std::sort(pics.begin(), pics.end(), by_name);
    std::sort(screens.begin(), screens.end(), by_name);
    int nf = 0;
    for (size_t i = 0; i < own.size(); i++) nf += i == 0 || own[i].f != own[i - 1].f;
    tl_stop_ = false;
    tl_done_ = 0;
    tl_total_ = nf + (int)pics.size() + (int)screens.size() + 1;
    tl_job_ = std::make_unique<std::thread>([this, own = std::move(own), pics, screens] {
        std::vector<TlItem> out;
        std::set<std::string> seen;   // each picture once
        const DiscFile* cur = nullptr;
        FileContent fc;
        bool ok = false;
        auto put3d = [&](const Own& o) {
            if (o.f != cur) {   // the owners of one file come one after another: it is read once
                cur = o.f;
                fc = FileContent();
                ok = o.f && analyze(disc_, *o.f, fc);
                tl_done_++;
            }
            if (!ok) return;
            std::vector<TexCrop> cr;
            if (o.part >= 0 && o.part < 10000 && o.part < (int)fc.actors.size()) cr = crops_for_model(fc.vram, fc.actors[(size_t)o.part].model);
            else if (o.part >= 10000 && o.part - 10000 < (int)fc.meshes.size()) cr = crops_for_mesh(fc.vram, fc.meshes[(size_t)(o.part - 10000)].tris);
            for (TexCrop& c : cr) {
                const auto it = lib_.tex_owner.find(c.hash);
                if (it == lib_.tex_owner.end() || it->second != o.owner || !seen.insert(c.hash).second) continue;
                TlItem t;
                t.group = o.group;
                t.where = o.where;
                t.owner = o.owner;
                t.f = o.f;
                t.part = o.part;
                t.label = c.file_name();
                t.w = c.w();
                t.h = c.h();
                t.c = std::move(c);
                out.push_back(std::move(t));
            }
        };
        auto put_pics = [&](const DiscFile* f, int g, int maxs) {   // the pictures of a file (maxs > 0: made smaller)
            FileContent pc;
            tl_done_++;
            if (!analyze(disc_, *f, pc)) return;
            for (size_t i = 0; i < pc.images.size(); i++) {
                const ImagePart& im = pc.images[i];
                if (im.w <= 0 || im.h <= 0 || im.rgba.size() != (size_t)im.w * (size_t)im.h) continue;
                TlItem t;
                t.group = g;
                t.where = f->stem;
                t.f = f;
                t.part = (int)i;
                t.w = im.w;
                t.h = im.h;
                // (S150) the font's signs as the game shows them: "Handgun+Sight", not "Handgun{#70}Sight"
                t.label = im.id >= 0 ? strfmt("%03d  ", im.id) + font_signs(item_name(im.id)) : !im.label.empty() ? im.label : im.name;
                int tw = im.w, th = im.h;
                if (maxs > 0 && std::max(im.w, im.h) > maxs) tl_small(im.rgba, im.w, im.h, maxs, t.c.rgba, tw, th);
                else t.c.rgba = im.rgba;
                t.c.u1 = tw - 1;
                t.c.v1 = th - 1;
                t.c.hash = strfmt("tl:%s:%d", f->stem.c_str(), (int)i);
                out.push_back(std::move(t));
            }
        };
        size_t k = 0;
        for (; k < own.size() && own[k].group <= TL_ITEMS; k++) {
            if (tl_stop_) return;
            put3d(own[k]);
        }
        for (const DiscFile* f : pics) {
            if (tl_stop_) return;
            put_pics(f, TL_ITEMS, 0);
        }
        for (; k < own.size(); k++) {
            if (tl_stop_) return;
            put3d(own[k]);
        }
        fc = FileContent();
        for (const DiscFile* f : screens) {
            if (tl_stop_) return;
            put_pics(f, TL_SCREENS, 192);
        }
        if (tl_stop_) return;
        {   // the Interface: the map screen's pictures out of its video memory (iface_map.cpp)
            Vram v;
            RamBlock core;
            const bool vr = ui_map_vram(disc_, v, core);
            if (vr)
                for (const UiTex& u : ui_map_textures()) {
                    TlItem t;
                    t.group = TL_UI;
                    t.where = std::string("Map screen, ") + u.group;
                    t.ui = u.id;
                    t.label = u.name;
                    t.w = u.w;
                    t.h = u.h;
                    ui_tex_pixels(v, u, t.c.rgba);
                    if (u.w <= 0 || u.h <= 0 || t.c.rgba.size() != (size_t)u.w * (size_t)u.h) continue;
                    t.c.tpage = u.tpage;
                    t.c.clut = u.clut;
                    t.c.u1 = u.w - 1;
                    t.c.v1 = u.h - 1;
                    t.c.hash = std::string("tl:ui:") + u.id;
                    out.push_back(std::move(t));
                }
            // 16.12.2026 (S150, the player: "where are the icons of the weapons... the ammo, the items"): the items' icons - under
            // Items, each by its name; picked, Replace... takes it as an Interface picture (textures\ui\icons)
            if (vr)
                for (const UiTex& u : ui_icon_textures()) {
                    TlItem t;
                    t.group = TL_ITEMS;
                    t.where = "Item icons";
                    t.ui = u.id;
                    t.label = std::string(u.name) + " icon";
                    t.w = u.w;
                    t.h = u.h;
                    ui_tex_pixels(v, u, t.c.rgba);
                    if (t.c.rgba.size() != (size_t)u.w * (size_t)u.h) continue;
                    t.c.tpage = u.tpage;
                    t.c.clut = u.clut;
                    t.c.u1 = u.w - 1;
                    t.c.v1 = u.h - 1;
                    t.c.hash = std::string("tl:ui:") + u.id;
                    out.push_back(std::move(t));
                }
            tl_done_++;
        }
        tl_items_ = std::move(out);
        tl_ready_ = true;
    });
}

// 08.11.2026 (S21, audit D8: "a root node Game tables (Items, Door scenes, Keypad codes, Dinosaurs of the stage, Program texts)"):
// the game's tables in one place - of the program (SLUS_009.22) and of each stage file (/PSX/BIN/STn.BIN); a leaf picks that part
// of its file (S65: the same leaves under the files went - one place)
void App::tree_tables() {
    const DiscFile* exe = nullptr;
    std::vector<const DiscFile*> stages;
    for (auto& f : disc_.files) {
        if (f.cat != "other") continue;
        if (upper(f.name) == "SLUS_009.22") exe = &f;
        else if (f.dir == "/PSX/BIN/") stages.push_back(&f);
    }
    std::sort(stages.begin(), stages.end(), [](const DiscFile* a, const DiscFile* b) { return a->name < b->name; });
    struct Row { const char* id; const char* name; const char* hint; Kind k; const char* tab; };
    static const Row top[] = {{"gt_items", "Items", "", K_EXE_ITEMS, "items"},
                              {"gt_doors", "Door scenes", "doors, stairs, lifts", K_EXE_DOORS, "door_scenes"},
                              {"gt_codes", "Keypad codes", "", K_CODES, "codes"}};
    // 16.12.2026 (S149, the player: "Program texts is a duplicate of all that is in texts - take it out of Tables too"): no row
    // Program texts - All texts shows the same texts and edits them (the kinds Item names, Item texts, Program, System)
    auto row_in = [&](const Row& r) { return exe && fmatch({"tables", "Game tables", r.name, r.hint, exe->name}); };
    auto stage_no = [](const DiscFile* f) { return f->stem.size() > 2 ? f->stem.substr(2) : f->stem; };
    auto stage_in = [&](const DiscFile* f) {
        return fmatch({"tables", "Game tables", "Dinosaurs of the stage", "dinosaurs", f->stem, f->name, "Stage " + stage_no(f)});
    };
    std::vector<const DiscFile*> shown;
    for (const DiscFile* f : stages)
        if (stage_in(f)) shown.push_back(f);
    bool any = !shown.empty();
    for (const Row& r : top) any = any || row_in(r);
    if (!any || !section("tables", "tables", "Game tables", "Game tables")) return;
    auto row = [&](const Row& r) {
        if (!row_in(r)) return;
        const Sel s{exe, r.k, -1, -1};
        if (leaf(r.id, std::string(r.name) + (*r.tab && tab_unsaved(r.tab) ? " *" : ""), r.hint, sel_ == s)) select(s);
    };
    for (const Row& r : top) row(r);
    if (!shown.empty()) {   // the dinosaurs of each stage (its file's roster)
        if (!flt_.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        bool dirty = false;
        for (const DiscFile* f : shown) dirty = dirty || tab_unsaved("roster:" + f->stem);
        if (branch("gt_roster", std::string("Dinosaurs of the stage") + (dirty ? " *" : ""), strfmt("%d", (int)shown.size()), false)) {
            for (const DiscFile* f : shown) {
                const Sel s{f, K_ROSTER, -1, -1};
                const std::string id = "gt_ro_" + f->stem;
                if (leaf(id.c_str(), "Stage " + stage_no(f) + (tab_unsaved("roster:" + f->stem) ? " *" : ""), f->name, sel_ == s)) select(s);
            }
            ImGui::TreePop();
        }
    }
    ImGui::TreePop();
}

// что показать по клику на файл: главное содержимое (комната, картинка, видео, таблица), иначе сам файл
Sel App::first_content(const DiscFile& f) {
    Sel s;
    s.f = &f;
    s.k = K_FILE;
    Loaded* L = load(&f);
    if (!L) return s;
    const FileContent& c = L->c;
    if (f.cat == "movie") s.k = K_VIDEO;
    else if (f.cat == "other" && upper(f.name) == "SLUS_009.22") s.k = K_EXE_ITEMS;   // (S149) no page Program texts: Items
    else if (f.cat == "other" && f.dir == "/PSX/BIN/") s.k = K_ROSTER;
    else if (!c.meshes.empty()) { s.k = K_MESH; s.a = 0; }
    else if (!c.images.empty()) { s.k = K_IMAGE; s.a = 0; }
    else if (!c.xa.empty()) { s.k = K_XA; s.a = 0; }
    else if (c.container && !c.uploads.empty() && (f.cat == "screens" || f.cat == "items")) s.k = K_VRAM;
    return s;
}

// файл без каталога: экраны, ролики, картинки предметов, речь, программа игры, оверлеи этапов
void App::tree_file(const DiscFile& f) {
    ImGui::PushID(&f);
    bool is_sel = sel_.f == &f && sel_.k == K_FILE;
    if (open_req_ == &f) { ImGui::SetNextItemOpen(true); open_req_ = nullptr; }
    ExportReq req;   // the whole file (each part of it goes out with it)
    req.label = upper(f.name) == "SLUS_009.22" ? f.name : f.stem;
    req.files.push_back(&f);
    bool clicked = false;
    // 02.11.2026 (4.2.18): a table of the file edited and not saved - a * after its name and the table's
    const bool exe_f = upper(f.name) == "SLUS_009.22";
    const bool tab_un = exe_f ? tab_unsaved("items") || tab_unsaved("door_scenes") : tab_unsaved("roster:" + f.stem);
    // 15.12.2026 (S141, the player: "where there is no need of another level - cut it"): a file with nothing under it but what
    // its click shows is one row - a movie (its Video was the one row under it), the program and the stage files (their tables
    // are rows of Game tables; "Its tables: Game tables" was all under them, now the row's tip)
    const bool one = f.cat == "movie" || (f.cat == "other" && (exe_f || f.dir == "/PSX/BIN/"));
    bool op = false, hov = false;
    if (one) clicked = leaf("f", (exe_f ? f.name : f.stem) + (tab_un ? " *" : ""), file_hint(f), sel_.f == &f, true, &hov);
    else op = branch("f", (exe_f ? f.name : f.stem) + (tab_un ? " *" : ""), file_hint(f), is_sel, &clicked, true, &hov);
    if (tab_un && hov) ImGui::SetTooltip("%s", T("Changes not saved (Save, Ctrl+S)", "Правки не сохранены (Сохранить, Ctrl+S)"));
    else if (one && f.cat == "other" && hov) ImGui::SetTooltip("%s", "Its tables: Game tables (a click - its first one)");
    if (clicked) {
        select(first_content(f));
        pick_req_ = req;
        if (!op && !one) open_req_ = &f;
    }
    if (ImGui::BeginPopup(ctx_id("f").c_str())) { export_menu(req); ImGui::EndPopup(); }
    if (!op) { ImGui::PopID(); return; }
    Loaded* L = load(&f);
    if (!L) { ImGui::TreePop(); ImGui::PopID(); return; }
    FileContent& c = L->c;
    auto pick = [&](Kind k, int a, int b) { select(Sel{&f, k, a, b}); };
    auto is = [&](Kind k, int a, int b) { return sel_ == Sel{&f, k, a, b}; };
    // a part of the file: picked by a click; its Export takes the whole file (the parts are written together)
    auto fleaf = [&](const std::string& id, const std::string& lbl, const std::string& hint, Kind k, int a) {
        if (leaf(id.c_str(), lbl, hint, is(k, a, -1), true)) pick(k, a, -1);
        if (ImGui::BeginPopup(ctx_id(id.c_str()).c_str())) { export_menu(req); ImGui::EndPopup(); }
    };
    for (size_t i = 0; i < c.images.size(); i++) {
        const ImagePart& im = c.images[i];
        std::string lbl = im.id >= 0 ? strfmt("%03d", im.id) : std::string(T("Picture", "Картинка"));
        std::string hint = im.id >= 0 ? item_name(im.id) : std::string();
        fleaf(strfmt("i%d", (int)i), lbl, hint, K_IMAGE, (int)i);
    }
    if (!c.xa.empty()) {
        for (size_t i = 0; i < c.xa.size(); i++) {
            const XaChannel& x = c.xa[i];
            double secs = (double)x.sectors.size() * (x.channels == 2 ? 2016 : 4032) / x.rate;
            fleaf(strfmt("x%d", (int)i), strfmt("%s %02d", T("channel", "канал"), x.chan), strfmt("%.1f %s", secs, T("s", "с")), K_XA, (int)i);
        }
    }
    // 15.11.2026 (S65, the audit's A7): the game's tables are rows of Game tables only (they were here too, under the program and
    // the stage files: Texts, Items, Door scenes, Codes, Dinosaurs of the stage); a click on the file still opens its first table
    // (S141: those files are one row, the line "Its tables: Game tables" its tip)
    if (c.container && !c.uploads.empty() && (f.cat == "screens" || f.cat == "items")) {
        bool vclicked = false;
        const bool vop = branch("vr", T("Video memory", "Видеопамять"), "", is(K_VRAM, -1, -1), &vclicked, true);
        if (vclicked) pick(K_VRAM, -1, -1);
        if (ImGui::BeginPopup(ctx_id("vr").c_str())) { export_menu(req); ImGui::EndPopup(); }
        if (vop) {
            for (size_t i = 0; i < c.uploads.size(); i++) {
                const Upload& u = c.uploads[i];
                if (u.type == 2) continue;   // палитры
                fleaf(strfmt("u%d", (int)i), strfmt("%d,%d", u.x, u.y), strfmt("%dx%d", u.w, u.h), K_UPLOAD, (int)i);
            }
            ImGui::TreePop();
        }
    }
    ImGui::TreePop();
    ImGui::PopID();
}

// 08.11.2026 (STUDIO plan item 23, the Room view, its first part; PLAN_43_ROOM.md 1-2): the left column - Library (the tree) or
// Room (the Outliner of one room). The sheets stay as they are: a row of the Outliner opens its sheet with its object picked, and
// in the 3D view of Enemies, Items and Placed pieces a click on any model picks it in its own sheet (viewport_edit)
void App::left_column() {
    // 08.11.2026 (S22a): the Room tab's row under the mouse (set as it is drawn); (S22e) else the Script drawer's line under the
    // mouse the frame before (the drawer is drawn after the view)
    list_hov_ = -1;
    room_list_k_ = rd_hov_k_;
    room_list_i_ = rd_hov_i_;
    dz_list_hov_ = rd_hov_key_;
    rd_hov_k_ = rd_hov_i_ = -1;
    rd_hov_key_.clear();
    // 08.11.2026 (S18, D4: "tabs drawn as tabs"): a tab bar, the open tab with an orange line on top (they were two buttons of the
    // colour of every button). A click on a tab - that tab; room_tab_ set by the studio itself - the bar takes it the next frame.
    // 11.11.2026 (S37r): a third tab, Map - the Room map. It comes up with the map, whatever brought it (the tab, Ctrl+M, Room map
    // on Doors, a pick of an arrival back to the map) and goes with it (a room opened on it: Room; else the tab of what came up)
    map_list_hov_ = -1;
    if (disc_.is_open() && !ImGui::GetIO().WantTextInput && ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_M)) map_open();
    const bool on_map = (!sel_.f && sel_folder_ == kPageMap) || (door_pick_.on && door_pick_.map);
    if (on_map != map_page_was_) {
        map_page_was_ = on_map;
        map_tab_ = on_map;
    }
    const int want = map_tab_ ? 2 : room_tab_ ? 1 : 0;
    if (ImGui::BeginTabBar("##lrtabs", ImGuiTabBarFlags_DrawSelectedOverline)) {   // ImGui 1.92 draws the line only with this flag
        int now = -1;
        auto tab = [&](int k, const char* label, const char* tip) {
            ImGuiTabItemFlags fl = 0;
            if (want == k && ltab_shown_ != k) {   // the studio's own: the bar takes it the next frame
                fl = ImGuiTabItemFlags_SetSelected;
                ltab_asked_ |= 1 << k;
            }
            if (ImGui::BeginTabItem(label, nullptr, fl)) {
                now = k;
                ImGui::EndTabItem();
            }
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ltab_rect_[k][0] = a.x;
            ltab_rect_[k][1] = a.y;
            ltab_rect_[k][2] = b.x;
            ltab_rect_[k][3] = b.y;
            if (tip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        };
        tab(0, T("Library###ltab", "Библиотека###ltab"), nullptr);
        tab(1, T("Room###rtab", "Комната###rtab"), "The room: everything in it by kind; a click picks it in the view");
        tab(2, T("Map###mtab", "Карта###mtab"),
            T("The Room map (Ctrl+M): every room of the game on the game's map; a click on a room opens it",
              "Карта комнат (Ctrl+M): все комнаты игры на её карте; щелчок по комнате открывает её"));
        ImGui::EndTabBar();
        if (now >= 0 && now != ltab_shown_) {
            const bool asked = (ltab_asked_ >> now) & 1;
            ltab_shown_ = now;
            ltab_asked_ = 0;
            if (!asked) {   // a click on a tab
                if (now == 2) map_open();
                else {
                    map_tab_ = false;
                    room_tab_ = now == 1;
                }
            }
        }
    }
    if (map_tab_) map_column();
    else if (room_tab_) room_outliner();
    else tree();
}

void App::room_jump(const DiscFile* f, int what, int idx) {
    const Kind k = what == 1 ? K_ITEMS : what == 2 ? K_PIECES : K_ENEMIES;
    if (!(sel_.f == f && sel_.k == k)) {
        if (sel_.f == f) keep_view_next_ = true;   // the same room: the camera stays where it looks
        select(Sel{f, k, -1, -1});
    }
    jump_f_ = f;
    jump_what_ = what;
    jump_idx_ = idx;
}

// 15.11.2026 (S65, the audit's A1: "a room always opens on Actors: a click and a scroll more for every room, the player went to
// Display"): the page a room opens on is the one the last room was on - kept in the settings (ui.room_page) by its name here
static const struct {
    const char* name;
    Kind k;
} kRoomPages[] = {{"actors", K_ENEMIES},  {"items", K_ITEMS},            {"pieces", K_PIECES}, {"doors", K_DOORS},
                  {"zones", K_ZONES},     {"script", K_SCRIPT},          {"cameras", K_CAMS},  {"collision", K_COLL},
                  {"footsteps", K_TRIGS}, {"camera_collision", K_CCOLL}, {"lights", K_LIGHTS}, {"display", K_DISPLAY}};

void App::room_page_note(Kind k) {
    for (const auto& p : kRoomPages) {
        if (p.k != k) continue;
        if (!set_.ui.is_object()) set_.ui = json::object();
        if (set_.ui.contains("room_page") && set_.ui["room_page"].is_string() && set_.ui["room_page"].get<std::string>() == p.name) return;
        set_.ui["room_page"] = p.name;
        save_settings();
        return;
    }
}

// the page kept, where this room has it (a room with no mesh groups has no Display, one with no cameras no Cameras); else Actors
Kind App::room_page_for(const FileContent& c) const {
    if (!room_page_on_ || !set_.ui.is_object() || !set_.ui.contains("room_page") || !set_.ui.at("room_page").is_string()) return K_ENEMIES;
    const std::string want = set_.ui.at("room_page").get<std::string>();
    Kind k = K_ENEMIES;
    for (const auto& p : kRoomPages)
        if (want == p.name) k = p.k;
    const bool has = k == K_DISPLAY  ? !c.room.groups.empty()
                     : k == K_SCRIPT ? !c.room.script_dir.empty()
                     : k == K_CAMS   ? !c.room.cameras.empty()
                     : k == K_COLL   ? c.room.coll.ok
                     : k == K_TRIGS  ? !c.room.triggers.empty()
                     : k == K_LIGHTS ? !c.room.lights.empty()
                                     : true;
    return has ? k : K_ENEMIES;
}

// 08.11.2026 (S22a, D8, PLAN_43): a room picked in Library or on the map - the Room tab with it, its view (S65: the page the last
// room was on, was Actors; its page stays when one of it is up); another file - its first content, as before
void App::room_open(const DiscFile* f) {
    if (!f) return;
    Loaded* L = load(f);
    if (!L || !L->c.is_room) {
        select(first_content(*f));
        return;
    }
    room_tab_ = true;
    room_tab_f_ = f;
    if (sel_.f == f && sel_.k != K_FILE) return;
    select(Sel{f, room_page_for(L->c), -1, -1});
}

// 11.11.2026 (S37r, the player: "take the map out on its own now: I page through every time to get to the map and pick a room on
// it; switching to the map must take fewer steps"): the Map tab - the Room map in the view (map_open: the tab, Ctrl+M) and on the
// left its blocks (the floors of the game's map, the stages 7 to 9, the rooms on no plate) with their rooms. A room's row under the
// mouse lights it on the map; a click opens it as a click on the map does (the Room tab, its page); a block's name opens or closes
// it and puts the map on it (in 3D: builds that level). Find: by the name or the stage-room ("st10d", "1-0d")
void App::map_open() {
    map_tab_ = true;
    if ((!sel_.f && sel_folder_ == kPageMap) || (door_pick_.on && door_pick_.map)) return;   // the map is up already
    pick_folder(kPageMap);
    map_want_ = true;   // read again when opened (a room may have been changed since), as the Library row did
}

void App::map_column() {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##mapfind", T("Find a room", "Найти комнату"), map_find_, sizeof map_find_);
    if (map_rooms_.empty()) {
        ImGui::TextDisabled("%s", T("Reading the rooms...", "Читаю комнаты..."));
        return;
    }
    const std::string q = upper(map_find_);
    const bool probe = mtab_probe_n_ >= 0 && !mtab_probe_.empty();
    ImGui::BeginChild("##maplist");
    for (int bi = 0; bi < (int)map_blocks_.size(); bi++) {
        const MapBlock& b = map_blocks_[bi];
        std::vector<int> rows;
        bool probe_here = false;
        for (int i = 0; i < (int)map_rooms_.size(); i++) {
            const MapRoom& r = map_rooms_[i];
            if (r.block != bi || !r.f) continue;
            if (!q.empty() && r.stem.find(q) == std::string::npos && upper(file_hint(*r.f)).find(q) == std::string::npos) continue;
            rows.push_back(i);
            probe_here = probe_here || r.stem == "ST10D";
        }
        if (rows.empty()) continue;
        if (!q.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        bool clicked = false, bh = false;
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const bool op = branch(("mapblk_" + b.name).c_str(), b.name, strfmt("%d", (int)rows.size()), false, &clicked, false, &bh);
        if (probe && probe_here) {
            mtab_probe_blk_[0] = p0.x;
            mtab_probe_blk_[1] = p0.y;
            mtab_probe_blk_[2] = ImGui::GetItemRectMax().x;
            mtab_probe_blk_[3] = ImGui::GetItemRectMax().y;
        }
        if (bh && !b.tip.empty()) ImGui::SetTooltip("%s", b.tip.c_str());
        if (clicked) {
            if (map_3d_) map_lv_want_ = bi;
            else map_fit_block_ = bi;
        }
        if (!op) continue;
        for (int i : rows) {
            const MapRoom& r = map_rooms_[i];
            auto ci = cache_.find(r.f);
            const bool unsaved = ci != cache_.end() && ci->second->ed.unsaved();
            const ImVec2 r0 = ImGui::GetCursorScreenPos();
            bool h = false;
            if (leaf(("maproom_" + r.stem).c_str(), r.stem + (unsaved ? " *" : ""), file_hint(*r.f), room_tab_f_ == r.f, false, &h)) {
                room_open(r.f);   // as a click on it on the map: the Room tab, its page
                open_req_ = r.f;
            }
            if (h) map_list_hov_ = i;
            if (probe && r.stem == "ST10D") {
                mtab_probe_row_[0] = r0.x;
                mtab_probe_row_[1] = r0.y;
                mtab_probe_row_[2] = ImGui::GetItemRectMax().x;
                mtab_probe_row_[3] = ImGui::GetItemRectMax().y;
            }
        }
        ImGui::TreePop();
    }
    ImGui::EndChild();
}

// --maptab-probe <dir> (11.11.2026, S37r; checks): Ctrl+M - the map and the Map tab; the wheel over it; Find "st10d", its row under
// the mouse - ST10D lit on the map; a click on it - ST10D in the Room tab; Ctrl+M - the map read again, its view as it was; the
// tabs clicked: Library (the map stays up), Map, Room (ST10D's outliner); Ctrl+M on the map - the Map tab; the name of ST10D's
// block - the map on that block. mtab_probe.txt and the pictures 1-7 in <dir>
void App::mtab_probe() {
    if (!snap_path.empty()) return;   // a picture asked: it is taken first
    const fs::path dir = u8path(mtab_probe_);
    const double now = ImGui::GetTime();
    auto log = [&](const std::string& s) { mtab_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "ok   " : "FAIL ") + what);
        if (!ok) mtab_probe_fail_++;
    };
    auto snap = [&](const char* name) { snap_path = path_u8(dir / name); };
    auto next = [&](int k) {
        mtab_probe_n_ = k;
        mtab_probe_t_ = frame_no;
        mtab_probe_s_ = now;
    };
    auto finish = [&] {
        log(strfmt("\n%s: %d FAIL", mtab_probe_fail_ ? "BAD" : "OK", mtab_probe_fail_));
        std::error_code ec;
        fs::create_directories(dir, ec);
        write_text(dir / "mtab_probe.txt", mtab_log_);
        mtab_probe_n_ = -1000;
    };
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - mtab_probe_t_;
    const bool on_map = !sel_.f && sel_folder_ == kPageMap;
    const bool map_done = map_have_ && !map_busy_.load() && !map_ready_.load() && !map_want_ && map_layout_gen_ >= 0 && !map_rooms_.empty();
    auto ctrl_m = [&] {
        if (f == 1) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (f == 2) io.AddKeyEvent(ImGuiKey_M, true);
        if (f == 3) io.AddKeyEvent(ImGuiKey_M, false);
        if (f == 4) io.AddKeyEvent(ImGuiMod_Ctrl, false);
    };
    auto click = [&](float x, float y) {
        if (f >= 1 && f <= 4) io.AddMousePosEvent(x, y);
        if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (f == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (f == 6) io.AddMousePosEvent(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 3);   // then away: the status bar
    };
    auto click_tab = [&](int k) { click((ltab_rect_[k][0] + ltab_rect_[k][2]) * 0.5f, (ltab_rect_[k][1] + ltab_rect_[k][3]) * 0.5f); };
    auto st10d = [&] {
        for (int i = 0; i < (int)map_rooms_.size(); i++)
            if (map_rooms_[i].stem == "ST10D") return i;
        return -1;
    };
    auto wait_map = [&](const char* what) {   // false: not yet (or given up)
        if (map_done) return true;
        if (now - mtab_probe_s_ > 150) {
            check(false, strfmt("%s within 150 s", what));
            finish();
        }
        return false;
    };
    const float row_x = mtab_probe_row_[0] + 34, row_y = (mtab_probe_row_[1] + mtab_probe_row_[3]) * 0.5f;
    switch (mtab_probe_n_) {
    case 0:
        if (!lib_.ready.load() || frame_no < 30) return;
        log("tab probe (S37r): the Map tab");
        check(ltab_shown_ == 0 && !map_tab_ && !on_map, strfmt("at the start: Library (the tab shown %d), no map", ltab_shown_));
        next(1);
        return;
    case 1:   // Ctrl+M: the map and its tab
        ctrl_m();
        if (f < 8) return;
        check(on_map && map_tab_ && ltab_shown_ == 2, strfmt("Ctrl+M: the map up %d, the Map tab wanted %d, the tab shown %d", on_map, map_tab_, ltab_shown_));
        next(2);
        return;
    case 2:   // the map read and put
        if (!wait_map("the map read") || map_zoom_ <= 0 || f < 5) return;
        log(strfmt("  the map read in %.1f s: %d rooms, %d blocks", now - mtab_probe_s_, (int)map_rooms_.size(), (int)map_blocks_.size()));
        next(3);
        return;
    case 3:   // the wheel over the map (a view of the player's own), the picture, Find "st10d"
        if (f >= 1 && f <= 3) io.AddMousePosEvent(map_canvas_[0] + map_canvas_[2] * 0.5f, map_canvas_[1] + map_canvas_[3] * 0.5f);
        if (f == 2) io.AddMouseWheelEvent(0, 2);
        if (f == 5) io.AddMousePosEvent(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 3);
        if (f < 10) return;
        mtab_probe_zoom_[0] = map_zoom_;
        mtab_probe_zoom_[1] = map_off_[0];
        mtab_probe_zoom_[2] = map_off_[1];
        log(strfmt("  the wheel: zoom %.5f, at %.0f, %.0f", map_zoom_, map_off_[0], map_off_[1]));
        snap("1_map_tab.png");
        snprintf(map_find_, sizeof map_find_, "%s", "st10d");
        mtab_probe_row_[0] = mtab_probe_row_[1] = mtab_probe_row_[2] = mtab_probe_row_[3] = 0;
        next(4);
        return;
    case 4: {   // its row under the mouse: ST10D lit on the map
        if (f < 3) return;
        if (f <= 7) io.AddMousePosEvent(row_x, row_y);
        if (f < 10) return;
        const int i = st10d();
        check(mtab_probe_row_[3] > mtab_probe_row_[1] && i >= 0 && map_list_hov_ == i,
              strfmt("Find \"st10d\": its row at %.0f, %.0f; under the mouse - the room lit on the map %d (ST10D %d)", row_x, row_y, map_list_hov_, i));
        snap("2_row_lit.png");
        next(5);
        return;
    }
    case 5:   // a click on it: ST10D in the Room tab
        click(row_x, row_y);
        if (f < 20) return;
        check(sel_.f && sel_.f->stem == "ST10D" && room_tab_ && !map_tab_ && ltab_shown_ == 1,
              strfmt("a click on it: %s open, the Room tab wanted %d, the tab shown %d, the Map tab %d", sel_.f ? sel_.f->stem.c_str() : "nothing",
                     room_tab_, ltab_shown_, map_tab_));
        snap("3_room.png");
        next(6);
        return;
    case 6:   // Ctrl+M from the room: the map read again, its view as the player left it
        ctrl_m();
        if (f < 8 || !wait_map("the map read again")) return;
        check(on_map && map_tab_ && ltab_shown_ == 2, strfmt("Ctrl+M from the room: the map up %d, the Map tab wanted %d, the tab shown %d", on_map, map_tab_, ltab_shown_));
        check(map_zoom_ == mtab_probe_zoom_[0] && map_off_[0] == mtab_probe_zoom_[1] && map_off_[1] == mtab_probe_zoom_[2],
              strfmt("read again: the view as it was (zoom %.5f, was %.5f; at %.0f, %.0f, was %.0f, %.0f)", map_zoom_, mtab_probe_zoom_[0], map_off_[0],
                     map_off_[1], mtab_probe_zoom_[1], mtab_probe_zoom_[2]));
        snap("4_map_again.png");
        next(7);
        return;
    case 7:   // the Library tab: the tree; the map stays up
        click_tab(0);
        if (f < 12) return;
        check(ltab_shown_ == 0 && !map_tab_ && !room_tab_ && on_map,
              strfmt("Library clicked: the tab shown %d, the Map tab %d, the Room tab %d; the map stays up %d", ltab_shown_, map_tab_, room_tab_, on_map));
        snap("5_library.png");
        next(8);
        return;
    case 8:   // the Map tab
        click_tab(2);
        if (f < 12) return;
        check(ltab_shown_ == 2 && map_tab_ && on_map, strfmt("Map clicked: the tab shown %d, wanted %d, the map up %d", ltab_shown_, map_tab_, on_map));
        next(9);
        return;
    case 9:   // the Room tab: ST10D's outliner; the map stays up
        click_tab(1);
        if (f < 12) return;
        check(ltab_shown_ == 1 && room_tab_ && !map_tab_ && on_map && room_tab_f_ && room_tab_f_->stem == "ST10D",
              strfmt("Room clicked: the tab shown %d, the Room tab %d of %s; the map stays up %d", ltab_shown_, room_tab_,
                     room_tab_f_ ? room_tab_f_->stem.c_str() : "none", on_map));
        snap("6_room_tab.png");
        map_find_[0] = 0;
        next(10);
        return;
    case 10:   // Ctrl+M on the map: the tab only
        ctrl_m();
        if (f < 8) return;
        check(map_tab_ && ltab_shown_ == 2 && on_map, strfmt("Ctrl+M on the map: the Map tab wanted %d, the tab shown %d", map_tab_, ltab_shown_));
        next(11);
        return;
    case 11: {   // the name of ST10D's block: the map on that block
        click(mtab_probe_blk_[0] + 34, (mtab_probe_blk_[1] + mtab_probe_blk_[3]) * 0.5f);
        if (f < 14) return;
        const int i = st10d();
        const int bi = i >= 0 ? map_rooms_[i].block : -1;
        bool in = false;
        std::string name = "none";
        if (bi >= 0 && bi < (int)map_blocks_.size()) {
            const MapBlock& b = map_blocks_[bi];
            name = b.name;
            const float cx = map_canvas_[0] + map_off_[0] + (b.box[0] + b.box[2]) * 0.5f * map_zoom_;
            const float cy = map_canvas_[1] + map_off_[1] + (b.box[1] + b.box[3]) * 0.5f * map_zoom_;
            in = cx > map_canvas_[0] && cx < map_canvas_[0] + map_canvas_[2] && cy > map_canvas_[1] && cy < map_canvas_[1] + map_canvas_[3];
        }
        check(mtab_probe_blk_[3] > mtab_probe_blk_[1] && map_zoom_ != mtab_probe_zoom_[0] && in,
              strfmt("the name of ST10D's block (%s) clicked: the map on it - zoom %.5f (was %.5f), its middle in the page %d", name.c_str(), map_zoom_,
                     mtab_probe_zoom_[0], in));
        snap("7_block.png");
        next(12);
        return;
    }
    case 12:
        if (f < 3) return;
        finish();
        return;
    }
}

// 08.11.2026 (S22a, D8: "the room is edited in the Room tab only"; PLAN_43 S2-S4): the Room tab - the one list of the room. Actors,
// Items, Placed pieces, Doors, Zones: the name of a kind opens its page (its panel: the inspector of its pick), the arrow its list; a
// thing's row picks it in the view (Ctrl, Shift as the lists'; the removed ones and the pieces of another state dim - a click picks
// one for Restore); the eye of a kind - its marks in the view of the other pages (dim, the one under the mouse yellow). The rest of
// the room (Cameras, Collision, Footsteps, Display, Texts, Script, Textures) - a row opens its page. Right click on a row: its Export
void App::room_outliner() {
    if (sel_.f)
        if (Loaded* LS = load(sel_.f))
            if (LS->c.is_room) room_tab_f_ = sel_.f;
    Loaded* L = room_tab_f_ ? load(room_tab_f_) : nullptr;
    if (!L || !L->c.is_room) {
        ImGui::TextDisabled("%s", T("Pick a room in Library or on the Map", "Выбери комнату в библиотеке или на карте"));
        return;
    }
    const DiscFile* f = room_tab_f_;
    FileContent& c = L->c;
    ensure_placement(*L);
    ensure_edit(*L);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(f->stem.c_str());
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("###rfind", T("Find", "Найти"), room_find_, sizeof room_find_);
    const std::wstring q = lowerw(room_find_);
    auto match = [&](const std::string& s) { return q.empty() || lowerw(s).find(q) != std::wstring::npos; };
    ImGui::BeginChild("routl");
    const ImVec4 dim = ImGui::GetStyle().Colors[ImGuiCol_TextDisabled];
    auto count = [&](int n) {   // the number on the right of a row
        const std::string t = strfmt("%d", n);
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(t.c_str()).x));
        ImGui::TextColored(dim, "%s", t.c_str());
    };
    // (S22b) 5 lights, 6 effects and sounds: the Script's; (S22c) 7 cameras, 8 collision, 9 footsteps; (S22g) 10 camera collision
    // (S32) 11 the light sources (lights.json)
    static const Kind kinds[12] = {K_ENEMIES, K_ITEMS, K_PIECES, K_DOORS, K_ZONES, K_SCRIPT, K_SCRIPT, K_CAMS, K_COLL, K_TRIGS, K_CCOLL, K_LIGHTS};
    static const char* parts[12] = {"enemies", "items", "script", "doors", "zones", "script", "script", "cameras", "collision", "footsteps", "",
                                    "lights"};
    int open_kind = -1;
    for (int k = 0; k < 12; k++)
        if (k != 5 && k != 6 && sel_.f == f && sel_.k == kinds[k]) open_kind = k;
    // 08.11.2026 (S22d, PLAN_43 S8): the list of the "+" of a kind - one at the floor the view's middle looks at once its page is up
    // (an enemy or an item then follows the mouse until a click); the eyes after Show only this
    auto plus_items = [&](int kind) { room_plus_items(*L, kind); };
    auto eyes_changed = [&]() {
        if (open_kind >= 0 && open_kind <= 2)   // (the pages of doors and zones draw them again by themselves)
            if (Loaded* LP = load(sel_.f)) placement_lines(*LP, open_kind);
    };
    // a kind's row: its name opens its page, the arrow its list; its count and its eye on the right. true - open (TreePop after it)
    auto head = [&](int kind, const char* en, const char* ru, int n) {
        if (!q.empty() || room_open_kind_ == kind) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        // the zones, the effects and sounds (many), (S22c) the cameras, the collision, the footsteps shut at first
        else ImGui::SetNextItemOpen(kind < 7 && kind != 4 && kind != 6, ImGuiCond_Once);
        if (room_open_kind_ == kind) room_open_kind_ = -1;
        const bool here = open_kind == kind;
        // 08.11.2026 (S22f): ImGui 1.92 gives the tree node's AllowOverlap to its button only, not to the item: without this its
        // IsItemClicked fired under the eye and the "+" too, opened the kind's page, and the eye there (disabled) lost the click
        ImGui::SetNextItemAllowOverlap();
        const bool op = ImGui::TreeNodeEx(strfmt("##rk%d", kind).c_str(),
                                          ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_OpenOnArrow |
                                              ImGuiTreeNodeFlags_OpenOnDoubleClick | (here ? ImGuiTreeNodeFlags_Selected : 0),
                                          "%s", T(en, ru));
        const ImVec2 row0 = ImGui::GetItemRectMin(), row1 = ImGui::GetItemRectMax();   // (S22d) the row: its "+" while the mouse is on it
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen() && !here && !(sel_.f == f && sel_.k == kinds[kind])) {
            if (sel_.f == f) keep_view_next_ = true;   // the same room: the camera stays where it looks
            select(Sel{f, kinds[kind], -1, -1});
        }
        const bool can_add = kind != 2;   // (placed pieces come from Library)
        // (S22d) right click on a kind: Add (its "+"), Pick all (actors, items, placed pieces), Show only this, Export
        if (ra_open_ == 100 + kind) {   // (--room-add-probe) its right click
            ImGui::OpenPopup(strfmt("##rkx%d", kind).c_str());
            ra_open_ = -1;
        }
        if (ImGui::BeginPopupContextItem(strfmt("##rkx%d", kind).c_str())) {
            if (can_add && ImGui::BeginMenu("Add")) {
                plus_items(kind);
                ImGui::EndMenu();
            }
            if (kind <= 2 && ImGui::MenuItem("Pick all", "Ctrl+A")) {
                RoomAdd a;
                a.k = kinds[kind];
                a.act = 'A';
                room_add_ask(*L, a);
            }
            if (ImGui::MenuItem(room_solo_k_ == kind ? "Show all again" : "Show only this", "Ctrl+click the eye")) {
                room_solo(kind);
                eyes_changed();
            }
            if (*parts[kind]) {   // (S22g) the camera collision is its OBJ file (the page's panel names it), no export of its own
                ImGui::Separator();
                ExportReq r;
                r.label = f->stem + ": " + parts[kind];
                r.files.push_back(f);
                r.room_part = parts[kind];
                export_menu(r);
            }
            ImGui::EndPopup();
        }
        const std::string t = strfmt("%d", n);
        const float ew = ImGui::GetFontSize(), gap = 6.0f;
        ImGui::SameLine();
        const float cx = ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(t.c_str()).x - gap - ew);
        const std::string pid = strfmt("##rkadd%d", kind);
        const bool probe_open = ra_open_ == kind;   // (--room-add-probe) its "+"
        // (08.11.2026, S22f, the crawl: the "+" pressed is the active item, IsWindowHovered() then says no - the "+" went away
        // under the mouse before its release and never opened its list)
        if (can_add && (probe_open || ImGui::IsPopupOpen(pid.c_str()) ||
                        (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(row0, row1)))) {
            const float pw = ImGui::CalcTextSize("+").x + ImGui::GetStyle().FramePadding.x * 2;
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), cx - gap - pw));
            if (ImGui::SmallButton(strfmt("+##rka%d", kind).c_str()) || probe_open) ImGui::OpenPopup(pid.c_str());
            if (probe_open) ra_open_ = -1;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", kind <= 1 ? "Add one: it follows the mouse in the view until a click" : "Add one at the middle of the view");
            ImGui::SameLine();
            if (ImGui::BeginPopup(pid.c_str())) {
                plus_items(kind);
                ImGui::EndPopup();
            }
        }
        ImGui::SetCursorPosX(cx);
        ImGui::TextColored(dim, "%s", t.c_str());
        ImGui::SameLine(0, gap);
        bool v = here || room_layer_[kind];   // its own page shows its marks anyway
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(1, 0));
        ImGui::BeginDisabled(here);
        if (checkbox(strfmt("##rke%d", kind).c_str(), &v) && !here) {
            if (ImGui::GetIO().KeyCtrl) room_solo(kind);   // (S22d) Ctrl+click: this layer alone; again - the eyes as they were
            else {
                room_layer_[kind] = v;
                room_solo_k_ = -1;
            }
            eyes_changed();
        }
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", here ? "Its page shows its marks" : "Its marks in the view of the other pages. Ctrl+click: only these");
        return op;
    };
    // a kind's things: a row picks it in the view (its page opened); the mouse over a row - its mark yellow there
    auto objects = [&](int what, const char* en, const char* ru) {
        const json& arr = what == 1 ? L->ed.items : what == 2 ? L->ed.pieces : L->ed.enemies;
        const std::vector<char> live = room_live(*L, what);
        const std::vector<std::string> titles = entry_titles(*L, arr, what);
        std::vector<int> rows, shown;
        int n = 0;
        for (int i = 0; i < (int)arr.size(); i++) {
            if (what == 2 && !(arr[i].value("placed", false) && arr[i].value("lead", i) == i)) continue;
            rows.push_back(i);
            n += arr[i].value("removed", false) ? 0 : 1;
            if (match(titles[i]) || match(en)) shown.push_back(i);
        }
        if (what == 2 && rows.empty()) return;   // no placed pieces: no row (as in Library before)
        if (!q.empty() && shown.empty()) return;
        if (!head(what, en, ru, n)) return;
        const bool mine = open_kind == what && edit_file_ == f && edit_items_ == what;
        const StoryNow* sn = what == 2 ? &story_of(*L) : nullptr;   // 13.11.2026 (S49): what the story does to the pieces' slots
        for (int i : shown) {
            ImGui::PushID(i);
            const bool on = mine && picked(i);
            if (!live[i]) ImGui::PushStyleColor(ImGuiCol_Text, dim);
            if (ImGui::Selectable(titles[i].empty() ? "?" : titles[i].c_str(), on)) room_row_click(*L, what, i);
            if (!live[i]) ImGui::PopStyleColor();
            bool tag_hov = false;
            if (sn) {   // on the right of the row: never seen, or what the story does to its slot (English only, the player's 13.11)
                const int sl = arr[i].value("slot", -1);
                const std::string lab = room_dyn_slot_label(sn->dyn, sl);
                if (!lab.empty()) {
                    const std::string t = lab == "never" ? std::string("never seen") : lab;
                    const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax(), ts = ImGui::CalcTextSize(t.c_str());
                    const float x = r1.x - ts.x - ImGui::GetStyle().FramePadding.x;
                    const ImU32 c = story_tag_color(lab);
                    ImGui::GetWindowDrawList()->AddText(ImVec2(x, r0.y), c ? c : ImGui::GetColorU32(ImGuiCol_TextDisabled), t.c_str());
                    if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(ImVec2(x - 2, r0.y), r1)) {
                        tag_hov = true;
                        ImGui::SetTooltip("%s", room_dyn_slot_words(sn->dyn, sl).c_str());
                    }
                }
            }
            if (ImGui::IsItemHovered()) {
                if (open_kind == what) list_hov_ = i;
                else {
                    room_list_k_ = what;
                    room_list_i_ = i;
                }
                if (!live[i] && !tag_hov)
                    ImGui::SetTooltip("%s", arr[i].value("removed", false) ? "Removed: not in the game. Pick it: Restore brings it back."
                                                                         : "Not in the state of the room the view shows");
            }
            if (on && i == edit_sel_) {   // a pick made in the view: its row shown once
                const std::string seen = strfmt("%s/%d/%d", f->stem.c_str(), what, i);
                if (room_seen_ != seen) {
                    if (!ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.5f);
                    room_seen_ = seen;
                }
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    };
    // the room's doors, zones (3, 4), lights, effects and sounds (5, 6; S22b): lines of its script as the Script says them; a row
    // picks it (the page of its door or zone opened; Script for the others)
    auto lines_of = [&](int kind) {
        const bool dz = kind <= 4, doors = kind == 3;
        // (S65, the audit's A4) "Light moves (script)" was "Lights": the script's lines that move a lamp, not the Light sources
        static const char* names[4] = {"Doors", "Zones", "Light moves (script)", "Effects and sounds"};
        const char* en = names[kind - 3];
        std::vector<DzRow> rows;
        const bool ok = dz ? dz_titles(*L, doors, rows) : sl_titles(*L, kind, rows);
        const int n = (ok || !dz) ? (int)rows.size() : (int)(doors ? L->doors.size() : L->zones.size());
        if (n == 0) return;
        std::vector<int> shown;
        for (int r = 0; r < (int)rows.size(); r++)
            if (match(rows[r].title) || match(en)) shown.push_back(r);
        if (!q.empty() && shown.empty()) return;
        if (!head(kind, en, kind == 3 ? "Двери" : kind == 4 ? "Зоны" : en, n)) return;
        if (!ok) ImGui::TextDisabled("%s", "The room's script does not read: fix it in Script (Text).");
        const bool page = open_kind == kind, scr = sel_.f == f && sel_.k == K_SCRIPT;
        for (int r : shown) {
            const DzRow& w = rows[r];
            ImGui::PushID(r);
            const bool on = dz ? page && dz_room_ == f->stem && w.key == dz_key_ : scr && L->ed.scn_sel == w.key;
            if (ImGui::Selectable(w.title.c_str(), on)) {
                if (dz) room_pick_dz(*L, doors, w.key);
                else room_pick_line(*L, w.key);
            }
            if (ImGui::IsItemHovered()) {
                if (page) dz_list_hov_ = w.key;
                else {
                    room_list_k_ = kind;
                    room_list_i_ = w.atom;
                }
            }
            if (on) {
                const std::string seen = f->stem + "/" + std::to_string(kind) + "/" + w.key;
                if (room_seen_ != seen) {
                    if (!ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.5f);
                    room_seen_ = seen;
                }
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    };
    // 08.11.2026 (S22c, PLAN_43 S7): the cameras (7: the fixed cameras' views, then the event shots - lines of the Script), the
    // collision (8: floors, then walls) and the footsteps (9: zones); a row picks it on its page (a shot: Script with its line)
    auto layer_of = [&](int kind) {
        // (S22g) 10: the camera collision - its parts (D13: new rows in English only)
        static const char* names[5][2] = {{"Cameras", "Камеры"}, {"Collision", "Коллизия"}, {"Footsteps", "Звук шагов"},
                                          {"Camera collision", "Camera collision"}, {"Light sources", "Light sources"}};   // (S32) 11
        const char* en = names[kind - 7][0];
        const char* ru = names[kind - 7][1];
        if (kind == 7 ? c.room.cameras.empty() : kind == 8 ? !c.room.coll.ok : kind == 9 ? c.room.triggers.empty() : kind == 11 ? c.room.lights.empty() : false)
            return;
        std::vector<DzRow> rows;
        layer_rows(*L, kind, rows);
        const bool name = match(en) || match(ru);
        std::vector<int> shown;
        for (int r = 0; r < (int)rows.size(); r++)
            if (name || match(rows[r].title)) shown.push_back(r);
        // 13.11.2026 (S54, the player: "remove the duplicates of these players of cutscenes, leave only one"): the Scenes under
        // Cameras (S22f) went - the cutscenes play in Display's Script (its list, the timeline at the bottom)
        if (!q.empty() && shown.empty() && !name) return;
        if (!head(kind, en, ru, (int)rows.size())) return;
        for (int r : shown) {
            const DzRow& w = rows[r];
            const bool shot = !w.key.empty();
            ImGui::PushID(r);
            // (S99) a camera on Edit Mesh: the one its Original looks through
            const bool on = shot ? sel_.f == f && sel_.k == K_SCRIPT && L->ed.scn_sel == w.key
                                 : (open_kind == kind || (kind == 7 && sel_.f == f && sel_.k == K_DISPLAY)) && layer_sel(*L, kind, w.atom);
            if (w.dim) ImGui::PushStyleColor(ImGuiCol_Text, dim);
            if (ImGui::Selectable(w.title.c_str(), on)) {
                if (shot) room_pick_line(*L, w.key);
                else layer_pick(*L, kind, w.atom);
            }
            if (w.dim) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) {
                if (open_kind != kind || shot) {   // its mark yellow in the view of another page
                    room_list_k_ = kind;
                    room_list_i_ = w.atom;
                }
                if (w.dim) ImGui::SetTooltip("%s", "Off");
            }
            if (on) {
                const std::string seen = f->stem + "/" + std::to_string(kind) + "/" + (shot ? w.key : std::to_string(w.atom));
                if (room_seen_ != seen) {
                    if (!ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.5f);
                    room_seen_ = seen;
                }
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    };
    // the pages of the room with no list of their own (Display, Texts, Script): a row opens its page; right click - its
    // Export. 15.11.2026 (S65, the audit's A1): Display is the first row of the tab (was the 13th, under the twelve lists)
    auto sheet = [&](const char* id, const char* en, const char* ru, Kind k, int a, int n, const char* part) {
        if (!match(en) && !match(ru)) return;
        ImGui::PushID(id);
        // 08.11.2026 (S22e, D8): Texts - All texts with this room's texts only (its own sheet while they hold unsaved edits: All
        // texts shows the saved ones)
        const bool all = k == K_TEXTS;   // 16.11.2026 (S71): also while its texts are not saved (All texts shows them: texts_live_sync)
        const bool on = all ? !sel_.f && sel_folder_ == kPageTexts && tx_room_ == f->stem : sel_.f == f && sel_.k == k;
        ImGui::Indent(ImGui::GetTreeNodeToLabelSpacing());
        if (ImGui::Selectable(T(en, ru), on)) {
            if (all) texts_room(f);
            else {
                // (08.11.2026, S22f audit: only when the pick changes - a flag no build takes kept the view of this room for the next one)
                const Sel s{f, k, a, -1};
                if (sel_.f == f && k != K_MESH && !(s == sel_)) keep_view_next_ = true;
                select(s);
            }
        }
        if (k == K_TEXTS && ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "All texts: this room's");
        if (part && ImGui::BeginPopupContextItem("##rsx")) {
            ExportReq r;
            r.label = f->stem + ": " + part;
            r.files.push_back(f);
            r.room_part = part;
            export_menu(r);
            ImGui::EndPopup();
        }
        if (n >= 0) count(n);
        ImGui::Unindent(ImGui::GetTreeNodeToLabelSpacing());
        ImGui::PopID();
    };
    // 16.11.2026 (S74, the player with a shot of this row: "Change the name from Display to Edit Mesh"): the page's name in the
    // studio's window is Edit Mesh - this row, the header, the History's steps, the buttons and the hints that name it. In the
    // code, in the keys (--item display, ui.room_page) and on the disk (RoomBake\display) it stays display
    if (!c.room.groups.empty()) sheet("rs", "Edit Mesh", "Показ", K_DISPLAY, -1, -1, nullptr);
    objects(0, "Actors", "Враги");   // 08.11.2026 (S16, D6): Gail, Rick, scene actors too
    objects(1, "Items", "Предметы");
    objects(2, "Placed pieces", "Поставленные куски");
    for (int k = 3; k <= 6; k++) lines_of(k);
    for (int k = 7; k <= 11; k++) layer_of(k);   // 08.11.2026 (S22c; S22g: 10 the camera collision; S32: 11 the light sources)
    if (!c.room.strings.empty()) sheet("rt", "Texts", "Тексты", K_TEXTS, -1, (int)c.room.strings.size(), "texts");
    if (!c.room.script_dir.empty()) sheet("rx", "Script", "Скрипт", K_SCRIPT, -1, -1, "script");
    // 15.12.2026 (S140, the audit 15.12 A2; the player: "Group A"): Textures - the room's own textures, the grid of Library > Rooms
    // > the room > Textures (it was only there, and a room opened from Library comes to this tab); a click on one, then Replace...
    // at the top; right click - their Export. (S141: the room's body with them - Room body went: with no texture picked Replace...
    // takes the room's model; the row is there with none of its own too; Library's row of the room shows the same page)
    auto textures_row = [&](int part) {
        if (!match("Textures") && !match("Текстуры")) return;
        const std::vector<int> own = owned_crops(*L, f, part);
        const auto& cr = part_crops(*L, part);
        const std::string tdir = tex_dir(f, part);
        auto all_req = [&] {
            ExportReq r;
            r.label = T("Textures", "Текстуры");
            for (int k : own) r.textures.push_back({tdir, cr[(size_t)k]});
            return r;
        };
        ImGui::PushID("rtx");
        const bool on = sel_.f == f && sel_.k == K_PTEX && sel_.a == part;
        ImGui::Indent(ImGui::GetTreeNodeToLabelSpacing());
        if (ImGui::Selectable(T("Textures", "Текстуры"), on)) {
            const Sel s{f, K_PTEX, part, -1};
            if (sel_.f == f && !(s == sel_)) keep_view_next_ = true;
            select(s);
            pick_req_ = all_req();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "The room with its textures: click one, then Replace... at the top\n(none clicked: Replace... takes the room's model)");
        if (ImGui::BeginPopupContextItem("##rsx")) {
            export_menu(all_req());
            ImGui::EndPopup();
        }
        count((int)own.size());
        ImGui::Unindent(ImGui::GetTreeNodeToLabelSpacing());
        ImGui::PopID();
    };
    for (size_t i = 0; i < c.meshes.size(); i++)
        if (c.meshes[i].kind == "room") {
            textures_row(10000 + (int)i);
            break;
        }
    ImGui::EndChild();
}

// --room-probe <dir> (checks; --select STxx --item enemies): the Room tab and its counts against the sheets' lists, a row of the
// Outliner opens its sheet with its object picked, a click on a model of an enemy, an item and a placed piece picks it in its own
// sheet (edit_model_click at a point of the model the view shows); room_probe.txt and studio shots in <dir>
void App::room_probe(Loaded& L, int what) {
    const fs::path dir = u8path(room_probe_);
    auto line = [&](const std::string& s) { room_log_ += s + "\n"; };
    const int n = ++room_probe_n_;
    static int want_what = -1, want_idx = -1;
    static const char* kn[3] = {"Enemies", "Items", "Placed pieces"};
    auto check = [&](const std::string& how) {
        const Kind k = want_what == 1 ? K_ITEMS : want_what == 2 ? K_PIECES : K_ENEMIES;
        const bool ok = sel_.k == k && what == want_what && edit_sel_ == want_idx && edit_group_.empty();
        line(strfmt("%s: sheet %s, picked %d (want %s %d: %s)", how.c_str(), what >= 0 && what < 3 ? kn[what] : "?", edit_sel_,
                    want_what >= 0 && want_what < 3 ? kn[want_what] : "?", want_idx, ok ? "ok" : "BAD"));
    };
    // a point of a model of that kind the view shows: the middle of one of its triangles that a ray from there meets first
    auto model_at = [&](int kind, int& owner, float& sx, float& sy) {
        int tried = 0;
        for (size_t t = 0; t < pick_tris_.size() && tried < 4000; t++) {
            const PickTri& q = pick_tris_[t];
            if (q.owner < 0 || !(q.kind == kind || (kind == 2 && q.kind == 3))) continue;
            const float c[3] = {q.a[0] + (q.e1[0] + q.e2[0]) / 3, q.a[1] + (q.e1[1] + q.e2[1]) / 3, q.a[2] + (q.e1[2] + q.e2[2]) / 3};
            if (!v3d_.project(c[0], c[1], c[2], sx, sy) || sx < 4 || sy < 4 || sx > v3d_.view_w() - 4 || sy > v3d_.view_h() - 4) continue;
            tried++;
            MeshHit h;
            if (mesh_pick(L, sx, sy, h, false) && h.owner == q.owner && (h.kind == q.kind || (kind == 2 && (h.kind == 2 || h.kind == 3)))) {
                owner = q.owner;
                return true;
            }
        }
        return false;
    };
    auto click = [&](int kind, const char* name, int to) {
        int owner = -1;
        float sx = 0, sy = 0;
        if (!model_at(kind, owner, sx, sy)) {
            line(strfmt("a click on %s: none the view shows (not checked)", name));
            want_what = -1;
            return;
        }
        want_what = to;
        want_idx = owner;
        line(strfmt("a click on %s %d at (%.0f %.0f) in %s", name, owner, sx, sy, kn[what]));
        edit_model_click(L, what, sx, sy);
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        room_tab_ = true;
    }
    if (n == 40) {
        auto live = [](const json& a) { int k = 0; for (auto& e : a) k += !e.value("removed", false); return k; };
        int np = 0;
        for (int i = 0; i < (int)L.ed.pieces.size(); i++) np += L.ed.pieces[i].value("placed", false) && L.ed.pieces[i].value("lead", i) == i ? 1 : 0;
        line(strfmt("room %s: the Room tab %s, the room in it %s; enemies %d, items %d, placed pieces %d (the sheets' counts)", L.c.file->stem.c_str(),
                    room_tab_ ? "on" : "OFF", room_tab_f_ == L.c.file ? "this one, ok" : "BAD", live(L.ed.enemies), live(L.ed.items), np));
        snap_path = path_u8(dir / "1_room_tab.png");
        {   // 08.11.2026 (S22c): the Cameras, Collision and Footsteps groups of the Room tab (their eyes off at first)
            std::vector<DzRow> r7, r8, r9;
            layer_rows(L, 7, r7);
            layer_rows(L, 8, r8);
            layer_rows(L, 9, r9);
            int shots = 0, walls = 0;
            for (const DzRow& w : r7) shots += w.key.empty() ? 0 : 1;
            for (const DzRow& w : r8) walls += w.atom >= (1 << 20) ? 1 : 0;
            const bool off = !room_layer_[7] && !room_layer_[8] && !room_layer_[9];
            line(strfmt("the Room tab's Cameras %d (views %d, event shots %d), Collision %d (floors %d, walls %d), Footsteps %d; their eyes %s",
                        (int)r7.size(), (int)r7.size() - shots, shots, (int)r8.size(), (int)r8.size() - walls, walls, (int)r9.size(),
                        off ? "off, ok" : "ON (want off)"));
        }
        int first = -1;
        for (int i = 0; i < (int)L.ed.items.size() && first < 0; i++)
            if (!L.ed.items[i].value("removed", false)) first = i;
        if (first >= 0) {
            want_what = 1;
            want_idx = first;
            line(strfmt("the Outliner's row Items / %d", first));
            room_jump(L.c.file, 1, first);
        }
    }
    if (n == 50 && want_what >= 0) check("  then");
    if (n == 52) click(4, "an enemy's model", 0);
    if (n == 62 && want_what >= 0) {
        check("  then");
        snap_path = path_u8(dir / "2_enemy_clicked.png");
    }
    if (n == 64) click(2, "an item's model", 1);
    if (n == 74 && want_what >= 0) check("  then");
    if (n == 76) click(1, "a placed piece", 2);
    if (n == 86 && want_what >= 0) {
        check("  then");
        snap_path = path_u8(dir / "3_piece_clicked.png");
    }
    if (n == 90) {
        if (FILE* t = fopen(path_u8(dir / "room_probe.txt").c_str(), "w")) {
            fputs(room_log_.c_str(), t);
            fclose(t);
        }
        room_probe_n_ = -1000;
    }
}

}  // namespace dc
