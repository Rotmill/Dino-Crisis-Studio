// 01.11.2026 (STUDIO_REVIEW_1101 4.1): the room's limits as the build counts them - the strip along the bottom of a room
// editor's view (Actors 7/10, Tasks 5/8, Zones 21/28, Item models, Room memory, Free flags) and why Add here takes no more.
// The counts are the build's own: room_placement_structure on a copy of the script with the editors' records (convert.cpp
// runs the same). The room memory is the room block the game loads (0x5D000 bytes; the door model starts at 0x8015D000):
// the block, the models of kinds from other rooms while they fit (species_put), the script past its place (script_install).
// The packed block has no limit of its own: it is the last entry of every room file, and that one may grow.
#include <imgui.h>

#include <cctype>
#include <sstream>

#include "i18n.h"
#include "pieces.h"
#include "placement.h"
#include "scenario.h"
#include "script.h"
#include "script_edit.h"
#include "species.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {
constexpr int kRoomBlock = 0x5D000;
constexpr int kActors = 10, kTasks = 8, kZones = 28, kModels = 32;

// the records without where they stand: a drag counts nothing again (an item's place is its zone and floor)
json lim_key(const json& arr) {
    json k = json::array();
    if (!arr.is_array()) return k;
    for (auto& e : arr) {
        json c = e;
        if (c.is_object())
            for (const char* f : {"x", "y", "z", "rotation", "rx", "ry", "rz", "zone", "floor"}) c.erase(f);
        k.push_back(std::move(c));
    }
    return k;
}

size_t align4(size_t v) { return (v + 3) & ~(size_t)3; }
}  // namespace

App::RoomLimits App::room_limits(Loaded& L, bool now) {
    RoomEdit& E = L.ed;
    // twice a second at most - unless a record came or went (a quick second add must see the first)
    const size_t cheap = E.items.size() + (E.enemies.is_array() ? E.enemies.size() : 0) * 4096 + E.script.size() * 16777216ull;
    if (!now && lim_f_ == L.c.file && frame_no - lim_frame_ < 30 && cheap == lim_cheap_) return lim_;
    lim_frame_ = frame_no;
    lim_cheap_ = cheap;
    json en = enemies_panel(E);
    const bool fr = flags_ready_.load();
    json ek = lim_key(en), ik = lim_key(E.items);
    // 01.11.2026 (review): and what the other rooms on disk hold (the free flags): after a save, a build, a change of packages
    if (lim_f_ == L.c.file && lim_script_ == E.script && lim_en_ == ek && lim_it_ == ik && lim_tx_ == E.texts && lim_fr_ == fr &&
        lim_gen_seen_ == lim_gen_ && ImGui::GetTime() - lim_t_ < 10.0)
        return lim_;
    lim_gen_seen_ = lim_gen_;
    lim_t_ = ImGui::GetTime();
    lim_f_ = L.c.file;
    lim_script_ = E.script;
    lim_en_ = std::move(ek);
    lim_it_ = std::move(ik);
    lim_tx_ = E.texts;
    lim_fr_ = fr;
    RoomLimits r;
    lim_ = r;
    if (L.c.room_block < 0 || L.c.room_block >= (int)L.c.blocks.size()) return lim_;
    const Bytes& blk = L.c.blocks[L.c.room_block].data;
    std::string err;
    ScriptImage im;
    std::vector<ScriptAtom> atoms;
    if (!script_decompose(blk, L.c.room, im, err) || !script_from_text(im, E.script, atoms, err)) {
        lim_.err = "script: " + err;
        return lim_;
    }
    // the records of the editors as the build takes them (the flags of the library; one a new record still lacks: the build's
    // pick from them)
    PlacementCtx ctx;
    ctx.ready = true;
    if (fr) { ctx.used45 = flags45_; ctx.used7 = flags7_; ctx.bits7 = flags_bits7_; ctx.core_item = core_item_b_; }
    else {   // not collected yet: a stand-in for the common box item a new item from nothing is made of (the counts need its size)
        ctx.core_item.assign(44, 0);
        ctx.core_item[0] = 0x28;
        ctx.core_item[2] = 4;
        ctx.core_item[4 + 16] = 4;
        put32(&ctx.core_item[4 + 32], 0x80180000u);
    }
    std::vector<std::string> notes;
    std::vector<std::pair<int, int>> new_slots;
    ctx.new_slots = &new_slots;
    // both, whatever the first says (01.11.2026 review: an enemies error left the items out of every count)
    if (!room_placement_structure(json{{"enemies", en}}, "enemies", atoms, ctx, notes, err)) r.err = "enemies: " + err;
    ctx.new_slots = nullptr;
    err.clear();
    if (!room_placement_structure(json{{"items", E.items}}, "items", atoms, ctx, notes, err))
        r.err += (r.err.empty() ? "items: " : "; items: ") + err;
    std::set<int> slots, zones, models, tasks;
    for (auto& a : atoms) {
        if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
        const int op = a.b[0];
        if (a.b.size() >= 20 && (op == 0x20 || op == 0x59 || op == 0x5B)) slots.insert(a.b[1]);
        if (op == 0x28) {
            zones.insert(a.b[1]);
            if (a.b[2] == 3 && a.b.size() >= 29) tasks.insert(a.b[28]);
            if (a.b[2] == 4 && a.b.size() >= 44) models.insert(a.b[34]);
        }
        if (op == 0x23) models.insert(a.b[1]);
        if (op == 0x01) tasks.insert(a.b[1]);
    }
    auto in = [](const std::set<int>& s, int lo, int hi) { int n = 0; for (int v : s) n += v >= lo && v <= hi; return n; };
    r.actors = in(slots, 0, kActors - 1);
    r.zones = in(zones, 0, kZones - 1);
    r.models = in(models, 0, kModels - 1);
    r.model_slots = models;
    r.tasks = in(tasks, 1, kTasks);
    {   // 01.11.2026 (review UX7): who holds the slots - the panel's records (the game's by their place in the script, new ones by
        // the slot the build gave them), the scenario's lines by their key
        const std::vector<std::string> et = entry_titles(L, en, 0);
        std::map<int64_t, int> by_off;
        for (int i = 0; i < (int)en.size(); i++)
            if (en[i].is_object() && en[i].count("offset") && en[i]["offset"].is_number()) by_off[en[i]["offset"].get<int64_t>()] = i;
        std::map<int, int> by_slot;
        for (auto& [i, s] : new_slots) by_slot[s] = i;
        for (auto& a : atoms) {
            if (a.kind != ScriptAtom::OP || a.b.size() < 20 || (a.b[0] != 0x20 && a.b[0] != 0x59 && a.b[0] != 0x5B) || a.b[1] >= kActors) continue;
            RoomLimits::Holder h;
            h.slot = a.b[1];
            if (a.old >= 0 || a.nid >= 0) h.key = scn_key(a);
            auto it = a.old >= 0 ? by_off.find(a.old) : by_off.end();
            if (it != by_off.end()) h.en = it->second;
            else if (a.old < 0 && a.nid < 0 && by_slot.count(h.slot)) h.en = by_slot[h.slot];
            h.title = h.en >= 0 && h.en < (int)et.size() ? et[h.en] : actor_label(enemy_kind_name(a.b[2]));
            r.holders.push_back(std::move(h));
        }
        std::stable_sort(r.holders.begin(), r.holders.end(), [](const RoomLimits::Holder& x, const RoomLimits::Holder& y) { return x.slot < y.slot; });
    }
    // the room block: the models of kinds from other rooms first (into the block while they fit, else into the memory for
    // mods), then the script past its place - as convert_room_try puts them
    size_t mem = blk.size();
    std::set<std::string> put;
    auto kind_in = [&](const std::string& room, uint32_t mo, uint32_t mt) {
        if (room.empty() || room == L.c.file->stem || !put.insert(strfmt("%s %08X %08X", room.c_str(), mo, mt)).second) return;
        const FileContent* src = side_content(room + ".DAT");
        if (!src) return;
        for (const ActorPart& a : src->actors) {
            if (a.block < 0 || a.block >= (int)src->blocks.size() || src->blocks[a.block].dest + a.model.hdr != mo) continue;
            // the same body in this room wearing the same pictures: its own model, nothing put. 01.11.2026 (4.2.14): in other
            // pictures the model is copied, unless they find no place in this room's video memory - as the view has it (fk_prepare;
            // the scenario's kinds by the look alone)
            fk_prepare(L);
            const auto fd = L.fk_draw.find({room, mo});
            if (fd != L.fk_draw.end() ? fd->second.how == 0 || fd->second.how == 2 : species_own_model(*src, mo, L.c) != 0) return;
            if (align4(mem) + (a.model.end - a.model.hdr) <= (size_t)kRoomBlock) mem = align4(mem) + (a.model.end - a.model.hdr);
            return;
        }
    };
    auto hex = [](const json& s, const char* k) {
        try { return (uint32_t)std::stoul(s.value(k, std::string("0")), nullptr, 16); } catch (...) { return 0u; }
    };
    for (auto& e : en)
        if (e.is_object() && e.count("species") && e["species"].is_object() && !e.value("removed", false))
            kind_in(upper(e["species"].value("room", std::string())), hex(e["species"], "model"), hex(e["species"], "motions"));
    {   // the scenario's enemies: "from ROOM MODEL MOTIONS" under their line
        std::istringstream sin(E.script);
        std::string ln;
        while (std::getline(sin, ln)) {
            const size_t p0 = ln.find_first_not_of(" \t");
            if (p0 == std::string::npos || ln.compare(p0, 5, "from ") != 0) continue;
            char room[16] = {};
            unsigned mo = 0, mt = 0;
            if (sscanf(ln.c_str() + p0 + 5, "%15s %x %x", room, &mo, &mt) == 3) kind_in(upper(room), mo, mt);
        }
    }
    {   // 08.11.2026 (STUDIO_REVIEW_1101 item 25): the pieces of other rooms ("from ROOM GROUP" under a piece's line) - each group
        // once in the build's order, at the end of the block while it fits (else in the memory for mods), as convert.cpp
        std::set<std::string> pf;
        std::istringstream sin(E.script);
        std::string ln, prev;
        while (std::getline(sin, ln)) {
            const size_t p0 = ln.find_first_not_of(" \t");
            if (p0 == std::string::npos) continue;
            if (ln.compare(p0, 5, "from ") != 0) {
                if (ln[p0] == '#' || ln[p0] == '@') prev = ln.substr(p0);
                else if (p0 + 2 <= ln.size() && isxdigit((unsigned char)ln[p0]) && isxdigit((unsigned char)ln[p0 + 1]) &&
                         (p0 + 2 == ln.size() || ln[p0 + 2] == ' ' || ln[p0 + 2] == '\t'))
                    prev = "- " + ln.substr(p0);
                continue;
            }
            std::istringstream ps(prev);
            std::string lab, op;
            ps >> lab >> op;
            PieceFrom pfr;   // 11.11.2026 (S38d): its one name, its polygons too (script_edit.h)
            if (op == "23" && piece_from_parse(ln.substr(p0 + 5), pfr)) pf.insert(piece_from_text(pfr));
        }
        for (const std::string& f : pf) {
            PieceFrom pfr;
            uint32_t len = 0;
            if (!piece_from_parse(f, pfr)) continue;
            const FileContent* src = side_content(pfr.room + ".DAT");
            if (!src) continue;
            if (pfr.polys) {   // a piece of picked polygons: only they (piece_from_build)
                Bytes grp;
                if (!piece_from_build(*src, pfr, &grp, nullptr, nullptr)) continue;
                len = (uint32_t)grp.size();
            } else if (!piece_group(*src, pfr.groups[0].first, nullptr, nullptr, &len))
                continue;
            if (align4(mem) + len <= (size_t)kRoomBlock) mem = align4(mem) + len;
        }
    }
    // the texts edited: one with its own atom grows the script, one beside the code stays where it is (convert.cpp)
    for (size_t i = 0; i < E.texts.size() && i < E.texts_orig.size() && i < L.c.room.strings.size(); i++) {
        if (E.texts[i] == E.texts_orig[i]) continue;
        const GameString& gs = L.c.room.strings[i];
        std::vector<uint16_t> codes;
        std::string e;
        if (!encode_text(E.texts[i], codes, e)) continue;
        for (auto& a : atoms)
            if (a.kind == ScriptAtom::STRING && a.old >= 0 && (uint64_t)a.old + a.text_from == gs.off - L.c.room.script_off) {
                script_set_text(a, codes, e);
                break;
            }
    }
    Bytes sec;
    r.mem_base = (int)mem;
    r.script_cap = (int)L.c.room.script_size;
    if (script_assemble(im, atoms, sec, err)) r.script_len = (int)sec.size();
    if (r.script_len > r.script_cap) {
        if (align4(mem) + sec.size() > (size_t)kRoomBlock)
            r.mem_err = strfmt("the script grew to %u bytes and does not fit at the end of the room block (%u bytes free)",
                               (unsigned)sec.size(), (unsigned)(kRoomBlock - std::min(align4(mem), (size_t)kRoomBlock)));
        mem = align4(mem) + sec.size();
    }
    r.mem = (int)mem;
    if (fr) {   // the whole game's (new_flag picks from the top of what is left)
        const std::set<int> u45 = flags_used(true), u7 = flags_used(false);
        r.free45 = r.free7 = 0;
        for (int b = 1; b <= 255; b++) r.free45 += !u45.count(b);
        for (int b = 1; b < flags_bits7_; b++) r.free7 += !u7.count(b);
    }
    lim_ = r;
    return lim_;
}

// why Add here takes no more of what (0 enemies, 1 items); "" - it does. The room as it would be with one more: its record in
// the script, for an item its model (01.11.2026 review: past 32 models the build gives none - an invisible pickup). now: counted
// at once (the click that adds), else the strip's count; brief: the reason in a few words (the menu), the return - the sentence
std::string App::add_why(Loaded& L, int what, bool now, std::string* brief) {
    const RoomLimits r = room_limits(L, now);
    auto say = [&](const std::string& b, const std::string& full) { if (brief) *brief = b; return full; };
    if (!r.err.empty())
        return say(T("Build error in this room", "Ошибка сборки в комнате"), std::string(T("The build would stop: ", "Сборка остановится: ")) + r.err);
    if (what == 0 && r.actors >= kActors)
        return say(strfmt(T("Room full: %d/%d actors", "Комната полна: актёров %d/%d"), r.actors, kActors),
                   strfmt(T("A room holds %d actors: enemies, people, scene actors. Remove one first.",
                            "В комнате до %d актёров: враги, люди, актёры сцен. Сначала убери одного."), kActors));
    if (what == 1 && r.zones >= kZones)
        return say(strfmt(T("Room full: %d/%d zones", "Комната полна: зон %d/%d"), r.zones, kZones),
                   strfmt(T("A room holds %d zones: doors, items, triggers. Remove one first.",
                            "В комнате до %d зон: двери, предметы, триггеры. Сначала убери одну."), kZones));
    if (what == 1 && r.models >= kModels)
        return say(strfmt(T("Room full: %d/%d item models", "Комната полна: моделей предметов %d/%d"), r.models, kModels),
                   strfmt(T("A room holds %d item models (items and pieces): a new item would have none. Remove one first.",
                            "В комнате до %d моделей предметов (предметы и части): у нового не будет модели. Сначала убери один."), kModels));
    if (what == 0 && r.free45 == 0)
        return say(T("No free death flag", "Нет свободного флага смерти"),
                   T("No free death flag is left in the game for a new enemy", "В игре не осталось свободного флага смерти для нового врага"));
    if (what == 1 && r.free7 == 0)
        return say(T("No free taken flag", "Нет свободного флага «взят»"),
                   T("No free taken flag is left in the game for a new item", "В игре не осталось свободного флага «взят» для нового предмета"));
    std::string mem = r.mem_err;
    {   // with its record the script past its place would not fit at the end of the block
        const uint8_t op = what == 1 ? 0x28 : 0x20, probe[3] = {op, 0, 4};
        const int grown = r.script_len + script_op_size(probe, 3);
        if (mem.empty() && r.script_len > 0 && grown > r.script_cap && (int)align4(r.mem_base) + grown > kRoomBlock)
            mem = strfmt(T("with one more record the script (%d bytes) would not fit at the end of the room block",
                           "с ещё одной записью скрипт (%d байт) не влезет в конец блока комнаты"), grown);
    }
    if (!mem.empty()) return say(T("Room memory full", "Память комнаты полна"), std::string(T("The room block is full: ", "Блок комнаты полон: ")) + mem);
    if (brief) brief->clear();
    return std::string();
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.15): how many of n new records the room takes now - a group pasted or duplicated goes in
// whole or not at all; brief - the limit that stops the rest (as add_why's, with its numbers)
int App::add_fit(Loaded& L, int what, int n, std::string* brief) {
    const RoomLimits r = room_limits(L, true);
    if (brief) brief->clear();
    auto say = [&](const std::string& b) { if (brief) *brief = b; };
    if (!r.err.empty()) { say(T("Build error in this room", "Ошибка сборки в комнате")); return 0; }
    if (!r.mem_err.empty()) { say(T("Room memory full", "Память комнаты полна")); return 0; }
    int fit = n;
    auto cap = [&](int left, const std::string& b) {
        if (left < fit) { fit = std::max(0, left); say(b); }
    };
    if (what == 0) {
        cap(kActors - r.actors, strfmt(T("Actors %d/%d", "Актёры %d/%d"), r.actors, kActors));
        if (r.free45 >= 0) cap(r.free45, strfmt(T("Free death flags %d", "Свободных флагов смерти %d"), r.free45));
    } else {
        cap(kZones - r.zones, strfmt(T("Zones %d/%d", "Зоны %d/%d"), r.zones, kZones));
        cap(kModels - r.models, strfmt(T("Models %d/%d", "Модели предметов %d/%d"), r.models, kModels));   // 08.11.2026 (S16): items and pieces
        if (r.free7 >= 0) cap(r.free7, strfmt(T("Free taken flags %d", "Свободных флагов «взят» %d"), r.free7));
    }
    {   // the script past its place grows by a record each: it must still fit at the end of the block
        const uint8_t op = what == 1 ? 0x28 : 0x20, probe[3] = {op, 0, 4};
        const int one = script_op_size(probe, 3);
        int k = 0;
        while (r.script_len > 0 && one > 0 && k < fit) {
            const int grown = r.script_len + (k + 1) * one;
            if (grown > r.script_cap && (int)align4(r.mem_base) + grown > kRoomBlock) break;
            k++;
        }
        if (r.script_len > 0 && one > 0) cap(k, T("Room memory full", "Память комнаты полна"));
    }
    return fit;
}

// the strip from x, y (screen); x1, y1 - its far corner. draw = false: only where it would be (the view's hover leaves it out)
void App::limits_strip(Loaded& L, int k, float x, float y, bool draw, float& x1, float& y1) {
    const RoomLimits r = room_limits(L);
    struct Seg { std::string t; int lvl; };   // 0 plain, 1 near the limit, 2 at it
    std::vector<Seg> segs;
    // the player: "do not overload the interface" - what the open list adds to (01.11.2026, review: a counter no record of
    // this editor adds to was orange here near its limit); the rest is in the tooltip
    const bool en = k == K_ENEMIES, it = k == K_ITEMS, pcs = k == K_PIECES, scr = k == K_SCRIPT;
    auto count = [&](const char* name, int n, int max, bool mine) {
        if (mine) segs.push_back({strfmt("%s %d/%d", name, n, max), n >= max ? 2 : n >= max - 1 ? 1 : 0});
    };
    count(T("Actors", "Актёры"), r.actors, kActors, en || scr);
    count(T("Tasks", "Задачи"), r.tasks, kTasks, scr);
    count(T("Zones", "Зоны"), r.zones, kZones, it || scr);
    count(T("Models", "Модели предметов"), r.models, kModels, it || pcs);
    const int pc = (int)((int64_t)r.mem * 100 / kRoomBlock);
    const int mlvl = !r.mem_err.empty() || pc > 100 ? 2 : pc >= 95 ? 1 : 0;
    if (en || scr || pc >= 80 || mlvl) segs.push_back({strfmt(T("Memory %d%%", "Память %d%%"), pc), mlvl});
    if ((en || scr) && r.free45 >= 0 && r.free45 < 5) segs.push_back({strfmt(T("Death flags %d", "Флаги смерти %d"), r.free45), r.free45 ? 1 : 2});
    if ((it || scr) && r.free7 >= 0 && r.free7 < 5) segs.push_back({strfmt(T("Taken flags %d", "Флаги «взят» %d"), r.free7), r.free7 ? 1 : 2});
    if (!r.err.empty()) segs.push_back({T("Build: an error", "Сборка: ошибка"), 2});
    if (segs.empty()) segs.push_back({T("Limits", "Пределы"), 0});
    const float gap = 14.0f, pad = 6.0f, fh = ImGui::GetFrameHeight();
    float w = 0;
    for (auto& s : segs) w += ImGui::CalcTextSize(s.t.c_str()).x + gap;
    w += 2 * pad - gap;
    x1 = x + w;
    y1 = y + fh;
    if (!draw) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x1, y1), IM_COL32(20, 22, 26, 190), 4.0f);
    const ImU32 col[3] = {IM_COL32(205, 205, 205, 255), IM_COL32(255, 190, 80, 255), IM_COL32(255, 95, 85, 255)};
    float cx = x + pad;
    const float ty = y + (fh - ImGui::GetTextLineHeight()) / 2;
    for (auto& s : segs) {
        dl->AddText(ImVec2(cx, ty), col[s.lvl], s.t.c_str());
        cx += ImGui::CalcTextSize(s.t.c_str()).x + gap;
    }
    // 01.11.2026 (review UX7: "Actors 10/10 - but who?"): a click - who holds the actor slots, a click on one picks it
    const bool slots = en || scr;
    const bool over = ImGui::IsMouseHoveringRect(ImVec2(x, y), ImVec2(x1, y1)) && ImGui::IsWindowHovered() &&
                      !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && !gizmo_ && !scn_gz_;
    if (slots && over) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ImGui::OpenPopup("##slots");
    }
    if (ImGui::BeginPopup("##slots")) {
        ImGui::TextDisabled(T("Actor slots %d/%d", "Слоты актёров %d/%d"), r.actors, kActors);
        const RoomLimits::Holder* pick = nullptr;
        if (ImGui::BeginTable("##sl", 2, ImGuiTableFlags_SizingFixedFit)) {
            for (int s = 0; s < kActors; s++) {
                bool any = false;
                for (const RoomLimits::Holder& h : r.holders) {
                    if (h.slot != s) continue;
                    any = true;
                    ImGui::PushID(&h);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (ImGui::Selectable(strfmt("%d   %s", s, h.title.c_str()).c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) pick = &h;
                    ImGui::TableNextColumn();   // where a click goes when it leaves this editor
                    if (scr && h.key.empty()) ImGui::TextDisabled("%s", T("Actors", "Враги"));
                    else if (en && h.en < 0) ImGui::TextDisabled("%s", T("Script", "Скрипт"));
                    ImGui::PopID();
                }
                if (!any) {
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    ImGui::TextDisabled("%d   %s", s, T("free", "свободен"));
                }
            }
            ImGui::EndTable();
        }
        if (pick) {
            const RoomLimits::Holder h = *pick;
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            slot_pick(L, h);
            return;
        }
        ImGui::EndPopup();
    }
    // 01.11.2026 (review): not through a menu or a drop-down open over it, not while a drag or a flight crosses it
    if (!over || ImGui::IsAnyMouseDown()) return;
    std::string tip = strfmt(T("Room limits with your edits:\n"
                               "Actors %d of %d - enemies, people, scene actors\n"
                               "Tasks %d of %d - events running at once\n"
                               "Zones %d of %d - doors, items, triggers\n"
                               "Models %d of %d - items and pieces\n"
                               "Memory %d%% - %d of %d KB the game loads for the room\n",
                               "Пределы комнаты с твоими правками:\n"
                               "Актёры %d из %d - враги, люди, актёры сцен\n"
                               "Задачи %d из %d - события, идущие разом\n"
                               "Зоны %d из %d - двери, предметы, триггеры\n"
                               "Модели предметов %d из %d - предметы и части\n"
                               "Память %d%% - %d из %d КБ, которые игра грузит для комнаты\n"),
                             r.actors, kActors, r.tasks, kTasks, r.zones, kZones, r.models, kModels, pc, r.mem / 1024, kRoomBlock / 1024);
    tip += r.free45 < 0 ? T("Free flags: still being counted", "Свободные флаги: ещё считаются")
                        : strfmt(T("Free flags: %d for new enemies, %d for new items", "Свободные флаги: %d для новых врагов, %d для новых предметов"),
                                 r.free45, r.free7);
    if (!r.mem_err.empty()) tip += std::string("\n") + T("The build would stop: ", "Сборка остановится: ") + r.mem_err;
    if (!r.err.empty()) tip += std::string("\n") + T("The build would stop: ", "Сборка остановится: ") + r.err;
    if (slots) tip += std::string("\n") + T("Click: who holds the actor slots", "Щелчок: кто держит слоты актёров");
    ImGui::SetTooltip("%s", tip.c_str());
}

// 01.11.2026 (review UX7): a holder of an actor slot picked - the Script view keeps to its line, the enemies' to its record;
// else the editor that has it
void App::slot_pick(Loaded& L, const RoomLimits::Holder& h) {
    if (sel_.k == K_SCRIPT && !h.key.empty() && scn_show_line(L, h.key)) return;
    if (h.en >= 0) {
        if (sel_.k != K_ENEMIES) { keep_view_next_ = sel_.f == L.c.file; select(Sel{L.c.file, K_ENEMIES, -1, -1}); }
        edit_file_ = L.c.file;
        edit_items_ = 0;
        edit_sel_ = h.en;
        edit_scroll_ = true;
        gizmo_ = 0;
        placement_refresh(L, 0);
        return;
    }
    if (h.key.empty()) return;
    keep_view_next_ = sel_.f == L.c.file;
    select(Sel{L.c.file, K_SCRIPT, -1, -1});
    scn_show_line(L, h.key);
}

}  // namespace dc
