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
constexpr int kQueue = kQueueMax;   // 14.12.2026 (S133): the creature queue over the actor slots (placement.h)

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
    r.qfree = ctx.q_free;   // 14.12.2026 (S133): what the new enemies find (the creature queue)
    r.qdino = ctx.q_dino;
    r.qppl = ctx.q_ppl;
    err.clear();
    if (!room_placement_structure(json{{"items", E.items}}, "items", atoms, ctx, notes, err))
        r.err += (r.err.empty() ? "items: " : "; items: ") + err;
    std::set<int> slots, zones, models, tasks;
    for (auto& a : atoms) {
        if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
        const int op = a.b[0];
        if (a.b.size() >= 20 && (op == 0x20 || op == 0x59 || op == 0x5B)) slots.insert(a.b[1]);
        if (a.b.size() >= 24 && op == 0x20 && a.b[1] >= kActors) r.queue++;   // 14.12.2026 (S133): the creature queue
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
    r.qfixed = std::max(0, r.queue - (r.qdino + r.qppl > r.qfree ? r.qdino : 0));   // (S133) all new dinosaurs in it, or none
    {   // 01.11.2026 (review UX7): who holds the slots - the panel's records (the game's by their place in the script, new ones by
        // the slot the build gave them), the scenario's lines by their key
        const std::vector<std::string> et = entry_titles(L, en, 0);
        std::map<int64_t, int> by_off;
        for (int i = 0; i < (int)en.size(); i++)
            if (en[i].is_object() && en[i].count("offset") && en[i]["offset"].is_number()) by_off[en[i]["offset"].get<int64_t>()] = i;
        std::map<int, int> by_slot;
        for (auto& [i, s] : new_slots) by_slot[s] = i;
        for (auto& a : atoms) {
            if (a.kind != ScriptAtom::OP || a.b.size() < 20 || (a.b[0] != 0x20 && a.b[0] != 0x59 && a.b[0] != 0x5B)) continue;
            if (a.b[1] >= kActors && a.b[0] != 0x20) continue;   // 14.12.2026 (S133): a 0x20 over the slots - the creature queue
            RoomLimits::Holder h;
            h.slot = a.b[1];
            if (a.old >= 0 || a.nid >= 0) h.key = scn_key(a);
            auto it = a.old >= 0 ? by_off.find(a.old) : by_off.end();
            if (it != by_off.end()) h.en = it->second;
            else if (a.old < 0 && a.nid < 0 && by_slot.count(h.slot)) h.en = by_slot[h.slot];
            h.title = h.en >= 0 && h.en < (int)et.size() ? et[h.en] : actor_label(enemy_kind_name(a.b[2]));
            (h.slot >= kActors ? r.qholders : r.holders).push_back(std::move(h));   // (S133) the queue's in the order they come in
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
std::string App::add_why(Loaded& L, int what, bool now, std::string* brief, bool queue) {
    const RoomLimits r = room_limits(L, now);
    auto say = [&](const std::string& b, const std::string& full) { if (brief) *brief = b; return full; };
    if (!r.err.empty())
        return say(T("Build error in this room", "Ошибка сборки в комнате"), std::string(T("The build would stop: ", "Сборка остановится: ")) + r.err);
    bool qlim = false;   // 14.12.2026 (S133): added dinosaurs over the 10 slots wait in the creature queue
    if (what == 0 && r.fit(1, queue ? 1 : 0, &qlim) < 1) {
        if (qlim)
            return say(strfmt(T("Queue full: %d/%d", "Очередь полна: %d/%d"), r.qfixed + r.qdino, kQueue),
                       strfmt(T("A room's creature queue holds %d dinosaurs over its %d actor slots. Remove one first.",
                                "Очередь существ комнаты - до %d динозавров сверх её %d слотов актёров. Сначала убери одного."), kQueue, kActors));
        return say(strfmt(T("Room full: %d/%d actors", "Комната полна: актёров %d/%d"), r.actors, kActors),
                   strfmt(T("A room holds %d actors: enemies, people, scene actors. Added dinosaurs over them wait in the creature queue; "
                            "a person or a scene actor needs a slot. Remove one first.",
                            "В комнате до %d актёров: враги, люди, актёры сцен. Добавленные динозавры сверх них ждут в очереди существ; "
                            "человеку и актёру сцены нужен слот. Сначала убери одного."), kActors));
    }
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
int App::add_fit(Loaded& L, int what, int n, std::string* brief, int nq) {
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
        bool qlim = false;   // 14.12.2026 (S133): the dinosaurs over the 10 slots wait in the creature queue
        const int k = r.fit(n, nq, &qlim);
        cap(k, qlim ? strfmt(T("Queue %d/%d", "Очередь %d/%d"), r.qfixed + r.qdino, kQueue) : strfmt(T("Actors %d/%d", "Актёры %d/%d"), r.actors, kActors));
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

// 14.12.2026 (S133): how many of n new enemies (nq of them dinosaurs the creature queue takes) the room takes, as the build puts
// them (room_placement_structure): all in the free slots while they fit; else every new dinosaur in the queue (to kQueue) and the
// rest in the free slots. queue_lim: the queue stops the rest
int App::RoomLimits::fit(int n, int nq, bool* queue_lim) const {
    n = std::max(0, n);
    nq = std::clamp(nq, 0, n);
    const int p = n - nq;
    if (queue_lim) *queue_lim = false;
    if (qdino + qppl + n <= qfree) return n;
    const int ppl = std::max(0, qfree - qppl), qn = std::max(0, kQueue - qfixed - qdino);
    if (queue_lim) *queue_lim = p <= ppl && nq > qn;
    return std::min(p, ppl) + std::min(nq, qn);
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
    if ((en || scr) && r.queue > 0)   // 14.12.2026 (S133): the creature queue over the slots
        segs.push_back({strfmt(T("Queue %d/%d", "Очередь %d/%d"), r.queue, kQueue), r.queue >= kQueue ? 2 : r.queue >= kQueue - 4 ? 1 : 0});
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
        if (!r.qholders.empty()) {   // 14.12.2026 (S133): the creature queue, in the order they come in
            ImGui::Separator();
            ImGui::TextDisabled(T("Queue %d/%d", "Очередь %d/%d"), r.queue, kQueue);
            if (ImGui::BeginTable("##ql", 2, ImGuiTableFlags_SizingFixedFit)) {
                for (size_t q = 0; q < r.qholders.size(); q++) {
                    const RoomLimits::Holder& h = r.qholders[q];
                    ImGui::PushID(&h);
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    if (ImGui::Selectable(strfmt("%d   %s", (int)q + 1, h.title.c_str()).c_str(), false, ImGuiSelectableFlags_SpanAllColumns)) pick = &h;
                    ImGui::TableNextColumn();
                    if (scr && h.key.empty()) ImGui::TextDisabled("%s", T("Actors", "Враги"));
                    else if (en && h.en < 0) ImGui::TextDisabled("%s", T("Script", "Скрипт"));
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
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
    if (r.queue > 0 || r.actors >= kActors)   // 14.12.2026 (S133)
        tip += std::string("\n") + strfmt(T("Queue %d of %d - added dinosaurs over the actor slots:\n"
                                            "at the entry they take the free slots the script does not use,\n"
                                            "the rest come in as others die; they do not follow Regina,\n"
                                            "the script reaches none of them. Only a game with the creature\n"
                                            "queue lets them in (not Dino Crisis ME 1.08 or older)",
                                            "Очередь %d из %d - добавленные динозавры сверх слотов актёров:\n"
                                            "при входе встают в свободные слоты, которые скрипт не трогает,\n"
                                            "остальные выходят, когда другие погибают; за Региной не идут,\n"
                                            "скрипт до них не дотягивается. Их впускает только игра с очередью\n"
                                            "существ (не Dino Crisis ME 1.08 и раньше)"),
                                          r.queue, kQueue);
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

// 14.12.2026 (S133): --queue-probe <dir> (checks; with --select <room> --item room): dinosaurs added over the room's 10 actor
// slots wait in the game's creature queue (placement.h kQueueMax). The free slots filled with dinosaurs - all in slots, the queue
// empty (the bytes as before); four more - every added dinosaur in the queue 10.. in their order, the slots the room's own; the
// build's records (the queue's slots in order, own death flags, none of the cheats' 149..159); the room's run (the VM: the queue
// comes in at the free slots the script neither places nor addresses, the rest wait, nothing into Regina's actor 10); people to
// the limit (each takes a slot, a dinosaur still goes into the queue); the queue to its 64; the record's note and the strip (a
// picture). Nothing is saved: the room's enemies are put back as they were
void App::qu_probe() {
    const fs::path dir = u8path(qu_probe_);
    const int n = ++qu_probe_n_;
    static const DiscFile* from = nullptr;
    static json keep;
    static bool dirty_was = false;
    static int t = -1, qsel = -1, pass = 0, fail = 0;
    auto line = [&](const std::string& s) { qu_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        (ok ? pass : fail)++;
        line((ok ? "PASS " : "FAIL ") + what);
    };
    auto finish = [&]() {
        line(strfmt("PASS %d, FAIL %d", pass, fail));
        if (FILE* f = fopen(path_u8(dir / "queue_probe.txt").c_str(), "w")) {
            fputs(qu_log_.c_str(), f);
            fclose(f);
        }
        qu_probe_n_ = -1000;
    };
    if (n == 2) {
        std::error_code ec;
        fs::create_directories(dir, ec);
    }
    if (n < 40) return;
    if (n == 40) {
        from = sel_.f;
        Loaded* L0 = from ? load(from) : nullptr;
        if (!L0 || !L0->c.is_room || L0->c.room_block < 0 || L0->c.room_block >= (int)L0->c.blocks.size()) {
            line("no room picked (--select <room> --item room)");
            finish();
            return;
        }
    }
    Loaded* L = from ? load(from) : nullptr;
    if (!L) return;
    RoomEdit& E = L->ed;
    // a compsognathus (the player: more than 10 of them), else another dinosaur; a person
    auto looks_of = [&](const std::vector<EnemyLook>& looks, const EnemyLook*& dino, const EnemyLook*& person) {
        dino = person = nullptr;
        for (const EnemyLook& l : looks) {
            if (l.kind == 5 && !dino) dino = &l;
            if (l.kind == 1 && !person) person = &l;
        }
        for (const EnemyLook& l : looks)
            if (l.kind >= 2 && !dino) dino = &l;
    };
    auto add = [&](const EnemyLook& l, int k) {
        return add_any_enemy(*L, l, (float)(-1500 + (k % 8) * 400), 0.0f, (float)(-1500 + (k / 8) * 400));
    };
    if (t < 0) {
        if (!lib_.ready.load() || !flags_ready_.load()) {   // the kinds of the game (enemy_looks), the flags (the build's picks)
            if (n > 40 + 60 * 180) {
                line("the kinds or the flags of the game not read in 3 minutes");
                finish();
            }
            return;
        }
        t = n;
        ensure_edit(*L);
        keep = E.enemies;
        dirty_was = E.dirty_enemies;
        const std::vector<EnemyLook> looks = enemy_looks();
        const EnemyLook *dino = nullptr, *person = nullptr;
        looks_of(looks, dino, person);
        const RoomLimits r0 = room_limits(*L, true);
        line(strfmt("room %s: %d enemy records; actors %d/%d, queue %d, free slots %d; free death flags %d; a dinosaur: %s (kind %d), a person: %s",
                    from->stem.c_str(), (int)E.enemies.size(), r0.actors, kActors, r0.queue, r0.qfree, r0.free45,
                    dino ? dino->name.c_str() : "none", dino ? dino->kind : -1, person ? person->name.c_str() : "none"));
        check(flags45_.count(149) && flags45_.count(150) && flags45_.count(159), "the cheats' death flags 149..159 are held (a new enemy gets none)");
        if (!dino || !person || !r0.err.empty()) {
            line(!r0.err.empty() ? "the room has a build error: " + r0.err : std::string("no dinosaur or no person in the catalog"));
            finish();
            return;
        }
        const int F = r0.qfree - r0.qdino - r0.qppl, own = r0.actors - r0.qdino - r0.qppl;
        std::vector<int> mine;   // the added dinosaurs, in their order
        for (int k = 0; k < F; k++) mine.push_back(add(*dino, k));
        const RoomLimits r1 = room_limits(*L, true);
        check(r1.actors == kActors && r1.queue == 0 && r1.err.empty(),
              strfmt("%d dinosaurs into the %d free slots: actors %d/%d, queue %d (want %d, 0: all in slots, as before)%s", F, F, r1.actors, kActors,
                     r1.queue, kActors, r1.err.empty() ? "" : (", error: " + r1.err).c_str()));
        if (F > 0) check(add_why(*L, 0, true).empty(), "then a person is still allowed (the added dinosaurs would go into the queue)");
        else line("(the room's own actors hold all 10 slots: no person fits)");
        check(add_why(*L, 0, true, nullptr, true).empty(), "then a dinosaur is allowed (into the queue)");
        for (int k = 0; k < 4; k++) mine.push_back(add(*dino, F + k));
        const int D = (int)mine.size();
        const RoomLimits r2 = room_limits(*L, true);
        check(r2.queue == D && r2.actors == own && (int)r2.qholders.size() == D && r2.err.empty(),
              strfmt("4 more: queue %d, actors %d, its holders %d (want %d, %d, %d: every added dinosaur in the queue, the slots the room's own)%s",
                     r2.queue, r2.actors, (int)r2.qholders.size(), D, own, D, r2.err.empty() ? "" : (", error: " + r2.err).c_str()));
        bool order = (int)r2.qholders.size() == D;
        for (int k = 0; order && k < D; k++) order = r2.qholders[k].en == mine[k] && r2.qholders[k].slot == kActors + k;
        check(order, "the queue in the order of the records: slots 10.. by the records' order");
        {   // the build's records
            const Bytes& blk = L->c.blocks[L->c.room_block].data;
            std::string err;
            ScriptImage im;
            std::vector<ScriptAtom> atoms;
            if (!script_decompose(blk, L->c.room, im, err) || !script_from_text(im, E.script, atoms, err)) {
                check(false, "the script reads: " + err);
            } else {
                PlacementCtx ctx;
                ctx.ready = true;
                ctx.used45 = flags45_;
                ctx.used7 = flags7_;
                ctx.bits7 = flags_bits7_;
                ctx.core_item = core_item_b_;
                std::vector<std::string> notes;
                const bool ok = room_placement_structure(json{{"enemies", enemies_panel(E)}}, "enemies", atoms, ctx, notes, err);
                check(ok, "the build takes the room's enemies" + (ok ? std::string() : ": " + err));
                std::vector<int> qs;
                std::set<int> fl;
                bool fl_ok = true;
                for (auto& a : atoms)
                    if (a.kind == ScriptAtom::OP && a.b.size() >= 24 && a.b[0] == 0x20 && a.b[1] >= kActors) {
                        qs.push_back(a.b[1]);
                        if (!a.b[4] || (a.b[4] >= 149 && a.b[4] <= 159) || !fl.insert(a.b[4]).second) fl_ok = false;
                    }
                bool seq = (int)qs.size() == D;
                for (int k = 0; seq && k < D; k++) seq = qs[k] == kActors + k;
                check(seq, strfmt("the build's queue records: %d, slots 10.. in their order (want %d)", (int)qs.size(), D));
                check(fl_ok, strfmt("their death flags: %d of their own, none 0, none of 149..159", (int)fl.size()));
                for (const std::string& s : notes)
                    if (s.find("queue") != std::string::npos) line("  build: " + s);
                // the room's run: the queue comes in at the free slots the script neither places nor addresses
                unsigned pm = 0, rm = 0;
                for (auto& a : atoms) {
                    if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
                    if ((a.b[0] == 0x20 || a.b[0] == 0x59 || a.b[0] == 0x5B) && a.b[1] < 10) pm |= 1u << a.b[1];
                    if ((a.b[0] == 0x22 || a.b[0] == 0x2F || a.b[0] == 0x48) && a.b[1] == 2 && a.b[2] < 10) rm |= 1u << a.b[2];
                }
                int free_n = 0;
                for (int s = 0; s < 10; s++) free_n += !(((pm | rm) >> s) & 1u);
                VmOptions o;
                o.max_ticks = 120;
                const RoomTimeline tl = room_timeline(L->c.room, im, atoms, o);
                int came = 0, waits = 0, regina = 0;
                for (const VmEvent& ev : tl.events) {
                    if (ev.kind != VmEvent::ACTOR) continue;
                    if (ev.text.rfind("actor 10 kind ", 0) == 0) regina++;   // one created at Regina's place
                    if (ev.text.find("(queue ") != std::string::npos) came++;
                    if (ev.text.rfind("queue ", 0) == 0 && ev.text.find(" waits: no free actor slot") != std::string::npos) waits++;
                }
                check(regina == 0, strfmt("the run: nothing into actor 10 (Regina): %d", regina));
                check(came == std::min(D, free_n) && came + waits == D,
                      strfmt("the run: %d came in, %d wait (want %d, %d: the free slots the script neither places nor addresses %d)", came, waits,
                             std::min(D, free_n), D - std::min(D, free_n), free_n));
            }
        }
        qsel = r2.qholders.empty() ? -1 : r2.qholders[0].en;
        keep_view_next_ = true;
        select(Sel{from, K_ENEMIES, -1, -1});
    }
    if (n == t + 6 && qsel >= 0) {   // the queue's first one open on the Actors page
        edit_file_ = L->c.file;
        edit_items_ = 0;
        edit_sel_ = qsel;
        edit_scroll_ = true;
    }
    if (n == t + 24) snap_path = path_u8(dir / "1_queue_record.png");
    if (n == t + 30) {   // people to the limit (each takes a slot, the dinosaurs wait); a dinosaur still goes; the queue to its 64
        const std::vector<EnemyLook> looks = enemy_looks();
        const EnemyLook *dino = nullptr, *person = nullptr;
        looks_of(looks, dino, person);
        const RoomLimits ra = room_limits(*L, true);
        int np = 0;
        while (person && np < 12 && add_why(*L, 0, true).empty() && add(*person, 40 + np) >= 0) np++;
        const RoomLimits rb = room_limits(*L, true);
        std::string brief;
        std::string why = add_why(*L, 0, true, &brief);
        check(np == ra.qfree - ra.qppl && !why.empty(),
              strfmt("people to the limit: %d (want %d: the free slots, the dinosaurs wait in the queue), actors %d/%d; then a person: %s", np,
                     ra.qfree - ra.qppl, rb.actors, kActors, brief.c_str()));
        check(add_why(*L, 0, true, nullptr, true).empty(), "and a dinosaur is still allowed (into the queue)");
        const int f2 = add_fit(*L, 0, 2), f3 = add_fit(*L, 0, 3, nullptr, 3);
        check(f2 == 0 && f3 == 3, strfmt("two people fit %d (want 0), three dinosaurs %d (want 3)", f2, f3));
        int nd = 0;
        while (dino && nd < 80 && add_why(*L, 0, true, nullptr, true).empty() && add(*dino, 60 + nd) >= 0) nd++;
        const RoomLimits rc = room_limits(*L, true);
        why = add_why(*L, 0, true, &brief, true);
        // the queue's 64, unless the death flags or the room's memory end first
        const bool other_end = rc.free45 == 0 || brief == T("Room memory full", "Память комнаты полна");
        check((rc.queue == kQueue || other_end) && rc.err.empty(),
              strfmt("the queue filled: %d more, queue %d/%d, free death flags %d%s", nd, rc.queue, kQueue, rc.free45,
                     rc.err.empty() ? "" : (", error: " + rc.err).c_str()));
        check(!why.empty() && brief != strfmt(T("Room full: %d/%d actors", "Комната полна: актёров %d/%d"), rc.actors, kActors),
              "one more dinosaur refused, not by the actor slots: " + brief);
    }
    if (n == t + 36) {
        E.enemies = keep;
        E.dirty_enemies = dirty_was;
        edit_sel_ = -1;
        line(strfmt("the room's enemies put back: %d records", (int)E.enemies.size()));
    }
    if (n == t + 42) finish();
}

}  // namespace dc
