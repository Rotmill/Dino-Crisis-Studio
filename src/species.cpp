#include "species.h"

#include "library.h"
#include "placement.h"

#include <map>
#include <set>
#include <vector>

namespace dc {

static const RamBlock* block_of(const FileContent& c, uint32_t addr) {
    for (auto& b : c.blocks)
        if (addr >= b.dest && addr < b.dest + b.data.size()) return &b;
    return nullptr;
}

// 06.10.2026 (player: "can't our mod add memory from the PC... extend it a lot, so a hundred enemies can be added"): the model
// goes to the end of the room block while it fits (the runtime's own code reads models by the console's 2 MB); the table
// and the motions - the bulk, a raptor's 65 are ~200 KB - into the block for the memory for mods (mod, at mod_base): the
// game's loader unpacks it there, Dino Crisis ME maps that memory (memory.c mod_at)
bool species_put(const FileContent& src, uint32_t model, uint32_t motions, const FileContent* dst, Bytes& blk_room, uint32_t base_room,
                 uint32_t limit, Bytes& mod, uint32_t mod_base, uint32_t& new_model, uint32_t& new_motions, bool& own_model,
                 std::string& note, std::string& err) {
    // ---- the model: header 24 B, bones 20 B each, vertices, normals, triangles, quads - one piece [hdr, end)
    const RamBlock* mb = block_of(src, model);
    if (!mb) { err = strfmt("the model %08X is not in the blocks of %s", model, src.file ? src.file->name.c_str() : "?"); return false; }
    Model m;
    if (!parse_model(mb->data, mb->dest, model - mb->dest, m)) { err = strfmt("no model at %08X", model); return false; }
    const int nb = (int)m.bones.size();
    // ---- the same body in this room: its own model (its pictures are here)
    uint32_t own = dst ? species_own_model(src, model, *dst) : 0;   // 01.11.2026 (4.2.14): the one wearing the same pictures first
    if (dst && !own) {
        const uint64_t k = actor_key_blk(mb->data, mb->dest, model - mb->dest);
        for (const ActorPart& a : dst->actors) {
            if (!k || a.block < 0 || a.block >= (int)dst->blocks.size() || (int)a.model.bones.size() != nb) continue;
            const RamBlock& b = dst->blocks[a.block];
            if (actor_key_blk(b.data, b.dest, a.model.hdr) == k) { own = b.dest + a.model.hdr; break; }
        }
    }
    own_model = own != 0;
    // ---- the motion table: pointers to motion headers, up to where the motions begin
    const RamBlock* tb = block_of(src, motions);
    if (!tb) { err = strfmt("the motion table %08X is not in the blocks", motions); return false; }
    std::vector<uint32_t> tab;
    uint32_t first = 0;
    for (int i = 0; i < 300; i++) {
        const uint32_t a = motions + (uint32_t)i * 4u;
        if (a + 4 > tb->dest + tb->data.size()) break;
        const uint32_t v = le32(&tb->data[a - tb->dest]);
        if (v < 0x80000000u || v >= 0x80200000u) break;
        if (i == 0) first = v;
        if (first && a >= first) break;
        tab.push_back(v);
    }
    if (tab.empty()) { err = strfmt("no motion table at %08X", motions); return false; }
    // ---- the model: at the end of the room block while it fits, else in the memory for mods; its pointers moved
    const bool in_room = ((blk_room.size() + 3u) & ~(size_t)3u) + (m.end - m.hdr) <= limit;
    const size_t start_room = blk_room.size(), start_mod = mod.size();
    uint32_t nm = own;
    Bytes md;
    if (!own) {
        Bytes& mblk = in_room ? blk_room : mod;
        const uint32_t mbase = in_room ? base_room : mod_base;
        while (mblk.size() % 4) mblk.push_back(0);
        const uint32_t at_model = (uint32_t)mblk.size();
        const uint32_t old_lo = mb->dest + m.hdr, old_hi = mb->dest + m.end;
        nm = mbase + at_model;
        md.assign(mb->data.begin() + m.hdr, mb->data.begin() + m.end);
        auto mv = [&](uint32_t off) {
            if (off + 4 > md.size()) return;
            const uint32_t v = le32(&md[off]);
            if (v >= old_lo && v <= old_hi) put32(&md[off], v - old_lo + nm);
        };
        for (uint32_t k = 0; k < 4; k++) mv(k * 4u);
        for (int i = 0; i < nb; i++) { mv(24u + (uint32_t)i * 20u + 8u); mv(24u + (uint32_t)i * 20u + 12u); }
        mblk.insert(mblk.end(), md.begin(), md.end());
    }
    // ---- the table, then every motion once (header, keys, frames), its pointer to the frames moved: memory for mods
    Bytes& blk = mod;
    const uint32_t base = mod_base;
    while (blk.size() % 4) blk.push_back(0);
    const uint32_t at_tab = (uint32_t)blk.size();
    blk.resize(blk.size() + tab.size() * 4u, 0);
    std::map<uint32_t, uint32_t> moved;
    uint32_t mbytes = 0, first_real = 0;
    // one motion to the end of the block (once): header, keys, frames, its pointer to the frames moved; false - no motion there
    auto put_real = [&](uint32_t addr, uint32_t& na) -> bool {
        const RamBlock* b = block_of(src, addr);
        if (!b || addr + 8 > b->dest + b->data.size()) return false;
        const uint32_t o = addr - b->dest;
        std::vector<Motion> ms = walk_motions(b->data, b->dest, o, nb);
        if (ms.empty() || ms[0].hdr != o) return false;
        const Motion& mo = ms[0];
        const uint32_t len = mo.data + (uint32_t)mo.nframes * (uint32_t)mo.fsize - mo.hdr;
        while (blk.size() % 4) blk.push_back(0);
        const uint32_t at = (uint32_t)blk.size();
        blk.insert(blk.end(), b->data.begin() + mo.hdr, b->data.begin() + mo.hdr + len);
        put32(&blk[at], base + at + (mo.data - mo.hdr));
        na = base + at;
        moved.emplace(addr, na);
        mbytes += len;
        if (!first_real) first_real = na;
        return true;
    };
    // a record {u32 address, u32 -1} is a link: its word points 8 bytes on, at the next record, and the links run on to the
    // next motion of the table (ST100 raptor: entries 57, 63-66, 71-74). 31.10.2026 (player: "the game takes no one but the
    // raptors"): a chain is as long as the table has empty places (ST10D raptor of variant 10: 49 links in one), and the last
    // chain of a table may end at what is no motion - the next table (ST405 pteranodon: entries 39-42; ST10D variant 10:
    // 27-75). Copied link by link, each with the new address of the next; a chain that ends at no motion is pointed at the
    // first motion of the table, so nothing ever plays bytes of another room. Before, 4 links were the most and such a kind
    // could not be built at all
    std::vector<uint32_t> dangling;                     // links of ours whose word gets the first motion at the end
    auto put_entry = [&](uint32_t addr, uint32_t& na) -> bool {
        std::vector<uint32_t> chain;
        std::set<uint32_t> seen;
        uint32_t a = addr;
        for (;;) {
            if (moved.count(a)) break;
            const RamBlock* b = block_of(src, a);
            if (!b || a + 8 > b->dest + b->data.size() || le32(&b->data[a - b->dest + 4]) != 0xFFFFFFFFu) break;
            if (!seen.insert(a).second) break;          // a chain that goes round: ends here, at no motion
            chain.push_back(a);
            a = le32(&b->data[a - b->dest]);
        }
        uint32_t t = 0;
        bool end_ok = true;
        auto it = moved.find(a);
        if (it != moved.end()) t = it->second;
        else if (!put_real(a, t)) {
            if (chain.empty()) { err = strfmt("the motion %08X is not a motion of %d bones", addr, nb); return false; }
            end_ok = false;
        }
        for (size_t k = chain.size(); k-- > 0;) {
            while (blk.size() % 4) blk.push_back(0);
            const uint32_t at = (uint32_t)blk.size();
            blk.resize(blk.size() + 8u, 0);
            put32(&blk[at], t);
            put32(&blk[at + 4], 0xFFFFFFFFu);
            if (!end_ok) { dangling.push_back(at); end_ok = true; }
            t = base + at;
            moved.emplace(chain[k], t);
        }
        na = t;
        return true;
    };
    for (size_t i = 0; i < tab.size(); i++) {
        uint32_t na = 0;
        if (!put_entry(tab[i], na)) {
            blk_room.resize(start_room);
            mod.resize(start_mod);
            err = strfmt("motion %d of the table: %s", (int)i, err.c_str());
            return false;
        }
        put32(&blk[at_tab + (uint32_t)i * 4u], na);
    }
    if (!first_real) {
        blk_room.resize(start_room);
        mod.resize(start_mod);
        err = strfmt("the motion table %08X has no motion of %d bones", motions, nb);
        return false;
    }
    for (uint32_t at : dangling) put32(&blk[at], first_real);
    const uint32_t kModMax = 32u << 20;                   // the runtime maps 32 MB (memory.c, DC_MOD_RAM_MB)
    if (mod.size() > kModMax) {
        blk_room.resize(start_room);
        mod.resize(start_mod);
        err = strfmt("the memory for mods is full (%u MB)", kModMax >> 20);
        return false;
    }
    new_model = nm;
    new_motions = base + at_tab;
    if (own)
        note = strfmt("the room's own model of this body at %08X (its pictures), %d motion(s) %u bytes, table at %08X (memory for mods)",
                      own, (int)moved.size(), mbytes, new_motions);
    else   // 01.11.2026 (4.2.14): no dst - the caller copies it on purpose (this room's model of the body wears other pictures)
        note = strfmt("model %u bytes (%d bones, %s; %s %s%s), %d motion(s) %u bytes, table at %08X (memory for mods)", (unsigned)md.size(), nb,
                      in_room ? "room block" : "memory for mods", dst ? "this room has no such body - its pictures are of" : "its own pictures, of",
                      src.file ? src.file->stem.c_str() : "the other room", dst ? ", here other pictures lie at those places" : "",
                      (int)moved.size(), mbytes, new_motions);
    return true;
}

uint32_t species_own_model(const FileContent& src, uint32_t model, const FileContent& dst, bool* body) {
    if (body) *body = false;
    const ActorPart* sa = nullptr;
    for (const ActorPart& a : src.actors)
        if (a.block >= 0 && a.block < (int)src.blocks.size() && ((src.blocks[a.block].dest + a.model.hdr) & 0x1FFFFFu) == (model & 0x1FFFFFu)) { sa = &a; break; }
    if (!sa) return 0;
    const RamBlock& sb = src.blocks[sa->block];
    const uint64_t k = actor_key_blk(sb.data, sb.dest, sa->model.hdr);
    uint64_t want = 0;
    bool have = false;
    std::string col;
    for (const ActorPart& a : dst.actors) {
        if (!k || a.block < 0 || a.block >= (int)dst.blocks.size() || a.model.bones.size() != sa->model.bones.size()) continue;
        const RamBlock& b = dst.blocks[a.block];
        if (actor_key_blk(b.data, b.dest, a.model.hdr) != k) continue;
        if (body) *body = true;
        if (!have) { model_look(src.vram, sa->model, want, col); have = true; }
        uint64_t lk = 0;
        model_look(dst.vram, a.model, lk, col);
        if (lk == want) return b.dest + a.model.hdr;
    }
    return 0;
}

int species_motions(const FileContent& c, uint32_t tab) {
    auto rd32 = [&](uint32_t addr, uint32_t& v) {
        for (auto& b : c.blocks)
            if (addr >= b.dest && addr + 4 <= b.dest + b.data.size()) { v = le32(&b.data[addr - b.dest]); return true; }
        return false;
    };
    uint32_t first = 0;
    int n = 0;
    for (int i = 0; i < 300; i++) {
        uint32_t v = 0, w = 0;
        if (!rd32(tab + (uint32_t)i * 4u, v) || v < 0x80000000u || v >= 0x80200000u) break;
        if (i == 0) first = v;
        if (first && tab + (uint32_t)i * 4u >= first) break;
        if (rd32(v + 4u, w) && w == 0xFFFFFFFFu) continue;
        n++;
    }
    return n;
}

bool species_fighter(Disc& d, const FileContent& room, uint32_t model, int kind, SpeciesSrc& out) {
    auto key_of = [](const FileContent& c, uint32_t m) -> uint64_t {
        for (const ActorPart& a : c.actors)
            if (a.block >= 0 && a.block < (int)c.blocks.size() && c.blocks[a.block].dest + a.model.hdr == m)
                return actor_key_blk(c.blocks[a.block].data, c.blocks[a.block].dest, a.model.hdr);
        return 0;
    };
    const uint64_t key = model ? key_of(room, model) : 0;   // 0: the room has none - any body of the kind
    if ((model && !key) || !room.file) return false;
    const char st = room.file->stem.size() >= 3 ? room.file->stem[2] : 0;
    out = SpeciesSrc();
    int best = -1;
    for (int pass = 0; pass < 2 && best < 0; pass++)
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream || f.stem.size() < 3 || (pass == 0) != (f.stem[2] == st)) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room) continue;
            const json en = room_enemies_json(c);
            if (!en.is_object() || !en.count("enemies")) continue;
            for (auto& e : en["enemies"]) {
                if (e.value("kind", -1) != kind || e.value("op", std::string("20")) != "20") continue;
                uint32_t mo = 0, mt = 0;
                try {
                    mo = (uint32_t)std::stoul(e.value("model", std::string("0")), nullptr, 16);
                    mt = (uint32_t)std::stoul(e.value("motions", std::string("0")), nullptr, 16);
                } catch (...) { continue; }
                if (key && key_of(c, mo) != key) continue;
                const int n = species_motions(c, mt);
                if (n <= best) continue;
                best = n;
                out.room = f.stem;
                out.model = mo;
                out.motions = mt;
                out.nmot = n;
                out.variant = e.value("variant", 0);
                out.hp = e.value("hp", 0);
            }
        }
    return best > 0;
}

}  // namespace dc
