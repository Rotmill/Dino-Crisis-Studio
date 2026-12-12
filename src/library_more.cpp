// 07.12.2026 (S109): Library::build - the catalog of library.cpp (build_core) with its sounds, songs, the still pieces of the
// rooms and the enemies of their spawn commands. Apart from library.cpp so that the texture pack import (texpacks.h:
// Library::build_textures) builds without synth, pieces, placement and script_edit
#include "library.h"

#include "pieces.h"
#include "placement.h"
#include "script_edit.h"
#include "synth.h"

#include <algorithm>
#include <set>
#include <unordered_map>

namespace dc {

static uint64_t fnv(uint64_t h, const uint8_t* p, size_t n) {   // as library.cpp's
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    return h;
}
static const uint64_t kFnv0 = 0xCBF29CE484222325ull;

void Library::build(Disc& d, std::atomic<int>* done, std::atomic<int>* total) {
    std::unordered_map<uint64_t, int> smpkey, songkey, pkey;
    std::set<std::pair<int, const DiscFile*>> prooms;   // 08.11.2026: a piece -> the rooms counted for it
    build_core(d, done, total, [&](const DiscFile* f, FileContent& c) {
        // звук: сэмплы банков (ключ - байты ADPCM от начала до блока с меткой конца, как dc_mods.c) и мелодии
        const bool bgm = f->cat == "sound\\bgm";
        for (size_t bi = 0; bi < c.banks.size(); bi++) {
            const SoundBank& sb = c.banks[bi];
            if (sb.body_entry < 0) continue;
            const DatEntry& be = c.ents[sb.body_entry];
            if ((size_t)be.offset + be.size > c.raw.size()) continue;
            const uint8_t* body = &c.raw[be.offset];
            for (size_t si = 0; si < sb.vab.samples.size(); si++) {
                const VabSample& s = sb.vab.samples[si];
                if (s.off >= be.size) continue;
                uint32_t nbytes = 0;
                for (uint32_t b = s.off; b + 16 <= be.size; b += 16) { nbytes += 16; if (body[b + 1] & 1) break; }
                const uint64_t h = fnv(kFnv0, body + s.off, nbytes) ^ ((uint64_t)nbytes << 1);
                LibPlace pl{f, -1, 0, 0, (int)bi};
                auto it = smpkey.find(h);
                if (it != smpkey.end()) { samples[it->second].also.push_back(pl); continue; }
                LibSample ls;
                ls.at = pl; ls.bank = (int)bi; ls.index = (int)si; ls.nbanks = (int)c.banks.size(); ls.hash = h; ls.bgm = bgm;
                ls.secs = (double)s.pcm.size() / std::max(1, sample_rate_for(s, !bgm));
                smpkey[h] = (int)samples.size();
                samples.push_back(ls);
            }
        }
        for (size_t qi = 0; qi < c.seqs.size(); qi++) {
            const uint64_t k = song_key(c.seqs[qi].data.data(), c.seqs[qi].data.size());
            LibPlace pl{f, -1, 0, 0, (int)qi};
            auto it = songkey.find(k);
            if (it != songkey.end()) { songs[it->second].also.push_back(pl); continue; }
            LibSong sg;
            sg.at = pl; sg.index = (int)qi; sg.key = k;
            songkey[k] = (int)songs.size();
            songs.push_back(sg);
        }
        if (bgm || f->cat == "screens") return;
        // тело комнаты: его неподвижные куски
        if (c.is_room)
            for (auto& m : c.meshes)
                if (m.kind == "room" && m.block >= 0) {
                    // 08.11.2026 (item 25): its still pieces - what its script puts at a place, without an animation
                    ScriptImage im;
                    std::string err;
                    if (c.room_block >= 0 && c.room_block < (int)c.blocks.size() && script_decompose(c.blocks[c.room_block].data, c.room, im, err)) {
                        const json ps = room_pieces(c, script_to_text(im, f->stem));
                        const RamBlock& b = c.blocks[m.block];
                        for (size_t i = 0; i < ps.size(); i++) {
                            const json& p = ps[i];
                            const int gi = p.value("gi", -1);
                            if (gi < 0 || gi >= (int)m.hdrs.size() || !p.value("placed", false) || p.value("anim", 0) != 0 || p.value("lead", (int)i) != (int)i) continue;
                            const uint64_t k = group_key_blk(b.data, b.dest, m.hdrs[gi], false);
                            auto it = pkey.find(k);
                            if (it != pkey.end()) {
                                if (prooms.insert({it->second, f}).second) pieces[it->second].rooms++;
                                continue;
                            }
                            LibPiece lp;
                            lp.f = f; lp.group = b.dest + m.hdrs[gi]; lp.key = k;
                            lp.ot_mode = p.value("ot_mode", 0); lp.ot_slot = p.value("ot_slot", 0); lp.slot = p.value("slot", 0);
                            lp.y = p.value("y", 0); lp.rx = p.value("rx", 0); lp.ry = p.value("ry", 0); lp.rz = p.value("rz", 0);
                            bool any = false;
                            for (const MTri& t : m.tris) {
                                if (t.group != (uint16_t)gi) continue;
                                lp.nt++;
                                for (int v = 0; v < 3; v++) {
                                    const int xyz[3] = {t.v[v].x, t.v[v].y, t.v[v].z};
                                    for (int a = 0; a < 3; a++) {
                                        lp.lo[a] = any ? std::min(lp.lo[a], xyz[a]) : xyz[a];
                                        lp.hi[a] = any ? std::max(lp.hi[a], xyz[a]) : xyz[a];
                                    }
                                    any = true;
                                }
                            }
                            if (!lp.nt) continue;
                            pkey[k] = (int)pieces.size();
                            prooms.insert({(int)pieces.size(), f});
                            pieces.push_back(lp);
                        }
                    }
                    break;
                }
        // команды появления комнаты (20/59/5B): модель и таблица её движений - кто какие движения играет
        if (c.is_room) {
            std::map<uint32_t, std::pair<int, int>> hdr2m;
            for (size_t si = 0; si < c.motion_sets.size(); si++) {
                const MotionSet& ms = c.motion_sets[si];
                if (ms.block < 0 || ms.ext) continue;
                for (size_t mi = 0; mi < ms.motions.size(); mi++) hdr2m[c.blocks[ms.block].dest + ms.motions[mi].hdr] = {(int)si, (int)mi};
            }
            std::map<uint32_t, uint64_t> mdl2key;
            for (const ActorPart& a : c.actors)
                if (a.block >= 0) mdl2key[c.blocks[a.block].dest + a.model.hdr] = actor_key_blk(c.blocks[a.block].data, c.blocks[a.block].dest, a.model.hdr);
            auto rd32 = [&](uint32_t addr, uint32_t& v) {
                for (auto& b : c.blocks)
                    if (addr >= b.dest && addr + 4 <= b.dest + b.data.size()) { v = le32(&b.data[addr - b.dest]); return true; }
                return false;
            };
            const json en = room_enemies_json(c);
            if (en.is_object() && en.count("enemies"))
                for (auto& e : en["enemies"]) {
                    const uint32_t model = (uint32_t)std::stoul(e.value("model", std::string("0")), nullptr, 16);
                    const uint32_t tab = (uint32_t)std::stoul(e.value("motions", std::string("0")), nullptr, 16);
                    auto mk = mdl2key.find(model);
                    if (mk == mdl2key.end() || !tab) continue;
                    Spawn sp;
                    sp.f = f;
                    sp.key = mk->second;
                    uint32_t first = 0;
                    for (int i = 0; i < 300; i++) {
                        uint32_t v = 0;
                        if (!rd32(tab + i * 4, v) || v < 0x80000000u || v >= 0x80200000u) break;
                        if (i == 0) first = v;
                        if (first && tab + i * 4 >= first) break;   // таблица кончилась там, где начались сами движения
                        auto hm = hdr2m.find(v);
                        if (hm != hdr2m.end()) sp.mot.push_back(hm->second);
                    }
                    {   // 06.10.2026: the kind for the enemy drop-down of every room
                        LibSpecies s;
                        s.f = f; s.kind = e.value("kind", 0); s.variant = e.value("variant", 0);
                        s.ai = e.value("ai", -1); s.hp = e.value("hp", -1); s.nmot = (int)sp.mot.size();
                        s.model = model; s.motions = tab; s.key = mk->second; s.kind_name = e.value("kind_name", std::string());
                        for (const ActorPart& a : c.actors)                      // its look in this room
                            if (a.block >= 0 && c.blocks[a.block].dest + a.model.hdr == model) { model_look(c.vram, a.model, s.look, s.color); break; }
                        bool have = false;
                        for (auto& o : species)
                            if (o.key == s.key && o.kind == s.kind && o.variant == s.variant && o.look == s.look) {
                                have = true;
                                if (s.nmot > o.nmot) o = s;
                                break;
                            }
                        if (!have && s.nmot > 0) species.push_back(s);
                    }
                    if (!sp.mot.empty()) spawns_.push_back(std::move(sp));
                }
        }
    });
}

}  // namespace dc
