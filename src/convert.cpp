#include "convert.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>

#include "gltf.h"
#include "meshsig.h"
#include "motions.h"
#include "placement.h"
#include "script.h"
#include "script_edit.h"
#include "species.h"
#include "export.h"
#include "lights.h"
#include "polyuv.h"
#include "pieces.h"   // 11.11.2026 (S38d): piece_from_build
#include "roombake.h"   // 03.12.2026 (S104): bake_sig of the copies of pieces
#include "faces.h"       // 25.12.2026 (S191): the changed contours of the animated faces there too
#include "iface_map.h"   // 21.11.2026: the pictures of the section Interface (textures/ui/map) into textures/index.txt

#include "../deps/stb/stb_image.h"   // 07.12.2026 (S109): its implementation - png.cpp

namespace dc {

// 06.10.2026 (player: "can't our mod add memory from the PC side... so a hundred enemies can be added"): the block of the
// memory for mods - a container entry of its own after the last one (type 7: LZSS into RAM at 0x81000000), its data at the
// end of the file. The game's loader takes the header entries until one is not (the header sector is padded with "dummy
// header" text) and unpacks a type 7 block to its address with plain stores - Dino Crisis ME maps that memory (memory.c).
// A block of ours there already (a file built before) is replaced.
// 06.10.2026: blocks of ours at the end of a room file - LZSS (type 7) to the memory for mods (0x81000000..: enemy kinds of
// other rooms, overlays of other stages) and to the stage overlay's kind table (0x800E8000..0x80100000: 4-byte entries)
static bool ours_entry(const DatEntry& e) {
    return e.type == 7 && (e.dest >= kModRamBase || (e.dest >= kOverlayBase && e.dest < 0x80100000u));
}
// 31.10.2026: pictures of ours too - uploads to video memory (type 8 - LZSS in 32x32 tiles, as the rooms' pages; type 2 -
// rows, as their palettes). The 16 bytes after their data, in the padding of the sector the loader does not take (it takes
// the size of the entry), tell a later build they are ours. The game unpacks a type 8 entry into RAM at 0x80100000 before it
// sends the tiles (func_8002B26C) - where the room block lands: the rooms' own pictures come before their RAM blocks, and
// ours go there too (after the last of them a black screen: the room block overwritten)
static const char kPicSig[17] = "DCME Studio pic.";
static bool pic_padded(size_t n) { return n % 2048u != 0 && n % 2048u <= 2032u; }
static bool ours_pic(const Bytes& file, const DatEntry& e) {
    return (e.type == 2 || e.type == 8) && pic_padded(e.size) && (size_t)e.offset + e.size + 16 <= file.size() &&
           !memcmp(&file[e.offset + e.size], kPicSig, 16);
}
struct OursBlock { uint32_t type = 7, dest = 0, param = 0; Bytes plain; };   // type 7: plain RAM bytes; 8 / 2: pixels (tiles / rows)
static bool container_put_ours(Bytes& file, const std::vector<OursBlock>& blocks, std::string& err) {
    auto ents = parse_container(file);
    if (ents.empty()) { err = "the room file has no blocks"; return false; }
    size_t n = ents.size();
    while (n > 0 && (ours_entry(ents[n - 1]) || ours_pic(file, ents[n - 1]))) n--;
    struct Put { uint32_t type, size, dest, param; Bytes data; };   // data: the entry's sectors (its size, then padding)
    std::vector<Put> keep, pics, rams;
    for (size_t i = 0; i < n; i++) {
        const DatEntry& e = ents[i];
        if (ours_pic(file, e)) continue;
        const size_t to = std::min<size_t>(file.size(), align2k(e.offset + e.size));
        keep.push_back({e.type, e.size, e.dest, e.param, Bytes(file.begin() + e.offset, file.begin() + to)});
    }
    if (keep.empty()) { err = "the room file has only blocks of ours"; return false; }
    if ((keep.size() + blocks.size() + 1) * 16 > 0x800) { err = "the room file has no free entries in its header"; return false; }
    uint32_t span = 0;                                 // the most a type 8 one of ours unpacks at 0x80100000
    for (const OursBlock& b : blocks) {
        if (b.type == 8) span = std::max(span, (uint32_t)b.plain.size());
        const Bytes& plain = b.plain;
        Bytes enc;
        if (b.type == 2) enc = plain;
        else {
            enc = lzss_encode(plain.data(), plain.size());
            for (int t = 0; b.type == 8 && t < 8 && !pic_padded(enc.size()); t++)   // room for the mark after it
                enc = lzss_encode_min(plain.data(), plain.size(), enc.size() + 24);
            Bytes check;
            if (!lzss_decode(enc.data(), enc.size(), check) || check != plain) { err = "internal error: packing check failed"; return false; }
        }
        if (b.type != 7 && !pic_padded(enc.size())) { err = "internal error: no room for the mark of a picture"; return false; }
        Put p{b.type, (uint32_t)enc.size(), b.dest, b.param, std::move(enc)};
        if (b.type != 7) p.data.insert(p.data.end(), kPicSig, kPicSig + 16);
        (b.type == 7 ? rams : pics).push_back(std::move(p));
    }
    // before the room's first type 7 block and any RAM bytes that unpacking would overwrite (the room's own pictures there)
    auto barrier = [&](const Put& e) {
        const uint32_t d = e.dest & 0x1FFFFFFFu;
        return e.type == 7 || (e.type == 0 && d < 0x100000u + span && d + e.size > 0x100000u);
    };
    size_t at = 0;
    while (at < keep.size() && !barrier(keep[at])) at++;
    std::vector<Put*> order;
    for (size_t i = 0; i < at; i++) order.push_back(&keep[i]);
    for (auto& p : pics) order.push_back(&p);
    for (size_t i = at; i < keep.size(); i++) order.push_back(&keep[i]);
    for (auto& p : rams) order.push_back(&p);
    Bytes out(file.begin(), file.begin() + 0x800);
    for (size_t k = 0; k < order.size(); k++) {
        put32(&out[k * 16], order[k]->type);
        put32(&out[k * 16 + 4], order[k]->size);
        put32(&out[k * 16 + 8], order[k]->dest);
        put32(&out[k * 16 + 12], order[k]->param);
    }
    // the header ends where an entry does not parse: the game's own filler text after the last entry
    static const char pad[17] = "dummy header    ";
    for (size_t h = order.size() * 16; h < std::max(ents.size(), order.size()) * 16 + 16 && h + 16 <= 0x800; h += 16)
        memcpy(&out[h], pad, 16);
    for (const Put* p : order) {
        out.insert(out.end(), p->data.begin(), p->data.end());
        out.resize(align2k((uint32_t)out.size()), 0);
    }
    file.swap(out);
    return true;
}

// 31.10.2026 (player: "the T-rex sometimes vanishes, and its textures land at garbage places"): a kind whose body this room
// has not is drawn by Dino Crisis ME from kinds\ with its own pictures - but while those cannot be used (their first frames,
// the pool of pictures of mods full, mods off) the game draws it itself with this room's video memory: its page there holds
// what an earlier room left, its palette row the room's own (the T-rex of ST403 in ST10E: page x640 a leftover, palette row
// 510 the raptors'). Rooms keep pages in the columns x320..767 and palettes in the rows 498, 505..511 of x768..1023 (an enemy
// kind of a room has a 64-pixel column and a palette row of its own); the kind's pages and palettes go to places of those
// no upload of this room or CORE takes (its own place first), and its copy of the model gets them
struct KindPics { bool ok = false; std::map<uint16_t, uint16_t> page, clut; std::vector<OursBlock> puts; std::string where; };
static void pic_mark(std::vector<uint8_t>& m, int x, int y, int w, int h) {
    for (int yy = std::max(0, y); yy < std::min(512, y + h); yy++)
        for (int xx = std::max(0, x); xx < std::min(1024, x + w); xx++) m[(size_t)yy * 1024 + xx] = 1;
}
static bool pic_free(const std::vector<uint8_t>& m, int x, int y, int w, int h) {
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > 1024 || y + h > 512) return false;
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            if (m[(size_t)yy * 1024 + xx]) return false;
    return true;
}
// sv - the video memory of the kind's room, tv - of this one (both with CORE's); known - what this room and CORE upload;
// taken - that and the places of the kinds before (marked when all the kind's pictures have places)
static KindPics kind_pics_here(const Model& m, const Vram& sv, const Vram& tv, const std::vector<uint8_t>& known, std::vector<uint8_t>& taken) {
    KindPics kp;
    struct R { int u0 = 255, v0 = 255, u1 = 0, v1 = 0; };
    std::map<uint16_t, R> pages;
    std::map<uint16_t, int> cluts;                      // palette -> its width (16 or 256)
    for (const APrim& p : m.prims) {
        R& r = pages[p.tpage];
        for (int k = 0; k < 3; k++) {
            const int u = p.uv[k] & 0xFF, v = p.uv[k] >> 8;
            r.u0 = std::min(r.u0, u); r.u1 = std::max(r.u1, u); r.v0 = std::min(r.v0, v); r.v1 = std::max(r.v1, v);
        }
        const int depth = (p.tpage >> 7) & 3;
        if (depth < 2) cluts[p.clut] = std::max(cluts[p.clut], depth == 1 ? 256 : 16);
    }
    // this room has those pixels there as the kind's room has them (CORE's, a page both rooms upload): nothing to move
    auto same = [&](int x, int y, int w, int h) {
        if (x < 0 || y < 0 || x + w > 1024 || y + h > 512) return false;
        for (int yy = y; yy < y + h; yy++)
            for (int xx = x; xx < x + w; xx++) {
                const size_t i = (size_t)yy * 1024 + xx;
                if (!known[i] || tv.px[i] != sv.px[i]) return false;
            }
        return true;
    };
    std::vector<uint8_t> tk = taken;
    for (auto& kv : pages) {
        const uint16_t tp = kv.first;
        const int depth = (tp >> 7) & 3, div = depth == 0 ? 4 : depth == 1 ? 2 : 1;
        const int bx = (tp & 0xF) * 64, by = ((tp >> 4) & 1) * 256;
        // the used part in whole 32x32 tiles, as the game's own uploads (a tile keeps its place in the page)
        const int rx = (kv.second.u0 / div) & ~31, ry = kv.second.v0 & ~31;
        const int rw = ((kv.second.u1 / div + 32) & ~31) - rx, rh = ((kv.second.v1 + 32) & ~31) - ry;
        if (same(bx + rx, by + ry, rw, rh)) continue;
        if (bx + rx + rw > 1024) return kp;
        std::vector<std::pair<int, int>> cand = {{tp & 0xF, (tp >> 4) & 1}};
        for (int px = 5; px <= 11; px++)
            for (int py = 0; py < 2; py++) cand.push_back({px, py});
        int at = -1, dx = 0, dy = 0;
        for (auto& c : cand) {
            dx = c.first * 64 + rx; dy = c.second * 256 + ry;
            if (dx >= 320 && dx + rw <= 768 && pic_free(tk, dx, dy, rw, rh)) { at = c.first | (c.second << 4); break; }
        }
        if (at < 0) return kp;
        OursBlock b;
        b.type = 8; b.dest = ((uint32_t)dy << 16) | (uint32_t)dx; b.param = ((uint32_t)rh << 16) | (uint32_t)rw;
        b.plain.reserve((size_t)rw * rh * 2);
        for (int ty = 0; ty < rh; ty += 32)                 // tile by tile, each 32 pixels a row (Vram::blit_tiled)
            for (int tx = 0; tx < rw; tx += 32)
                for (int row = 0; row < 32; row++)
                    for (int col = 0; col < 32; col++) {
                        const uint16_t c = sv.px[(size_t)(by + ry + ty + row) * 1024 + bx + rx + tx + col];
                        b.plain.push_back((uint8_t)c); b.plain.push_back((uint8_t)(c >> 8));
                    }
        kp.puts.push_back(std::move(b));
        pic_mark(tk, dx, dy, rw, rh);
        kp.page[tp] = (uint16_t)((tp & ~0x1Fu) | (uint16_t)at);
        kp.where += strfmt("%spage at %d,%d", kp.where.empty() ? "" : ", ", dx, dy);
    }
    // the palettes by rows: a row of the kind's room into a palette row here no upload takes, the same x (768 when left of it)
    std::map<int, std::pair<int, int>> rows;            // its row -> x from, x to
    for (auto& kv : cluts) {
        const int cx = clut_x(kv.first), cy = clut_y(kv.first);
        auto it = rows.find(cy);
        if (it == rows.end()) rows[cy] = {cx, cx + kv.second};
        else it->second = {std::min(it->second.first, cx), std::max(it->second.second, cx + kv.second)};
    }
    static const int kRows[] = {509, 510, 511, 498, 508, 507, 506, 505};
    for (auto& r : rows) {
        bool keep = true;
        for (auto& kv : cluts)
            if (clut_y(kv.first) == r.first && !same(clut_x(kv.first), r.first, kv.second, 1)) keep = false;
        if (keep) continue;
        const int x0 = r.second.first, w = r.second.second - x0, nx = std::max(x0, 768);
        if (x0 + w > 1024 || nx + w > 1024) return kp;
        std::vector<int> cand;
        for (int y : kRows) if (y == r.first) cand.push_back(y);    // its own row first
        for (int y : kRows) if (y != r.first) cand.push_back(y);
        int at = -1;
        for (int y : cand)
            if (pic_free(tk, nx, y, w, 1)) { at = y; break; }
        if (at < 0) return kp;
        OursBlock b;
        b.type = 2; b.dest = ((uint32_t)at << 16) | (uint32_t)nx; b.param = (1u << 16) | (uint32_t)w;
        for (int i = 0; i < w; i++) {
            const uint16_t c = sv.px[(size_t)r.first * 1024 + x0 + i];
            b.plain.push_back((uint8_t)c); b.plain.push_back((uint8_t)(c >> 8));
        }
        kp.puts.push_back(std::move(b));
        pic_mark(tk, nx, at, w, 1);
        for (auto& kv : cluts)
            if (clut_y(kv.first) == r.first) kp.clut[kv.first] = (uint16_t)(((clut_x(kv.first) - x0 + nx) >> 4) | (at << 6));
        kp.where += strfmt("%spalettes in row %d", kp.where.empty() ? "" : ", ", at);
    }
    kp.ok = true;
    taken.swap(tk);
    return kp;
}

KindPicsAt kind_pics_view(const Model& m, const Vram& sv, Vram& tv, const std::vector<uint8_t>& known, std::vector<uint8_t>& taken) {
    const KindPics kp = kind_pics_here(m, sv, tv, known, taken);
    KindPicsAt r;
    r.ok = kp.ok;
    if (!kp.ok) return r;
    r.page = kp.page;
    r.clut = kp.clut;
    r.where = kp.where;
    for (const OursBlock& b : kp.puts) {   // the blocks as the game's loader puts them: type 8 tile by tile (32 x 32), type 2 rows
        const int x = (int)(b.dest & 0xFFFF), y = (int)(b.dest >> 16), w = (int)(b.param & 0xFFFF), h = (int)(b.param >> 16);
        size_t i = 0;
        auto px = [&](int xx, int yy) {
            if (i + 1 < b.plain.size() && xx >= 0 && xx < 1024 && yy >= 0 && yy < 512)
                tv.px[(size_t)yy * 1024 + xx] = (uint16_t)(b.plain[i] | (b.plain[i + 1] << 8));
            i += 2;
        };
        if (b.type == 8)
            for (int ty = 0; ty < h; ty += 32)
                for (int tx = 0; tx < w; tx += 32)
                    for (int row = 0; row < 32; row++)
                        for (int col = 0; col < 32; col++) px(x + tx + col, y + ty + row);
        else
            for (int yy = 0; yy < h; yy++)
                for (int xx = 0; xx < w; xx++) px(x + xx, y + yy);
    }
    return r;
}

// the copy of the kind's model (its header at `at` of blk) gets the pages and palettes of kind_pics_here
static void kind_pics_patch(Bytes& blk, size_t at, const Model& m, const KindPics& kp) {
    std::set<uint32_t> done;
    for (const APrim& p : m.prims) {
        if (p.rec < m.hdr || !done.insert(p.rec).second) continue;
        const size_t o = at + (p.rec - m.hdr);
        if (o + 16 > blk.size()) continue;
        const auto pg = kp.page.find(le16(&blk[o + 14]));
        if (pg != kp.page.end()) put16(&blk[o + 14], pg->second);
        const auto cl = kp.clut.find(le16(&blk[o + 10]));
        if (cl != kp.clut.end() && ((le16(&blk[o + 14]) >> 7) & 3) < 2) put16(&blk[o + 10], cl->second);
    }
}

static bool from_hex(const std::string& s, Bytes& out) {
    if (s.size() % 2) return false;
    out.clear();
    for (size_t i = 0; i < s.size(); i += 2) out.push_back((uint8_t)strtoul(s.substr(i, 2).c_str(), nullptr, 16));
    return true;
}

// 01.11.2026 (4.2.12): one record of cameras.json (raw, then the named fields over it) - the build and the studio
Bytes camera_rec_from_json(const json& x) {
    Bytes raw;
    if (!from_hex(x.value("raw", std::string()), raw) || raw.size() != 68) raw.assign(68, 0);
    raw[0] = (uint8_t)x.value("type", (int)raw[0]); raw[1] = (uint8_t)x.value("mask", (int)raw[1]);
    raw[2] = (uint8_t)x.value("camera", (int)raw[2]); raw[3] = (uint8_t)x.value("level", (int)raw[3]);
    if (x.count("zone")) for (int k = 0; k < 4; k++) { put16(&raw[4 + k * 4], (uint16_t)(int)x["zone"][k][0]); put16(&raw[6 + k * 4], (uint16_t)(int)x["zone"][k][1]); }
    if (x.count("zone2")) for (int k = 0; k < 4; k++) { put16(&raw[20 + k * 4], (uint16_t)(int)x["zone2"][k][0]); put16(&raw[22 + k * 4], (uint16_t)(int)x["zone2"][k][1]); }
    if (x.count("blend")) for (int k = 0; k < 4; k++) raw[36 + k] = (uint8_t)(int)x["blend"][k];
    if (x.count("target")) for (int k = 0; k < 3; k++) put16(&raw[44 + k * 2], (uint16_t)(int)x["target"][k]);
    if (x.count("eye")) for (int k = 0; k < 3; k++) put16(&raw[52 + k * 2], (uint16_t)(int)x["eye"][k]);
    if (x.count("extra")) put16(&raw[60], (uint16_t)(int)x["extra"]);
    return raw;
}

// 01.11.2026 (4.2.13): the rows of collision.json over c (the room's collision: what the file does not name stays) - the build
// and the studio's collision editor; false - err says what is wrong
bool collision_from_json(const json& j, Collision& c, std::string& err) {
    try {
        auto& rows = j.at("rows");
        if (rows.size() != 17) throw std::runtime_error("need 17 rows");
        for (int i = 0; i < 17; i++) {
            auto& row = rows[i];
            c.rows[i].pad = row.value("pad", 0);
            c.rows[i].spare = row.value("spare", 0u);
            c.floors[i].clear();
            c.walls[i].clear();
            for (auto& x : row.at("floors")) {
                FloorRec fl{};
                fl.type = x.value("type", 0); fl.flags = x.value("flags", 0); fl.pad = x.value("pad", 0);
                fl.x = x.at("x"); fl.z = x.at("z"); fl.sx = x.at("sx"); fl.sz = x.at("sz");
                for (int k = 0; k < 4; k++) fl.h[k] = x.at("h")[k];
                c.floors[i].push_back(fl);
            }
            for (auto& x : row.at("walls")) {
                WallRec w{};
                w.type = x.value("type", 0); w.flag = x.value("flag", 0); w.lvl_lo = x.value("level_from", 0); w.lvl_hi = x.value("level_to", 0);
                w.x = x.at("x"); w.z = x.at("z"); w.sx = x.at("sx"); w.sz = x.at("sz");
                w.attr = x.value("attr", 0); w.spare = x.value("spare", 0);
                c.walls[i].push_back(w);
            }
            if (c.floors[i].size() > 255 || c.walls[i].size() > 255) throw std::runtime_error("more than 255 records in a row");
        }
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

// 01.11.2026 (4.2.13): one zone of footsteps.json as the build writes it (20 bytes: the game's record of that number, raw, then
// the named fields over it) - the build and the studio's footsteps editor
Bytes footstep_rec_from_json(const json& x, const uint8_t* orig) {
    Bytes raw(20, 0);
    if (orig) memcpy(raw.data(), orig, 20);
    if (x.count("raw")) from_hex(x["raw"].get<std::string>(), raw);
    if (raw.size() != 20) raw.assign(20, 0);
    if (x.count("zone")) for (int k = 0; k < 4; k++) { put16(&raw[k * 4], (uint16_t)(int)x["zone"][k][0]); put16(&raw[2 + k * 4], (uint16_t)(int)x["zone"][k][1]); }
    raw[16] = (uint8_t)x.value("floor", x.value("level", (int)raw[16]));
    raw[17] = (uint8_t)x.value("material", x.value("value", (int)raw[17]));
    return raw;
}

static std::string uri_decode(const std::string& s) {
    std::string u;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) { u += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
        else u += s[i];
    }
    return u;
}

// секция в блоке: на месте, если влезает; иначе — в конец блока, указатель ptr[slot] переводится на новое место
static void place_section(Bytes& blk, uint32_t base, int slot, uint32_t old_off, uint32_t old_size, const Bytes& sec,
                          std::vector<std::string>& notes, const char* what) {
    if (sec.size() <= old_size) {
        memcpy(&blk[old_off], sec.data(), sec.size());
        if (old_size > sec.size()) memset(&blk[old_off + sec.size()], 0, old_size - sec.size());
        return;
    }
    while (blk.size() % 4) blk.push_back(0);
    uint32_t off = (uint32_t)blk.size();
    blk.insert(blk.end(), sec.begin(), sec.end());
    put32(&blk[slot * 4], base + off);
    notes.push_back(strfmt("%s grew %u -> %u bytes: moved to the end of the room block", what, old_size, (unsigned)sec.size()));
    section_old_place_clear(blk, base, old_off, old_size, notes, what);
}

// ---------------------------------------------------------------- движения: задания из glTF каталога
static void apply_jobs(const FileContent& fc, const std::vector<MotionJob>* jobs, std::map<int, Bytes>& mb, MotionResult& mr,
                       bool allow_relocate) {
    if (!jobs) return;
    for (const MotionJob& j : *jobs)
        apply_motion(*j.doc, j.doc_name, *j.actor, *j.anim, fc, j.set_index, j.motion, mb, mr, allow_relocate);
}

static void motion_report(const DiscFile& f, const MotionResult& mr, ConvertReport& rep, std::vector<std::string>& notes) {
    for (auto& e : mr.errors) { rep.errors++; rep.lines.push_back(f.name + ": " + e); }
    if (mr.changed) notes.push_back(strfmt("motions changed: %d", mr.changed));
    for (auto& n : mr.notes) notes.push_back("  " + n);
}

static bool convert_room_try(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep, bool allow_relocate,
                             bool& relocated, const std::vector<MotionJob>* jobs, PlacementCtx& pctx, bool edits);

// 13.12.2026 (S124, game modes - MODES_SPEC.md): a mode's room folder keeps only the mode's own files; the ones it has not got the game
// reads from the layers under it (his mod), and its DAT of the room takes the place of theirs - so it is built of them too
static std::mutex g_under_mu;
static fs::path g_under_top;
static std::vector<fs::path> g_under;

void convert_under_set(const fs::path& top, const std::vector<fs::path>& under) {
    std::lock_guard<std::mutex> lk(g_under_mu);
    g_under_top = top;
    g_under = under;
}

// the folders under pd of the layers under the mode (none: pd is not the mode's)
static std::vector<fs::path> under_of(const fs::path& pd) {
    std::vector<fs::path> out;
    std::lock_guard<std::mutex> lk(g_under_mu);
    if (g_under_top.empty() || pd.empty()) return out;
    const fs::path rel = pd.lexically_normal().lexically_relative(g_under_top.lexically_normal());
    if (rel.empty() || *rel.begin() == "..") return out;
    for (const fs::path& u : g_under) out.push_back(u / rel);
    return out;
}

// комната: сначала с перекладкой удлинённых движений в конец блока; не влезло в сектора — те же кадры на прежнем месте
bool convert_room(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep, const std::vector<MotionJob>* jobs,
                  PlacementCtx* pctx, bool edits) {
    PlacementCtx own;
    PlacementCtx& pc = pctx ? *pctx : own;
    auto merge = [&](const ConvertReport& r, bool built) {
        rep.built += r.built; rep.unchanged += r.unchanged; rep.errors += r.errors;
        rep.lines.insert(rep.lines.end(), r.lines.begin(), r.lines.end());
        if (built) for (auto& kv : r.places) rep.places[kv.first] = kv.second;   // (S81) of the room built only
        if (built) for (auto& kv : r.pieces) rep.pieces[kv.first] = kv.second;   // (S104)
    };
    ConvertReport r1;
    bool reloc = false;
    if (convert_room_try(d, f, pd, out, r1, true, reloc, jobs, pc, edits)) { merge(r1, true); return true; }
    if (!reloc) { merge(r1, false); return false; }
    ConvertReport r2;
    bool dummy = false;
    bool ok = convert_room_try(d, f, pd, out, r2, false, dummy, jobs, pc, edits);
    merge(r2, ok);
    return ok;
}

static bool convert_room_try(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep, bool allow_relocate,
                             bool& relocated, const std::vector<MotionJob>* jobs, PlacementCtx& pctx, bool edits) {
    relocated = false;
    const char* files[] = {"collision.json", "cameras.json", "footsteps.json", "triggers.json", "texts.json", "script.json",
                           "enemies.json", "items.json", "doors.json", "zones.json", "script.txt", "lights.json",
                           "polygon_uv.json"};
    bool any = jobs && !jobs->empty();
    // (S124) a file of the mode's room or, when it has not got it, of the layers under it; any: only the mode's own files make it
    // build the room
    const std::vector<fs::path> und = under_of(pd);
    auto pf = [&](const std::string& n) -> fs::path {
        std::error_code e2;
        if (pd.empty() || fs::exists(pd / u8path(n), e2)) return pd / u8path(n);
        for (const fs::path& u : und) if (fs::exists(u / u8path(n), e2)) return u / u8path(n);
        return pd / u8path(n);
    };
    auto has = [&](const char* n) { return !pd.empty() && fs::exists(pf(n)); };
    for (auto* n : files) if (!pd.empty() && fs::exists(pd / n)) any = true;
    const fs::path old_marker = pd.empty() ? fs::path() : pd / ".dcme_built.json";
    if (!any) {   // правок файла нет (папка — только меш и картинки): прежний свой вывод убрать
        if (marker_ours(out, old_marker)) drop_output(out, old_marker);
        return true;
    }
    Bytes orig;
    bool base_mods = false;
    if (!load_base(d, f, out, old_marker, orig, base_mods, rep)) return false;
    // 13.12.2026 (S124): a game mode's room with no file of the player's own in the mode - its base is the room the strongest
    // layer under it has: the player's own file there (not the studio's build, or kept under its build), else the disc as for that
    // layer's build. base_mods stays: the mode's own output goes when nothing changed (the game reads the layer's file then)
    bool base_under = false;
    if (!base_mods) {
        const std::vector<fs::path> uo = under_of(out);
        for (size_t i = 0; i < uo.size(); i++) {
            std::error_code e2;
            if (!fs::exists(uo[i], e2)) continue;
            Bytes b;
            if (!marker_ours(uo[i], i < und.size() ? und[i] / ".dcme_built.json" : fs::path())) base_under = read_file(uo[i], b);
            else if (fs::exists(player_base(uo[i]), e2)) base_under = read_file(player_base(uo[i]), b);
            if (base_under) orig.swap(b);
            break;
        }
    }
    FileContent fc;
    if (!analyze_raw(d, f, orig, fc) || !fc.is_room) { rep.errors++; rep.lines.push_back(f.name + ": not a room file"); return false; }
    auto ents = fc.ents;
    const int entry = fc.blocks[fc.room_block].entry;
    const uint32_t base = 0x80100000;
    std::vector<std::string> notes;
    std::string err;
    int applied = 0;
    // ---- движения (на своих местах в блоке — до правок секций); блоки вне блока комнаты — тоже в файл
    Bytes blk = fc.blocks[fc.room_block].data;
    std::map<int, Bytes> mb;
    {
        MotionResult mr;
        apply_jobs(fc, jobs, mb, mr, allow_relocate);
        motion_report(f, mr, rep, notes);
        if (!mr.errors.empty()) return false;
        if (mb.count(fc.room_block)) blk = mb[fc.room_block];
        if (mr.changed) applied++;
        relocated = mr.relocated > 0;
    }
    RoomInfo r;
    if (!parse_room(blk, base, r)) { rep.errors++; rep.lines.push_back(f.name + ": not a room block"); return false; }
    // ---- 10.11.2026 (S37): the textures of polygons of the room mesh (polygon_uv.json): their records' u, v, page, palette
    std::vector<PolyUV> poly_uv;   // 11.11.2026 (S38d): and on the copies of this room's polygons (piece_from_build)
    if (has("polygon_uv.json")) {
        json j;
        std::vector<PolyUV> list;
        if (!load_json(pf("polygon_uv.json"), j, err) || !polys_from_json(j, list, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": polygon_uv.json: " + err);
            return false;
        }
        std::vector<std::string> ln;
        const int done = polys_patch(blk, list, ln);
        poly_uv = list;
        for (auto& s : ln) notes.push_back("polygon_uv: " + s);
        if (done) applied++;
    }
    // ---- коллизия
    if (has("collision.json") && r.coll.ok) {
        json j;
        if (!load_json(pf("collision.json"), j, err)) { rep.errors++; rep.lines.push_back(f.name + ": collision.json: " + err); return false; }
        Collision c = r.coll;
        if (!collision_from_json(j, c, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": collision.json: " + err);
            return false;
        }
        Bytes sec = build_collision(c);
        place_section(blk, base, 2, r.coll.off, r.coll.size, sec, notes, "collision");
        applied++;
    }
    // ---- камеры
    if (has("cameras.json") && r.cam_off) {
        json j;
        if (!load_json(pf("cameras.json"), j, err)) { rep.errors++; rep.lines.push_back(f.name + ": cameras.json: " + err); return false; }
        Bytes sec(4, 0);
        try {
            auto& cams = j.at("cameras");
            put32(&sec[0], (uint32_t)cams.size());
            for (auto& x : cams) {
                Bytes raw = camera_rec_from_json(x);
                sec.insert(sec.end(), raw.begin(), raw.end());
            }
        } catch (const std::exception& e) {
            rep.errors++;
            rep.lines.push_back(f.name + ": cameras.json: " + e.what());
            return false;
        }
        place_section(blk, base, 3, r.cam_off, 4 + (uint32_t)r.cameras.size() * 68u, sec, notes, "cameras");
        applied++;
    }
    // ---- 09.11.2026 (S32): the lamps (lights.json, lights.h): the table of ptr[0] rebuilt - the game's lamps keep their numbers
    // (a deleted one stays switched off), the new ones at its end; the game reads ptr[0] when it enters the room (0x800554A0)
    if (has("lights.json") && !r.lights.empty()) {
        json j;
        std::vector<RoomLight> list;
        RoomLights g;
        if (!load_json(pf("lights.json"), j, err) || !lights_from_json(j, list, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": lights.json: " + err);
            return false;
        }
        if (!lights_parse(r.lights, g)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": lights.json: the room's lamp table is not read");
            return false;
        }
        std::vector<std::string> ln;
        const Bytes sec = lights_build(g, list, &ln);
        for (auto& s : ln) notes.push_back("lights: " + s);
        place_section(blk, base, 0, r.light_off, (uint32_t)r.lights.size(), sec, notes, "lights");
        applied++;
    }
    // ---- зоны звука шагов (hdr[6]; footsteps.json, прежнее имя — triggers.json)
    const char* steps = has("footsteps.json") ? "footsteps.json" : has("triggers.json") ? "triggers.json" : nullptr;
    if (steps && r.trig_off) {
        json j;
        if (!load_json(pf(steps), j, err)) { rep.errors++; rep.lines.push_back(f.name + ": " + steps + ": " + err); return false; }
        Bytes sec(4, 0);
        try {
            auto& tr = j.count("zones") ? j.at("zones") : j.at("triggers");
            put32(&sec[0], (uint32_t)tr.size());
            for (size_t i = 0; i < tr.size(); i++) {
                const Bytes raw = footstep_rec_from_json(tr[i], i < r.triggers.size() ? r.triggers[i].raw : nullptr);
                sec.insert(sec.end(), raw.begin(), raw.end());
            }
        } catch (const std::exception& e) {
            rep.errors++;
            rep.lines.push_back(f.name + ": " + steps + ": " + e.what());
            return false;
        }
        place_section(blk, base, 6, r.trig_off, 4 + (uint32_t)r.triggers.size() * 20u, sec, notes, "footstep zones");
        applied++;
    }
    // ---- скрипт: подпрограммы того же размера (байты как есть)
    if (has("script.json") && r.script_size) {
        json j;
        if (!load_json(pf("script.json"), j, err)) { rep.errors++; rep.lines.push_back(f.name + ": script.json: " + err); return false; }
        try {
            for (auto& s : j.at("subroutines")) {
                uint32_t off = s.at("offset"), size = s.at("size");
                Bytes b;
                if (!from_hex(s.at("bytes").get<std::string>(), b)) throw std::runtime_error("bad hex");
                if (b.size() != size) throw std::runtime_error(strfmt("subroutine %d: size changed (%u -> %u), not supported yet",
                                                                      s.value("index", -1), size, (unsigned)b.size()));
                if (r.script_off + off + size > blk.size()) throw std::runtime_error("offset outside the script");
                memcpy(&blk[r.script_off + off], b.data(), b.size());
            }
        } catch (const std::exception& e) {
            rep.errors++;
            rep.lines.push_back(f.name + ": script.json: " + e.what());
            return false;
        }
        applied++;
    }
    // ---- 06.10.2026: enemy kinds of other rooms (the Studio's enemy drop-down): model, motion table and motions of the kind
    // copied to the end of the room block (species.cpp); the records get the new addresses (the placement steps take this json)
    json enemies_put;
    bool have_put = false;
    Bytes modblk;                       // 06.10.2026: the block of the memory for mods (species_put; written at the end)
    std::vector<std::pair<uint32_t, Bytes>> foreign_blocks;   // 06.10.2026: other stages' code (banks) and table entries
    std::vector<OursBlock> pic_blocks;  // 31.10.2026: pictures of those kinds in this room's video memory (kind_pics_here)
    // 14.10.2026: enemies the scenario adds - "from ROOM MODEL MOTIONS" + kind -> model, motions, kind in this room
    std::map<std::string, std::array<uint32_t, 3>> from_put;
    // 08.11.2026 (STUDIO_REVIEW_1101 item 25): pieces of other rooms the script puts here - "ROOM GROUP" -> the copy's address
    std::set<std::string> piece_froms;
    std::map<std::string, uint32_t> piece_put;
    rep.pieces[f.stem];   // 05.12.2026 (S104): the room's copies built (none: the marks of its bake on copies are held)
    if (has("enemies.json") || has("script.txt")) {
        json j = json::object();
        if (has("enemies.json") && !load_json(pf("enemies.json"), j, err)) { rep.errors++; rep.lines.push_back(f.name + ": enemies.json: " + err); return false; }
        // 14.10.2026 (player: "the scene's raptor does not become an enemy after its scene - it flies about broken"): an enemy
        // line a scenario adds names a fighter of its kind ("from" after it, script_edit.h); its motions come in the same way
        // as a species of enemies.json - as extra records here, taken out again after the loop
        if (has("script.txt")) {
            Bytes t;
            read_file(pf("script.txt"), t);
            std::istringstream in(std::string(t.begin(), t.end()));
            std::string ln, prev;
            std::set<std::string> seen;
            if (!j.count("enemies")) j["enemies"] = json::array();
            while (std::getline(in, ln)) {
                const size_t p0 = ln.find_first_not_of(" \t");
                if (p0 == std::string::npos) continue;
                if (ln.compare(p0, 5, "from ") != 0) {
                    if (ln[p0] == '#' || ln[p0] == '@') prev = ln.substr(p0);
                    // 08.11.2026: a new command without a #label ("23 14 00 ...") is a line above a "from" as well
                    else if (p0 + 2 <= ln.size() && isxdigit((unsigned char)ln[p0]) && isxdigit((unsigned char)ln[p0 + 1]) &&
                             (p0 + 2 == ln.size() || ln[p0 + 2] == ' ' || ln[p0 + 2] == '\t'))
                        prev = "- " + ln.substr(p0);
                    continue;
                }
                char room[16] = {};
                unsigned mo = 0, mt = 0;
                const int nf = sscanf(ln.c_str() + p0 + 5, "%15s %x %x", room, &mo, &mt);
                std::istringstream ps(prev);
                std::string lab, op, slot, kind;
                ps >> lab >> op >> slot >> kind;
                if (op == "23") {   // 08.11.2026; 11.11.2026 (S38d): its one name, its polygons too (script_edit.h PieceFrom)
                    PieceFrom pf;
                    if (piece_from_parse(ln.substr(p0 + 5), pf)) piece_froms.insert(piece_from_text(pf));
                    continue;
                }
                if (nf != 3) continue;
                const std::string id = strfmt("%s %08X %08X %s", room, mo, mt, kind.c_str());
                if (op != "20" || seen.count(id)) continue;
                seen.insert(id);
                j["enemies"].push_back({{"kind", (int)strtol(kind.c_str(), nullptr, 16)}, {"script_from", id},
                                        {"species", {{"room", room}, {"model", strfmt("%08X", mo)}, {"motions", strfmt("%08X", mt)}, {"actor", "enemy"}}}});
            }
        }
        std::map<std::string, std::pair<uint32_t, uint32_t>> put;
        // 06.10.2026 (player: "where is adding any enemy to any room - all the dinosaurs"): a kind runs by its stage's table
        // (STn.BIN at 0x800E8000: kind -> its start function). A kind of another stage gets that stage's overlay as a bank in
        // the memory for mods (0x82E00000 + 128 KB each; the runtime runs it in place of the stage's window) and the room's
        // stage table gets the kind: at its own number when that is free here, else at a free one (the record takes it).
        auto stage_of = [](const std::string& room) { return room.size() >= 3 && room[2] >= '1' && room[2] <= '9' ? room[2] - '0' : 0; };
        const int tstage = stage_of(f.stem);
        uint32_t toff = 0, tent[32] = {};
        bool ttbl = false;
        if (tstage) {
            const DiscFile* so = d.find(strfmt("ST%d.BIN", tstage));
            Bytes ovl;
            ttbl = so && d.read_file(*so, ovl) && stage_kind_table(ovl, toff, tent);
        }
        std::map<int, int> bank_of;                   // source stage -> bank number
        std::map<int, Bytes> bank_img;                // bank number -> the overlay image (window size)
        std::map<std::pair<int, int>, int> slot_of;   // (source stage, kind) -> the kind's number in this room
        std::vector<std::pair<uint32_t, uint32_t>> tbl_patch;   // table address, value
        // 06.10.2026 (player: "the added dinosaurs have the sounds of other dinosaurs"): bank number -> (kind here, its room);
        // written as a note at the end of the bank (DCFKSND1) - Dino Crisis ME plays their sounds from those rooms' banks
        std::map<int, std::vector<std::pair<int, std::string>>> bank_note;
        auto foreign_kind = [&](json& e, const std::string& room) -> bool {
            const int sstage = stage_of(room), kind = e.value("kind", 0);
            if (!ttbl || !sstage || sstage == tstage || kind < 0 || kind > 31) return true;
            auto known = slot_of.find({sstage, kind});
            if (known != slot_of.end()) { e["kind"] = known->second; return true; }
            const DiscFile* so = d.find(strfmt("ST%d.BIN", sstage));
            Bytes ovl;
            uint32_t soff = 0, sent[32] = {};
            if (!so || !d.read_file(*so, ovl) || !stage_kind_table(ovl, soff, sent)) { err = strfmt("cannot read the table of stage %d", sstage); return false; }
            const uint32_t es = sent[kind];
            if (!es) { err = strfmt("kind %d has no start in stage %d", kind, sstage); return false; }
            uint32_t value = es;                                   // the program's own code: the same address everywhere
            const bool in_window = es >= kOverlayBase && es < 0x80100000u;
            if (in_window) {
                auto b = bank_of.find(sstage);
                if (b == bank_of.end()) {
                    if (bank_of.size() >= kForeignBanks) { err = "more than 8 stages of enemies in one room"; return false; }
                    const int nb = (int)bank_of.size();
                    b = bank_of.emplace(sstage, nb).first;
                    Bytes img = ovl;
                    img.resize(0x18000u, 0);                       // the whole window: the code's own data past the file starts at 0
                    bank_img[nb] = std::move(img);
                }
                value = kForeignBankBase + (uint32_t)b->second * kForeignBankSize + (es - kOverlayBase);
            }
            int slot = -1;
            if (tent[kind] == value || tent[kind] == 0) slot = kind;
            else
                for (int k = 3; k < 32 && slot < 0; k++) {
                    bool taken = tent[k] != 0;
                    for (auto& kv : slot_of) taken = taken || kv.second == k;
                    if (!taken) slot = k;
                }
            if (slot < 0) { err = "the stage's table of kinds is full"; return false; }
            if (tent[slot] != value) {
                tbl_patch.push_back({kOverlayBase + toff + (uint32_t)slot * 4u, value});
                tent[slot] = value;
            }
            slot_of[{sstage, kind}] = slot;
            if (in_window) bank_note[bank_of[sstage]].push_back({slot, room});
            if (slot != kind) e["kind"] = slot;
            notes.push_back(strfmt("kind %d of stage %d runs here as kind %d (%s)", kind, sstage, slot,
                                   in_window ? strfmt("its stage's code in bank %d", bank_of[sstage]).c_str() : "the program's code"));
            return true;
        };
        // 06.10.2026 (player: "the compsognathus has its texture shifted again"): a kind whose body this room has not has its
        // pictures elsewhere in video memory - and the room's video memory is full (pictures, frame, the common models). Its
        // model with its own pictures goes to mods\rooms\<ROOM>\kinds\<kind>_<ROOM>\ and kinds\index.txt: Dino Crisis ME draws
        // that body from there in this room only. Made again on every build.
        const fs::path kinds_dir = pd.empty() ? fs::path() : pd / "kinds";
        std::vector<std::string> kinds_index;
        if (!kinds_dir.empty()) { std::error_code ec2; fs::remove_all(kinds_dir, ec2); }
        // 31.10.2026: and its pictures into this room's video memory as well (kind_pics_here): "ROOM model" -> where they went
        std::map<std::string, KindPics> kind_pics;
        FileContent core;
        bool core_ok = false;
        Vram pics_tv;
        std::vector<uint8_t> pics_known, pics_taken;
        // 31.10.2026: its pictures into this room's video memory (kind_pics_here), once per "ROOM model". 01.11.2026 (4.2.14): body -
        // this room has the body in other pictures (the kind's model is copied only when they find a place here)
        auto pics_of = [&](const FileContent& sc, int part, const std::string& room, uint32_t mo, bool body) -> const KindPics& {
            const std::string pk = strfmt("%s %08X", room.c_str(), mo);
            auto kp = kind_pics.find(pk);
            if (kp == kind_pics.end()) {
                // the video memory of both rooms with CORE's over it (as the Studio's view, room_vram)
                auto with_core = [&](Vram& v) {
                    if (!core_ok) return;
                    for (const Upload& u : core.uploads)
                        for (int y = std::max(0, u.y); y < u.y + u.h && y < 512; y++)
                            for (int x = std::max(0, u.x); x < u.x + u.w && x < 1024; x++)
                                v.px[(size_t)y * 1024 + x] = core.vram.px[(size_t)y * 1024 + x];
                };
                if (pics_taken.empty()) {
                    if (const DiscFile* cf = d.find("CORE.DAT")) core_ok = analyze(d, *cf, core);
                    pics_tv = fc.vram;
                    with_core(pics_tv);
                    pics_known.assign((size_t)1024 * 512, 0);
                    for (const Upload& u : fc.uploads) pic_mark(pics_known, u.x, u.y, u.w, u.h);
                    if (core_ok) for (const Upload& u : core.uploads) pic_mark(pics_known, u.x, u.y, u.w, u.h);
                    pics_taken = pics_known;
                }
                Vram sv = sc.vram;
                with_core(sv);
                kp = kind_pics.emplace(pk, kind_pics_here(sc.actors[part].model, sv, pics_tv, pics_known, pics_taken)).first;
                // 01.11.2026 (batch1, review): only a kind whose pictures all found a place - a failed one may have placed some pages
                // before (kind_pics_here does not take their places), no model uses them, and they cost the header's entries
                if (kp->second.ok)
                    for (const OursBlock& b : kp->second.puts) pic_blocks.push_back(b);
                notes.push_back(kp->second.ok ? "its pictures in this room's video memory (the game's own drawing of it): " +
                                                    (kp->second.where.empty() ? std::string("all there already") : kp->second.where)
                                : body ? std::string("no free place in this room's video memory for its own pictures (pages x320..767, palette rows "
                                                     "498, 505..511): this room's model of the body, in this room's colors")
                                       : std::string("no free place in this room's video memory for its pictures (pages x320..767, "
                                                     "palette rows 498, 505..511): wrong colors whenever Dino Crisis ME does not draw it from kinds"));
            }
            return kp->second;
        };
        if (j.count("enemies"))
            for (auto& e : j["enemies"]) {
                if (!e.count("species") || !e["species"].is_object() || e.value("removed", false)) continue;
                const json& s = e["species"];
                const std::string room = upper(s.value("room", std::string()));
                if (room.empty() || room == f.stem) continue;
                if (!foreign_kind(e, room)) {
                    rep.errors++;
                    rep.lines.push_back(f.name + ": the enemy from " + room + ": " + err);
                    return false;
                }
                uint32_t mo = 0, mt = 0;
                try {
                    mo = (uint32_t)std::stoul(s.value("model", std::string("0")), nullptr, 16);
                    mt = (uint32_t)std::stoul(s.value("motions", std::string("0")), nullptr, 16);
                } catch (...) {}
                const std::string id = strfmt("%s %08X %08X", room.c_str(), mo, mt);
                auto it = put.find(id);
                if (it == put.end()) {
                    const DiscFile* sf = d.find(room + ".DAT");
                    FileContent sc;
                    if (!sf || !analyze(d, *sf, sc)) { rep.errors++; rep.lines.push_back(f.name + ": enemies.json: cannot read " + room); return false; }
                    uint32_t nm = 0, nt = 0;
                    bool own = false;
                    std::string note;
                    int part = -1;
                    for (size_t ai = 0; ai < sc.actors.size() && part < 0; ai++) {
                        const ActorPart& a = sc.actors[ai];
                        if (a.block >= 0 && a.block < (int)sc.blocks.size() && sc.blocks[a.block].dest + a.model.hdr == mo) part = (int)ai;
                    }
                    // 01.11.2026 (STUDIO_REVIEW_1101 4.2.14: a grey raptor of ST502 in ST401 came out green): this room's model of the
                    // same body serves only when it wears the same pictures; else the kind's model is copied and wears its own (below),
                    // when they find a place in this room's video memory - else this room's model, as before
                    bool body = false;
                    const bool look_here = species_own_model(sc, mo, fc, &body) != 0;
                    const bool repaint = body && !look_here && part >= 0 && pics_of(sc, part, room, mo, true).ok;
                    if (!species_put(sc, mo, mt, repaint ? nullptr : &fc, blk, base, 0x5D000, modblk, kModRamBase, nm, nt, own, note, err)) {
                        rep.errors++;
                        rep.lines.push_back(f.name + ": the enemy from " + room + ": " + err);
                        return false;
                    }
                    notes.push_back("an enemy kind of " + room + " put into the room: " + note);
                    if (!own && part >= 0) {   // 31.10.2026: its pictures into this room's video memory (kind_pics_here)
                        const KindPics& kp = pics_of(sc, part, room, mo, body);
                        if (kp.ok) {
                            if (nm >= kModRamBase) kind_pics_patch(modblk, nm - kModRamBase, sc.actors[part].model, kp);
                            else kind_pics_patch(blk, nm - base, sc.actors[part].model, kp);
                        }
                    }
                    // 01.11.2026 (4.2.14): not for a body this room has - Dino Crisis ME finds kinds\ by the body (its key has no page
                    // or palette), this room's own ones would wear the kind's pictures too
                    if (!own && !body && !kinds_dir.empty()) {
                        const std::string kname = s.value("actor", std::string("kind")) + "_" + room;
                        uint64_t key = 0;
                        if (part >= 0) {
                            const RamBlock& b = sc.blocks[sc.actors[part].block];
                            key = actor_key_blk(b.data, b.dest, sc.actors[part].model.hdr);
                        }
                        Exporter kx(d, kinds_dir, ExportOptions(), nullptr, false);
                        if (key && kx.write_model(sc, part, kinds_dir / u8path(kname), kname)) {
                            kinds_index.push_back(strfmt("actor %016llx rooms/%s/kinds/%s/%s.gltf", (unsigned long long)key, f.stem.c_str(),
                                                         kname.c_str(), kname.c_str()));
                            notes.push_back("its pictures: rooms\\" + f.stem + "\\kinds\\" + kname + " (drawn from there in this room)");
                        } else
                            notes.push_back("its pictures could not be written: wrong colors in this room");
                    }
                    it = put.emplace(id, std::make_pair(nm, nt)).first;
                }
                e["model"] = strfmt("%08X", it->second.first);
                e["motions"] = strfmt("%08X", it->second.second);
                have_put = true;
            }
        if (j.count("enemies")) {   // 14.10.2026: the scenario's enemies out again (their records are lines of the script)
            json keep = json::array();
            for (auto& e : j["enemies"]) {
                if (!e.count("script_from")) { keep.push_back(e); continue; }
                const json& sp = e["species"];
                const std::string mo = e.value("model", sp.value("model", std::string("0"))), mt = e.value("motions", sp.value("motions", std::string("0")));
                from_put[e["script_from"].get<std::string>()] = {(uint32_t)std::stoul(mo, nullptr, 16), (uint32_t)std::stoul(mt, nullptr, 16),
                                                                  (uint32_t)e.value("kind", 0)};
            }
            j["enemies"] = std::move(keep);
        }
        // 08.11.2026 (STUDIO_REVIEW_1101 item 25): the pieces of other rooms - that room's mesh group (a 12-byte header: its
        // triangles' and quads' pointers and counts, then triangles of 40 bytes and quads of 52, the corners in them) copied to
        // the end of the room block while it fits, else into the memory for mods, its two pointers moved; its pictures into
        // this room's video memory after the kinds' (kind_pics_here), the copy's polygons get the new pages and palettes
        for (const std::string& pf : piece_froms) {
            char room[16] = {};
            unsigned g = 0;
            if (sscanf(pf.c_str(), "%15s %x", room, &g) != 2) continue;
            const DiscFile* sf = d.find(std::string(room) + ".DAT");
            FileContent sc;
            if (!sf || !analyze(d, *sf, sc)) { rep.errors++; rep.lines.push_back(f.name + ": script.txt: cannot read " + room); return false; }
            const MeshPart* mp = nullptr;
            for (const MeshPart& m : sc.meshes)
                if (m.kind == "room" && m.block >= 0 && m.block < (int)sc.blocks.size()) { mp = &m; break; }
            int gi = -1;
            if (mp)
                for (size_t k = 0; k < mp->hdrs.size(); k++)
                    if (((sc.blocks[mp->block].dest + mp->hdrs[k]) & 0x1FFFFFu) == (g & 0x1FFFFFu)) { gi = (int)k; break; }
            const Bytes* sbp = mp ? &sc.blocks[mp->block].data : nullptr;
            const uint32_t h = gi >= 0 ? mp->hdrs[gi] : 0;
            if (gi < 0 || h + 12 > sbp->size()) {
                rep.errors++;
                rep.lines.push_back(f.name + ": script.txt: no mesh group " + strfmt("%08X", g) + " in " + room);
                return false;
            }
            const Bytes& sb = *sbp;
            uint32_t nt = le16(&sb[h + 8]), nq = le16(&sb[h + 10]), len = 12 + nt * 40u + nq * 52u;
            if (h + len > sb.size()) { rep.errors++; rep.lines.push_back(f.name + ": script.txt: the group " + pf + " runs past its block"); return false; }
            Bytes grp(sb.begin() + h, sb.begin() + h + len);
            // 11.11.2026 (S38d): a piece of picked polygons - only they, their corners less the middle of their box (pieces.h
            // piece_from_build); of this room - with the polygon textures of the mod on them (polygon_uv.json)
            PieceFrom pfr;
            const bool sub = piece_from_parse(pf, pfr) && pfr.polys;
            std::vector<MTri> sub_tris;
            if (sub) {
                std::string why;
                const bool here = upper(std::string(room) + ".DAT") == upper(f.name);
                if (!piece_from_build(sc, pfr, &grp, &sub_tris, nullptr, &why, here ? &poly_uv : nullptr)) {
                    rep.errors++;
                    rep.lines.push_back(f.name + ": script.txt: " + why);
                    return false;
                }
                nt = le16(&grp[8]);
                nq = le16(&grp[10]);
                len = (uint32_t)grp.size();
            }
            // its pictures: the pages and palettes its polygons take, as a kind's (kind_pics_here reads tpage, palette, corners)
            Model fm;
            for (const MTri& t : sub ? sub_tris : mp->tris) {
                if (!sub && t.group != (uint16_t)gi) continue;
                APrim p{};
                p.tpage = t.tpage; p.clut = t.clut;
                for (int k = 0; k < 3; k++) p.uv[k] = (uint16_t)(t.v[k].u | (t.v[k].v << 8));
                fm.prims.push_back(p);
            }
            auto core_over = [&](Vram& v) {
                if (!core_ok) return;
                for (const Upload& u : core.uploads)
                    for (int y = std::max(0, u.y); y < u.y + u.h && y < 512; y++)
                        for (int x = std::max(0, u.x); x < u.x + u.w && x < 1024; x++) v.px[(size_t)y * 1024 + x] = core.vram.px[(size_t)y * 1024 + x];
            };
            if (pics_taken.empty()) {   // as pics_of starts them: both rooms' video memory with CORE's over it
                if (const DiscFile* cf = d.find("CORE.DAT")) core_ok = analyze(d, *cf, core);
                pics_tv = fc.vram;
                core_over(pics_tv);
                pics_known.assign((size_t)1024 * 512, 0);
                for (const Upload& u : fc.uploads) pic_mark(pics_known, u.x, u.y, u.w, u.h);
                if (core_ok) for (const Upload& u : core.uploads) pic_mark(pics_known, u.x, u.y, u.w, u.h);
                pics_taken = pics_known;
            }
            Vram sv = sc.vram;
            core_over(sv);
            const KindPics kp = kind_pics_here(fm, sv, pics_tv, pics_known, pics_taken);
            if (kp.ok) {
                for (const OursBlock& b : kp.puts) pic_blocks.push_back(b);
                auto remap = [&](uint32_t o_page, uint32_t o_clut) {
                    const auto pg = kp.page.find(le16(&grp[o_page]));
                    if (pg != kp.page.end()) put16(&grp[o_page], pg->second);
                    const auto cl = kp.clut.find(le16(&grp[o_clut]));
                    if (cl != kp.clut.end() && ((le16(&grp[o_page]) >> 7) & 3) < 2) put16(&grp[o_clut], cl->second);
                };
                for (uint32_t i = 0; i < nt; i++) remap(12 + i * 40u + 24, 12 + i * 40u + 26);
                for (uint32_t i = 0; i < nq; i++) remap(12 + nt * 40u + i * 52u + 32, 12 + nt * 40u + i * 52u + 34);
            }
            // at the end of the room block while it fits (the limit the kinds' models keep), else in the memory for mods
            const bool in_room = ((blk.size() + 3u) & ~(size_t)3u) + len <= 0x5D000u;
            Bytes& to = in_room ? blk : modblk;
            to.resize((to.size() + 3u) & ~(size_t)3u, 0);
            const uint32_t addr = (in_room ? base : kModRamBase) + (uint32_t)to.size();
            put32(&grp[0], addr + 12);
            put32(&grp[4], addr + 12 + nt * 40u);
            to.insert(to.end(), grp.begin(), grp.end());
            piece_put[pf] = addr;
            {   // 03.12.2026 (S104): where the Studio's marks of its polygons go (the bake's group of the copy, its sig)
                PieceCopyPut& pc = rep.pieces[f.stem][pf];
                pc.addr = addr;
                pc.in_room = in_room;
                pc.nt = (uint16_t)nt;
                pc.nq = (uint16_t)nq;
                pc.sig = bake_sig(grp, 12, nt, 12 + nt * 40u, nq);
            }
            notes.push_back(strfmt("a piece of %s put into the room: %s, %u bytes at %08X (%s); its pictures: %s", room,
                                   sub ? strfmt("%u of its polygons (%s)", nt + nq, pf.substr(pf.find(' ') + 1).c_str()).c_str()
                                       : strfmt("its group %08X", g).c_str(), len, addr,
                                   in_room ? "the room block" : "the memory for mods",
                                   kp.ok ? (kp.where.empty() ? "all there already" : kp.where.c_str())
                                         : "no free place in this room's video memory (pages x320..767, palette rows 498, 505..511): wrong colors"));
        }
        if (have_put && has("enemies.json")) { enemies_put = std::move(j); applied++; }
        if (!kinds_index.empty()) {
            std::string t = "# Dino Crisis ME Studio: enemy kinds of this room drawn with their own pictures (made by the room's build)\n";
            for (auto& l : kinds_index) t += l + "\n";
            if (!write_text(kinds_dir / "index.txt", t)) { rep.errors++; rep.lines.push_back(f.name + ": cannot write kinds\\index.txt"); }
        }
        // 06.10.2026: blocks of ours for the kinds of other stages - the overlays as banks, then the table entries
        for (auto& kv : bank_img) foreign_blocks.push_back({kForeignBankBase + (uint32_t)kv.first * kForeignBankSize, std::move(kv.second)});
        for (auto& kv : bank_note) {                    // the note: "DCFKSND1", count, then {kind, 0, room[14]} per kind
            const size_t n = std::min<size_t>(kv.second.size(), 15);
            Bytes nb(16 + 16 * n, 0);
            memcpy(nb.data(), "DCFKSND1", 8);
            nb[8] = (uint8_t)n;
            for (size_t i = 0; i < n; i++) {
                uint8_t* p = nb.data() + 16 + i * 16;
                p[0] = (uint8_t)kv.second[i].first;
                memcpy(p + 2, kv.second[i].second.data(), std::min<size_t>(kv.second[i].second.size(), 13));
            }
            foreign_blocks.push_back({kForeignBankBase + (uint32_t)kv.first * kForeignBankSize + 0x1FF00u, std::move(nb)});
        }
        for (auto& p : tbl_patch) {
            Bytes w(4);
            put32(w.data(), p.second);
            foreign_blocks.push_back({p.first, std::move(w)});
        }
    }
    // ---- расстановка (на месте в байткоде; после script.json, чтобы правки полей были последними)
    const Bytes blk_pre_place = blk;   // 06.10.2026: for script.txt below - which lines the json edits changed
    for (const char* w : {"enemies", "items", "doors", "zones"}) {
        fs::path p = pf(std::string(w) + ".json");
        if (pd.empty() || !fs::exists(p)) continue;
        json j;
        if (std::string(w) == "enemies" && have_put) j = enemies_put;
        else if (!load_json(p, j, err)) { rep.errors++; rep.lines.push_back(f.name + ": " + w + ".json: " + err); return false; }
        if (!apply_room_placement(j, w, blk, r, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": " + w + ".json: " + err);
            return false;
        }
        applied++;
    }
    // ---- скрипт заново: script.txt (весь скрипт текстом), добавленные/убранные враги и предметы, тексты любой длины.
    // Всё, что ссылается внутрь скрипта (переходы, каталог, смещения текстов и таблиц), пересчитывается (script_edit.h).
    const bool want_script = has("script.txt") || has("texts.json") || has("enemies.json") || has("items.json");
    if (want_script && r.script_size) {
        RoomInfo r2;
        ScriptImage im;
        bool parsed = parse_room(blk, base, r2);
        // 14.10.2026: an enemy of another room has its model put at the end of the room block - right after the script when
        // that was the last section, and the script then "ran on" over it (its size is "to the next section or the end").
        // A script rebuilt in place wrote over the model (ST106: the raptor of a scenario scene crashed the game when it was
        // made; an enemies.json copy got by only because its script moved). The script is as long as it was.
        if (parsed && r2.script_off == r.script_off && r2.script_size > r.script_size) r2.script_size = r.script_size;
        if (!parsed || !script_decompose(blk, r2, im, err)) { rep.errors++; rep.lines.push_back(f.name + ": script: " + err); return false; }
        std::vector<ScriptAtom> atoms = im.atoms;
        if (has("script.txt")) {
            Bytes t;
            read_file(pf("script.txt"), t);
            // 01.11.2026 (STUDIO_REVIEW_1101 4.1): the format line - a script.txt of a newer Studio is told
            const std::string txt(t.begin(), t.end());
            const int fmt = script_text_format(txt);
            const std::string newer = fmt > kScriptTextFormat
                ? strfmt("made by a newer Studio (format %d, this one reads up to %d): update the Studio", fmt, kScriptTextFormat) : std::string();
            if (!script_from_text(im, txt, atoms, err)) {
                rep.errors++;
                rep.lines.push_back(f.name + ": script.txt: " + err + (newer.empty() ? std::string() : " - " + newer));
                return false;
            }
            if (!newer.empty()) rep.lines.push_back(f.name + ": script.txt: " + newer);
            for (auto& a : atoms) {   // 14.10.2026: an enemy of the scenario takes the fighter brought in above
                if (a.from.empty() || a.b.size() < 24) continue;
                if (a.b[0] == 0x23) {   // 08.11.2026 (item 25): a piece of another room takes its group brought in above
                    const auto pp = piece_put.find(upper(a.from));
                    if (pp == piece_put.end()) { rep.errors++; rep.lines.push_back(f.name + ": script.txt: the piece " + a.from + " was not brought in"); return false; }
                    put32(&a.b[8], pp->second);
                    continue;
                }
                auto fp = from_put.find(a.from + strfmt(" %02X", a.b[2]));
                if (fp == from_put.end()) { rep.errors++; rep.lines.push_back(f.name + ": script.txt: the fighter " + a.from + " was not brought in"); return false; }
                a.b[2] = (uint8_t)fp->second[2];
                put32(&a.b[16], fp->second[0]);
                put32(&a.b[20], fp->second[1]);
                notes.push_back("script.txt: an enemy of the scenario moves with the motions of " + a.from.substr(0, a.from.find(' ')));
            }
            // 06.10.2026 (end-to-end test, ST106): the text carries the record bytes as they were when it was written, so an
            // enemy moved in enemies.json went back to its old place once a piece was moved in script.txt. A line the text
            // left as it was takes the bytes the json edits gave it; a line changed in the text keeps the text.
            RoomInfo r0;
            ScriptImage im0;
            if (blk_pre_place != blk && parse_room(blk_pre_place, base, r0) && script_decompose(blk_pre_place, r0, im0, err)) {
                int merged = 0;
                for (auto& a : atoms) {
                    if (a.old < 0 || a.kind != ScriptAtom::OP) continue;
                    const int i0 = im0.find((uint32_t)a.old), ip = im.find((uint32_t)a.old);
                    if (i0 < 0 || ip < 0) continue;
                    if (a.b == im0.atoms[i0].b && im.atoms[ip].b != im0.atoms[i0].b) { a.b = im.atoms[ip].b; merged++; }
                }
                if (merged) notes.push_back(strfmt("script.txt: %d record(s) took the edits of the placement files", merged));
            }
            err.clear();
        }
        for (const char* w : {"enemies", "items"}) {
            const fs::path p = pf(std::string(w) + ".json");
            if (!has((std::string(w) + ".json").c_str())) continue;
            json j;
            if (std::string(w) == "enemies" && have_put) j = enemies_put;
            else if (!load_json(p, j, err)) { rep.errors++; rep.lines.push_back(f.name + ": " + w + ".json: " + err); return false; }
            bool structural = false;
            if (j.count(w))
                for (auto& e : j[w])
                    structural |= e.count("copy_of") > 0 || e.value("removed", false) ||
                                  (std::string(w) == "items" && (e.count("rx") || e.count("ry") || e.count("rz") || item_core_upright(e)));
            if (!structural) continue;
            pctx.ensure(d);   // 06.10.2026: enemies too - a new enemy gets a free death flag
            if (!room_placement_structure(j, w, atoms, pctx, notes, err)) { rep.errors++; rep.lines.push_back(f.name + ": " + w + ".json: " + err); return false; }
        }
        if (has("texts.json") && !r2.strings.empty()) {
            json j;
            if (!load_json(pf("texts.json"), j, err)) { rep.errors++; rep.lines.push_back(f.name + ": texts.json: " + err); return false; }
            try {
                for (auto& t : j.at("texts")) {
                    size_t i = t.at("index");
                    if (i >= r2.strings.size()) throw std::runtime_error(strfmt("text %d: no such text", (int)i));
                    const GameString& gs = r2.strings[i];
                    std::vector<uint16_t> codes;
                    std::string e;
                    if (!encode_text(t.at("text").get<std::string>(), codes, e)) throw std::runtime_error(strfmt("text %d: %s", (int)i, e.c_str()));
                    if (codes == gs.codes) continue;
                    int ai = -1;
                    for (size_t k = 0; k < atoms.size(); k++)
                        if (atoms[k].kind == ScriptAtom::STRING && atoms[k].old >= 0 && (uint64_t)atoms[k].old + atoms[k].text_from == gs.off - r2.script_off) ai = (int)k;
                    if (ai < 0) {   // строка не своим атомом (рядом с кодом) — как прежде: на месте, не длиннее
                        if (codes.size() > gs.codes.size())
                            throw std::runtime_error(strfmt("text %d can not be longer here (%d codes max)", (int)i, (int)gs.codes.size()));
                        codes.pop_back();
                        for (size_t k = 0; k + 1 < gs.codes.size(); k++) put16(&blk[gs.off + k * 2], k < codes.size() ? codes[k] : (uint16_t)0x8000);
                        put16(&blk[gs.off + (gs.codes.size() - 1) * 2], 0xA000);
                        continue;
                    }
                    if (!script_set_text(atoms[ai], codes, e)) throw std::runtime_error(strfmt("text %d: %s", (int)i, e.c_str()));
                }
            } catch (const std::exception& e) {
                rep.errors++;
                rep.lines.push_back(f.name + ": texts.json: " + e.what());
                return false;
            }
        }
        // строки, изменённые на месте (вне атомов), — уже в blk; пересобранная секция берёт атомы — разобрать заново не нужно:
        // атомы строк, которых правка на месте коснулась, не трогались (у таких строк нет своего атома)
        Bytes sec;
        if (!script_assemble(im, atoms, sec, err)) { rep.errors++; rep.lines.push_back(f.name + ": script: " + err); return false; }
        {   // 21.11.2026 (S81): where each command stands in the script built (ConvertReport::places; script_assemble's start)
            auto& pl = rep.places[f.stem];
            pl.clear();
            uint32_t pos = 0;
            for (const ScriptAtom& a : atoms) {
                if (a.old >= 0) pl[strfmt("%04X", (unsigned)a.old)] = strfmt("%04X", (unsigned)pos);
                else if (a.nid >= 0) pl[strfmt("N%d", a.nid)] = strfmt("%04X", (unsigned)pos);
                pos += (uint32_t)a.b.size();
            }
        }
        const Bytes cur(blk.begin() + r2.script_off, blk.begin() + r2.script_off + r2.script_size);
        if (sec != cur) {
            if (!script_install(blk, base, r2, sec, 0x5D000, notes, err, &im)) { rep.errors++; rep.lines.push_back(f.name + ": " + err); return false; }
            applied++;
        }
    }
    // прочие блоки файла с движениями (не блок комнаты)
    bool other_changed = false;
    for (auto& kv : mb)
        if (kv.first != fc.room_block && kv.second != fc.blocks[kv.first].data) other_changed = true;
    // ничего не изменилось (папку скопировали из source как есть) — файл не собираем, прежний свой вывод убираем
    if (blk == fc.blocks[fc.room_block].data && !other_changed) {
        drop_unchanged(out, old_marker, base_mods);
        if (edits) {   // (S158) its edit as "what to change", when one was there
            std::error_code e3;
            fs::remove(built_edits(out), e3);
        }
        rep.unchanged++;
        return true;
    }
    // блок комнаты живёт в 0x80100000..0x8015D000 (с 0x8015D000 — модель перехода DOOR*); самый большой на диске — 379 892 Б
    if (blk.size() > 0x5D000) {
        rep.errors++;
        rep.lines.push_back(strfmt("%s: the room block grew to %u bytes, the game has room for %u", f.name.c_str(), (unsigned)blk.size(), 0x5D000u));
        return false;
    }
    // 16.12.2026 (S155, the player: "Why does a save take several seconds every time? Can it be made shorter?"): Save builds the whole
    // package, and packing the room files was most of it (his 54 rooms: 4.3 s). The file is made of the base file, the room block, the
    // other blocks the motions changed and the blocks of ours; their sums are its mark's "pack_key" - the same at the next build and
    // the file there the one built (its sha1 in the mark): it is kept, not packed and written again. "pack1" - the packing's own
    // version (a change of rebuild_container, container_put_ours or the LZSS packer takes the next one)
    std::string pack_key;
    // 16.12.2026 (S158, versions stage 2): a room a package's build makes (Convert all, the merged rooms) - its edit as "what to
    // change" beside it (convert_out.h RoomEdits): the base's room block, the block built, the disc; written when the one there is
    // not of this build (the room's pack_key) and disc, else kept as it is
    RoomEdits ed;
    if (edits) {
        ed.room = f.stem;
        ed.disc = d.version_id;
        ed.disc_name = d.version_name;
        ed.base = base_mods ? "mods file" : base_under ? "mods file under the mode" : "disc";
        ed.base_file = &orig;
        ed.base_block = &fc.blocks[fc.room_block].data;
        ed.block = &blk;
        for (auto& kv : mb)
            if (kv.first != fc.room_block && kv.second != fc.blocks[kv.first].data) ed.other_blocks.push_back(kv.first);
        ed.ours = (int)pic_blocks.size() + (modblk.empty() ? 0 : 1) + (int)foreign_blocks.size();
    }
    auto edits_out = [&](const std::string& file_sha1) {
        if (!edits || room_edits_fresh(out, pack_key, d.version_id)) return;
        ed.key = pack_key;
        ed.out_file_sha1 = file_sha1;
        std::string e2;
        if (!room_edits_write(out, ed, e2)) notes.push_back("its edit as \"what to change\" (.dcme) is not written: " + e2);
    };
    {
        std::string s = strfmt("pack1 %u %d ", f.nsec, entry) + sha1_hex(orig.data(), orig.size()) + " " + sha1_hex(blk.data(), blk.size());
        for (auto& kv : mb)
            if (kv.first != fc.room_block && kv.second != fc.blocks[kv.first].data)
                s += strfmt(" b%d ", kv.first) + sha1_hex(kv.second.data(), kv.second.size());
        for (const OursBlock& b : pic_blocks) s += strfmt(" p%u %08X %u ", b.type, b.dest, b.param) + sha1_hex(b.plain.data(), b.plain.size());
        if (!modblk.empty()) s += strfmt(" m%08X ", kModRamBase) + sha1_hex(modblk.data(), modblk.size());
        for (auto& fb : foreign_blocks) s += strfmt(" f%08X ", fb.first) + sha1_hex(fb.second.data(), fb.second.size());
        pack_key = sha1_hex(s.data(), s.size());
        json mk0;
        std::string e0;
        std::error_code ec0;
        const fs::path m0 = built_marker(out);
        if (fs::exists(m0, ec0) && load_json(m0, mk0, e0) && mk0.value("pack_key", "") == pack_key && marker_ours(out, old_marker)) {
            const uint32_t have = (uint32_t)fs::file_size(out, ec0);
            if (have > f.nsec * 2048u)
                notes.push_back(strfmt("the room file grew past its place on the disc (%u -> %u sectors): Dino Crisis ME reads it from mods",
                                       f.nsec, (unsigned)((have + 2047u) / 2048u)));
            if (!modblk.empty())
                notes.push_back(strfmt("memory for mods: %u bytes at %08X (enemies from other rooms; the room block has its own room)",
                                       (unsigned)modblk.size(), kModRamBase));
            if (!foreign_blocks.empty()) notes.push_back(strfmt("%d block(s) for enemy kinds of other stages", (int)foreign_blocks.size()));
            if (!pic_blocks.empty()) notes.push_back(strfmt("%d upload(s) of pictures of enemy kinds of other rooms", (int)pic_blocks.size()));
            if (!d.version_id.empty() && mk0.value("disc", "") != d.version_id) {   // (S158) a mark written before: the disc, once
                mark_disc(mk0, d);
                write_marker(out, mk0, old_marker);
            }
            edits_out(mk0.value("output_sha1", ""));   // (S158)
            rep.built++;
            rep.lines.push_back(strfmt("%s: built from %d change(s) on top of the %s (%u bytes of %u) - the same as the file there, kept",
                                       f.name.c_str(), applied, base_mods ? "file in mods" : base_under ? "room under the mode" : "disc file",
                                       have, f.nsec * 2048u));
            for (auto& n : notes) rep.lines.push_back("  " + n);
            return true;
        }
    }
    Bytes file;
    if (!rebuild_container(orig, ents, entry, blk, f.nsec * 2048u, file, err, true)) {
        rep.errors++;
        rep.lines.push_back(f.name + ": " + err);
        for (auto& n : notes) rep.lines.push_back("  " + n);   // 06.10.2026: what the edits did, so the reason is seen
        return false;
    }
    if (file.size() > f.nsec * 2048u)
        notes.push_back(strfmt("the room file grew past its place on the disc (%u -> %u sectors): Dino Crisis ME reads it from mods",
                               f.nsec, (unsigned)((file.size() + 2047u) / 2048u)));
    const uint32_t file_room = std::max<uint32_t>(f.nsec * 2048u, (uint32_t)file.size());
    for (auto& kv : mb) {
        if (kv.first == fc.room_block || kv.second == fc.blocks[kv.first].data) continue;
        auto e2 = parse_container(file);
        Bytes rebuilt;
        if (!rebuild_container(file, e2, fc.blocks[kv.first].entry, kv.second, file_room, rebuilt, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": " + err);
            return false;
        }
        file.swap(rebuilt);
    }
    {   // 06.10.2026: models and motions of enemies from other rooms - the memory for mods. Blocks of ours left by an earlier
        // build of a mods file go first: a build without them must not keep a stale one
        // 31.10.2026: the pictures go before the room's RAM blocks, as its own uploads (container_put_ours)
        std::vector<OursBlock> ours = pic_blocks;
        const int n_pics = (int)pic_blocks.size(), n_foreign = (int)foreign_blocks.size();
        if (!modblk.empty()) { OursBlock b; b.dest = kModRamBase; b.plain = modblk; ours.push_back(std::move(b)); }
        for (auto& fb : foreign_blocks) { OursBlock b; b.dest = fb.first; b.plain = std::move(fb.second); ours.push_back(std::move(b)); }
        bool had_ours = false;
        for (auto& e : parse_container(file)) had_ours = had_ours || ours_entry(e) || ours_pic(file, e);
        if ((!ours.empty() || had_ours) && !container_put_ours(file, ours, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": " + err);
            return false;
        }
        if (!modblk.empty())
            notes.push_back(strfmt("memory for mods: %u bytes at %08X (enemies from other rooms; the room block has its own room)",
                                   (unsigned)modblk.size(), kModRamBase));
        if (n_foreign) notes.push_back(strfmt("%d block(s) for enemy kinds of other stages", n_foreign));
        if (n_pics) notes.push_back(strfmt("%d upload(s) of pictures of enemy kinds of other rooms", n_pics));
    }
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    if (!keep_player_file(f, out, old_marker, rep)) return false;
    if (!write_file(out, file.data(), file.size())) { rep.errors++; rep.lines.push_back(f.name + ": cannot write " + path_u8(out)); return false; }
    json mk = {{"source", f.name}, {"base", base_mods ? "mods file" : base_under ? "mods file under the mode" : "disc"}, {"applied", applied}, {"output_sha1", sha1_hex(file.data(), file.size())},
               {"pack_key", pack_key}};   // (S155)
    mark_disc(mk, d);   // (S158)
    write_marker(out, mk, old_marker);
    edits_out(mk.value("output_sha1", ""));   // (S158)
    rep.built++;
    std::string line = strfmt("%s: built from %d change(s) on top of the %s (%u bytes of %u)", f.name.c_str(), applied,
                              base_mods ? "file in mods" : base_under ? "room under the mode" : "disc file", (unsigned)file.size(), f.nsec * 2048u);
    rep.lines.push_back(line);
    for (auto& n : notes) rep.lines.push_back("  " + n);
    return true;
}

// ---------------------------------------------------------------- экраны: image.png 320x240 → картинка в блоке файла

// персонажи (CORE, P/H) и переходы: движения из glTF каталога
static bool convert_motions_file(Disc& d, const DiscFile& f, const fs::path& out, ConvertReport& rep, const std::vector<MotionJob>* jobs) {
    if (!jobs || jobs->empty()) {
        if (marker_ours(out, fs::path())) drop_output(out, fs::path());
        return true;
    }
    Bytes orig;
    bool base_mods = false;
    if (!load_base(d, f, out, fs::path(), orig, base_mods, rep)) return false;
    FileContent fc;
    if (!analyze_raw(d, f, orig, fc)) { rep.errors++; rep.lines.push_back(f.name + ": cannot read"); return false; }
    std::map<int, Bytes> mb;
    MotionResult mr;
    std::vector<std::string> notes;
    apply_jobs(fc, jobs, mb, mr, true);
    motion_report(f, mr, rep, notes);
    if (!mr.errors.empty()) return false;
    Bytes file = orig;
    int blocks = 0;
    for (auto& kv : mb) {
        if (kv.second == fc.blocks[kv.first].data) continue;
        auto ents = parse_container(file);
        Bytes rebuilt;
        std::string err;
        if (!rebuild_container(file, ents, fc.blocks[kv.first].entry, kv.second, f.nsec * 2048u, rebuilt, err)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": " + err);
            return false;
        }
        file.swap(rebuilt);
        blocks++;
    }
    if (!blocks) {
        drop_unchanged(out, fs::path(), base_mods);
        rep.unchanged++;
        return true;
    }
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    if (!keep_player_file(f, out, fs::path(), rep)) return false;
    if (!write_file(out, file.data(), file.size())) { rep.errors++; rep.lines.push_back(f.name + ": cannot write " + path_u8(out)); return false; }
    json mk = {{"source", f.name}, {"base", base_mods ? "mods file" : "disc"}, {"output_sha1", sha1_hex(file.data(), file.size())}};
    mark_disc(mk, d);   // (S158)
    write_marker(out, mk, fs::path());
    rep.built++;
    rep.lines.push_back(strfmt("%s: motions -> %u bytes of %u", f.name.c_str(), (unsigned)file.size(), f.nsec * 2048u));
    for (auto& n : notes) rep.lines.push_back("  " + n);
    return true;
}

// картинки предметов: item_NNN.png (96×64) → запись NNN файла ITEM.DAT / ITEM2.DAT (палитра — по картинке)
bool convert_items(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep) {
    std::vector<std::pair<int, fs::path>> pngs;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(pd, ec)) {
        std::string n = path_u8(e.path().filename());
        int id = -1;
        if (sscanf(n.c_str(), "item_%d.png", &id) == 1 && id >= 0 && id < kItemCount) pngs.push_back({id, e.path()});
    }
    const fs::path old_marker = pd / ".dcme_built.json";
    if (pngs.empty()) {
        if (marker_ours(out, old_marker)) drop_output(out, old_marker);
        return true;
    }
    Bytes orig;
    bool base_mods = false;
    if (!load_base(d, f, out, old_marker, orig, base_mods, rep)) return false;
    if (orig.size() < (size_t)kItemCount * 5 * 2048) { rep.errors++; rep.lines.push_back(f.name + ": not an item picture file"); return false; }
    Bytes file = orig;
    int applied = 0;
    for (auto& [id, p] : pngs) {
        int w = 0, h = 0, n = 0;
        Bytes png;
        read_file(p, png);
        unsigned char* px = stbi_load_from_memory(png.data(), (int)png.size(), &w, &h, &n, 4);
        if (!px) { rep.errors++; rep.lines.push_back(f.name + ": " + path_u8(p.filename()) + ": not a PNG"); return false; }
        if (w != kItemW || h != kItemH) {
            stbi_image_free(px);
            rep.errors++;
            rep.lines.push_back(strfmt("%s: %s is %dx%d, must be %dx%d", f.name.c_str(), path_u8(p.filename()).c_str(), w, h, kItemW, kItemH));
            return false;
        }
        std::vector<uint32_t> was;
        item_decode(&file[(size_t)id * 5 * 2048], was);
        if (memcmp(was.data(), px, was.size() * 4) != 0) {
            item_encode((const uint32_t*)px, &file[(size_t)id * 5 * 2048]);
            applied++;
        }
        stbi_image_free(px);
    }
    Bytes disc;
    d.read_file(f, disc);
    if (file == disc || !applied) {
        drop_unchanged(out, old_marker, base_mods);
        rep.unchanged++;
        return true;
    }
    if (!keep_player_file(f, out, old_marker, rep)) return false;
    if (!write_file(out, file.data(), file.size())) { rep.errors++; rep.lines.push_back(f.name + ": cannot write " + path_u8(out)); return false; }
    json mk = {{"source", f.name}, {"base", base_mods ? "mods file" : "disc"}, {"output_sha1", sha1_hex(file.data(), file.size())}};
    mark_disc(mk, d);   // (S158)
    write_marker(out, mk, old_marker);
    rep.built++;
    rep.lines.push_back(strfmt("%s: %d picture(s)", f.name.c_str(), applied));
    return true;
}

// программа игры: door_scenes.json, items.json, texts.json → mods\other\SLUS_009.22 (данные игра берёт при старте)
// оверлей этапа: roster.json → mods\other\STn.BIN
bool convert_other(Disc& d, const DiscFile& f, const fs::path& pd, const fs::path& out, ConvertReport& rep) {
    const bool is_exe = upper(f.name) == "SLUS_009.22";
    std::vector<std::string> parts = is_exe ? std::vector<std::string>{"door_scenes", "items", "texts"} : std::vector<std::string>{"roster"};
    bool any = false;
    for (auto& p : parts) any |= fs::exists(pd / (p + ".json"));
    // 08.11.2026 (review 4.4): the codes of keypads and safes - one file for every stage (a code is in two or three overlays)
    const fs::path codes_json = pd.parent_path() / "codes.json";
    const bool codes = !is_exe && f.stem.size() == 3 && f.stem[2] >= '1' && f.stem[2] <= '9' && fs::exists(codes_json);
    any |= codes;
    const fs::path old_marker = pd / ".dcme_built.json";
    if (!any) {
        if (marker_ours(out, old_marker)) drop_output(out, old_marker);
        return true;
    }
    Bytes orig;
    bool base_mods = false;
    if (!load_base(d, f, out, old_marker, orig, base_mods, rep)) return false;
    Bytes disc;
    d.read_file(f, disc);
    Bytes file = orig;
    for (auto& p : parts) {
        fs::path jp = pd / (p + ".json");
        if (!fs::exists(jp)) continue;
        json j;
        std::string err;
        bool ok = load_json(jp, j, err);
        if (ok) ok = is_exe ? apply_exe(j, p.c_str(), file, err) : apply_roster(j, file, f.stem[2] - '0', err);
        if (!ok) { rep.errors++; rep.lines.push_back(f.name + ": " + p + ".json: " + err); return false; }
    }
    if (codes) {
        json j;
        std::string err;
        bool ok = load_json(codes_json, j, err);
        if (ok) ok = apply_codes(j, file, f.stem[2] - '0', err);
        if (!ok) { rep.errors++; rep.lines.push_back(f.name + ": codes.json: " + err); return false; }
    }
    if (file == disc) {
        drop_unchanged(out, old_marker, base_mods);
        rep.unchanged++;
        return true;
    }
    if (!keep_player_file(f, out, old_marker, rep)) return false;
    if (!write_file(out, file.data(), file.size())) { rep.errors++; rep.lines.push_back(f.name + ": cannot write " + path_u8(out)); return false; }
    json mk = {{"source", f.name}, {"base", base_mods ? "mods file" : "disc"}, {"output_sha1", sha1_hex(file.data(), file.size())}};
    mark_disc(mk, d);   // (S158)
    write_marker(out, mk, old_marker);
    size_t diff = 0;
    for (size_t i = 0; i < file.size() && i < disc.size(); i++) diff += file[i] != disc[i];
    rep.built++;
    rep.lines.push_back(strfmt("%s: %u bytes changed", f.name.c_str(), (unsigned)diff));
    return true;
}

// ---------------------------------------------------------------- меши из glTF → mods\<папка>\index.txt
// Строка: actor|group, ключ (hex), путь от mods [\t узел]. Ключ — по содержимому (library.cpp, как dc_meshrep.cpp): одна
// строка — модель подменяется во всех файлах и комнатах, где она есть. В список — только изменённое (meshsig.h).
static const char* kMeshIndexHead = "# Dino Crisis ME Studio: meshes from glTF (actor|group, key, path from mods, tab node)";

// модель в папке: <id>.gltf / <id>.glb, иначе единственный glTF папки
static fs::path find_model(const fs::path& dir, const std::string& id, std::string& note) {
    for (const char* ext : {".gltf", ".glb"}) {
        fs::path p = dir / u8path(id + ext);
        if (fs::exists(p)) return p;
    }
    std::error_code ec;
    std::vector<fs::path> all;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        const std::string x = upper(path_u8(e.path().extension()));
        if (e.is_regular_file() && (x == ".GLTF" || x == ".GLB")) all.push_back(e.path());
    }
    if (all.size() == 1) return all[0];
    if (all.size() > 1) note = strfmt("%d models and none is named %s.gltf: skipped", (int)all.size(), id.c_str());
    return fs::path();
}

static std::vector<std::string> missing_images(const GDoc& d, const fs::path& gp) {
    std::vector<std::string> out;
    if (!d.j.count("images")) return out;
    for (auto& im : d.j["images"]) {
        const std::string uri = im.value("uri", "");
        if (uri.empty() || uri.rfind("data:", 0) == 0) continue;
        if (!fs::exists(gp.parent_path() / u8path(uri_decode(uri)))) out.push_back(uri);
    }
    return out;
}

struct CatalogOut {
    std::map<std::string, std::vector<std::string>> index;   // папка mods → строки
    MotionJobs jobs;
};

// модель изменена → строка; картинки модели должны лежать рядом (игра их читает сама)
static bool accept_mesh(const GDoc& doc, const fs::path& gp, const std::string& rel, ConvertReport& rep) {
    auto miss = missing_images(doc, gp);
    if (miss.empty()) return true;
    rep.errors++;
    rep.lines.push_back(rel + ": no picture " + miss[0] + " next to the model (the game reads it from there)");
    return false;
}

static void convert_catalog(Disc& d, const Library& lib, const fs::path& mods, CatalogOut& out, ConvertReport& rep, ExportLog* log) {
    std::error_code ec;
    // 06.10.2026 (игрок: «разные костюмы Регины — разные модели… остальные костюмы не должны быть тронуты»): заменённые
    // костюмы Регины — правка «оружия в руке» (в нём кисть костюма; у двух костюмов меш бывает один и тот же: H20 = H22)
    // действует только при них (поле actor= строки; игра сверяет модель персонажа); ни один не заменён — при любом
    std::vector<uint64_t> regina_replaced;
    // ---- персонажи: меш (actor) и движения (<набор>_<NN> во все файлы набора)
    for (const LibActor& la : lib.actors) {
        if (log && log->cancel) return;
        const fs::path dir = mods / "characters" / u8path(la.id);
        if (!fs::is_directory(dir, ec)) continue;
        if (log) { std::lock_guard<std::mutex> lk(log->mu); log->current = "characters\\" + la.id; }
        std::string note;
        const fs::path gp = find_model(dir, la.id, note);
        if (!note.empty()) rep.lines.push_back("characters\\" + la.id + ": " + note);
        if (gp.empty()) continue;
        const std::string rel = rel_to(gp, mods);
        auto doc = std::make_shared<GDoc>();
        std::string err;
        if (!doc->load(gp, err)) { rep.errors++; rep.lines.push_back(rel + ": " + err); continue; }
        FileContent c;
        if (!analyze(d, *la.at.f, c) || la.at.part < 0 || la.at.part >= (int)c.actors.size()) {
            rep.errors++;
            rep.lines.push_back(rel + ": cannot read " + la.at.f->name);
            continue;
        }
        auto ap = std::make_shared<ActorPart>(c.actors[la.at.part]);
        SigMesh so, sm;
        sig_actor(*ap, c.vram, so);
        if (!sig_gltf(*doc, "", true, sm, err)) { rep.errors++; rep.lines.push_back(rel + ": " + err); }
        else if (!sig_same(so, sm) && accept_mesh(*doc, gp, rel, rep)) {
            out.index["characters"].push_back(strfmt("actor %016llx %s", (unsigned long long)la.key, rel.c_str()));
            if (la.kind == "regina") regina_replaced.push_back(la.key);
            rep.lines.push_back(strfmt("%s: the model is replaced everywhere (%d file(s))", rel.c_str(), 1 + (int)la.also.size()));
            rep.built++;
        }
        // движения: анимация <набор>_<NN> — движение каталога, во все его места (тот же раптор в 15 комнатах — одна правка)
        int unknown = 0;
        for (auto& an : doc->anims) {
            const int m = lib.motion(an.name);
            if (m < 0) { unknown++; continue; }
            const LibMotion& lm = lib.motions[m];
            if (lm.nbones != (int)ap->model.bones.size()) continue;
            out.jobs[lm.at.f].push_back({doc, rel, ap, &an, lm.at.set, lm.at.motion});
            for (auto& pl : lm.also) out.jobs[pl.f].push_back({doc, rel, ap, &an, pl.set, pl.motion});
        }
        if (unknown) rep.lines.push_back(strfmt("%s: %d animation(s) with names not from the game (<set>_<NN>): not used", rel.c_str(), unknown));
    }
    // ---- движения сцен комнат (06.10.2026): rooms\<КОМНАТА>\scene\*.gltf — анимации <набор>_<NN> на скелете Регины,
    // в каждое место движения (как у персонажа)
    if (const LibActor* rg = lib.actor("regina")) {
        FileContent rc;
        std::shared_ptr<ActorPart> rap;
        for (auto& kv : lib.scene_motions) {
            if (log && log->cancel) return;
            const fs::path dir = mods / "rooms" / u8path(kv.first->stem) / "scene";
            if (!fs::is_directory(dir, ec)) continue;
            for (auto& e : fs::directory_iterator(dir, ec)) {
                const std::string x = upper(path_u8(e.path().extension()));
                if (!e.is_regular_file() || (x != ".GLTF" && x != ".GLB")) continue;
                if (!rap) {
                    if (!analyze(d, *rg->at.f, rc) || rg->at.part < 0 || rg->at.part >= (int)rc.actors.size()) break;
                    rap = std::make_shared<ActorPart>(rc.actors[rg->at.part]);
                }
                const std::string rel = rel_to(e.path(), mods);
                auto doc = std::make_shared<GDoc>();
                std::string err;
                if (!doc->load(e.path(), err)) { rep.errors++; rep.lines.push_back(rel + ": " + err); continue; }
                int used = 0, unknown = 0;
                for (auto& an : doc->anims) {
                    const int m = lib.motion(an.name);
                    if (m < 0) { unknown++; continue; }
                    const LibMotion& lm = lib.motions[m];
                    if (lm.nbones != (int)rap->model.bones.size()) continue;
                    out.jobs[lm.at.f].push_back({doc, rel, rap, &an, lm.at.set, lm.at.motion});
                    for (auto& pl : lm.also) out.jobs[pl.f].push_back({doc, rel, rap, &an, pl.set, pl.motion});
                    used++;
                }
                if (unknown) rep.lines.push_back(strfmt("%s: %d animation(s) with names not from the game (<set>_<NN>): not used", rel.c_str(), unknown));
                (void)used;
            }
        }
    }
    // ---- неподвижные меши: оружие, оружие в руке, предметы, переходы
    for (const LibMesh& lm : lib.meshes) {
        if (log && log->cancel) return;
        const fs::path dir = mods / u8path(lm.cat) / u8path(lm.id);
        if (!fs::is_directory(dir, ec)) continue;
        if (log) { std::lock_guard<std::mutex> lk(log->mu); log->current = lm.cat + "\\" + lm.id; }
        std::string note;
        const fs::path gp = find_model(dir, lm.id, note);
        if (!note.empty()) rep.lines.push_back(lm.cat + "\\" + lm.id + ": " + note);
        if (gp.empty()) continue;
        const std::string rel = rel_to(gp, mods);
        GDoc doc;
        std::string err;
        if (!doc.load(gp, err)) { rep.errors++; rep.lines.push_back(rel + ": " + err); continue; }
        FileContent c;
        if (!analyze(d, *lm.at.f, c) || lm.at.part < 0 || lm.at.part >= (int)c.meshes.size()) {
            rep.errors++;
            rep.lines.push_back(rel + ": cannot read " + lm.at.f->name);
            continue;
        }
        const MeshPart& mp = c.meshes[lm.at.part];
        const bool by_group = mp.hdrs.size() > 1;
        int changed = 0;
        bool bad = false;
        std::vector<std::string> names;
        for (size_t gi = 0; gi < mp.hdrs.size() && gi < lm.keys.size(); gi++) {
            const std::string node = by_group ? strfmt("group_%02d", (int)gi) : std::string();
            names.push_back(node);
            SigMesh so, sm;
            sig_static(mp, c.vram, by_group ? (int)gi : -1, so);
            if (!sig_gltf(doc, node, false, sm, err)) {
                if (by_group) rep.lines.push_back(rel + ": " + err + " (the group is left as in the game)");
                else { rep.errors++; rep.lines.push_back(rel + ": " + err); bad = true; }
                continue;
            }
            if (sig_same(so, sm)) continue;
            if (!changed && !accept_mesh(doc, gp, rel, rep)) { bad = true; break; }
            std::string line = strfmt("group %016llx %s", (unsigned long long)lm.keys[gi], rel.c_str()) + (by_group ? "\t" + node : "");
            if (lm.kind == "in_hand" && !regina_replaced.empty()) {
                line += (by_group ? "" : "\t") + std::string("\tactor=");
                for (size_t k = 0; k < regina_replaced.size(); k++) line += strfmt(k ? ",%016llx" : "%016llx", (unsigned long long)regina_replaced[k]);
            }
            out.index[lm.cat].push_back(line);
            changed++;
        }
        if (bad) continue;
        if (by_group)
            for (auto& n : nodes_outside(doc, names)) rep.lines.push_back(rel + ": node " + n + " is outside group_NN: the game does not see it");
        if (changed) {
            if (lm.kind == "in_hand" && !regina_replaced.empty())
                rep.lines.push_back(strfmt("%s: %d group(s) replaced, only with the replaced costume(s) of Regina", rel.c_str(), changed));
            else
                rep.lines.push_back(strfmt("%s: %d group(s) replaced everywhere (%d file(s))", rel.c_str(), changed, 1 + (int)lm.also.size()));
            rep.built++;
        }
    }
    // ---- тела комнат: группа (group_NN) — по ключу содержимого (та же группа в комнате-двойнике меняется тоже)
    for (auto& f : d.files) {
        if (log && log->cancel) return;
        if (f.cat != "rooms" || f.stream) continue;
        const fs::path dir = mods / "rooms" / u8path(f.stem);
        if (!fs::is_directory(dir, ec)) continue;
        std::string note;
        const fs::path gp = find_model(dir, f.stem, note);
        if (!note.empty()) rep.lines.push_back("rooms\\" + f.stem + ": " + note);
        if (gp.empty()) continue;
        if (log) { std::lock_guard<std::mutex> lk(log->mu); log->current = "rooms\\" + f.stem; }
        const std::string rel = rel_to(gp, mods);
        GDoc doc;
        std::string err;
        if (!doc.load(gp, err)) { rep.errors++; rep.lines.push_back(rel + ": " + err); continue; }
        FileContent c;
        if (!analyze(d, f, c)) { rep.errors++; rep.lines.push_back(rel + ": cannot read " + f.name); continue; }
        const MeshPart* mp = nullptr;
        for (auto& m : c.meshes) if (m.kind == "room" && m.block >= 0) { mp = &m; break; }
        if (!mp) continue;
        const RamBlock& b = c.blocks[mp->block];
        const bool by_group = mp->hdrs.size() > 1;
        int changed = 0;
        bool bad = false;
        std::vector<std::string> names;
        for (size_t gi = 0; gi < mp->hdrs.size(); gi++) {
            const std::string node = by_group ? strfmt("group_%02d", (int)gi) : std::string();
            names.push_back(node);
            SigMesh so, sm;
            sig_static(*mp, c.vram, by_group ? (int)gi : -1, so);
            if (!sig_gltf(doc, node, false, sm, err)) {
                if (by_group) rep.lines.push_back(rel + ": " + err + " (the group is left as in the game)");
                else { rep.errors++; rep.lines.push_back(rel + ": " + err); bad = true; }
                continue;
            }
            if (sig_same(so, sm)) continue;
            if (!changed && !accept_mesh(doc, gp, rel, rep)) { bad = true; break; }
            const uint64_t key = group_key_blk(b.data, b.dest, mp->hdrs[gi], false);
            out.index["rooms"].push_back(strfmt("group %016llx %s", (unsigned long long)key, rel.c_str()) + (by_group ? "\t" + node : ""));
            changed++;
        }
        if (bad) continue;
        if (by_group)
            for (auto& n : nodes_outside(doc, names)) rep.lines.push_back(rel + ": node " + n + " is outside group_NN: the game does not see it");
        if (changed) {
            rep.lines.push_back(strfmt("%s: %d of %d group(s) replaced", rel.c_str(), changed, (int)mp->hdrs.size()));
            rep.built++;
        }
    }
}

// список мешей папки: свой (с нашей шапкой) — переписать или убрать; чужой (игрок написал руками) — не трогать
static void write_mesh_index(const fs::path& mods, const std::string& folder, const std::vector<std::string>& lines, ConvertReport& rep) {
    std::error_code ec;
    const fs::path p = mods / u8path(folder) / "index.txt";
    if (fs::exists(p, ec)) {
        Bytes b;
        read_file(p, b);
        const std::string head(kMeshIndexHead);
        const bool ours = b.size() >= 24 && std::string(b.begin(), b.begin() + std::min(b.size(), head.size())) == head;
        if (!ours) {
            if (!lines.empty()) rep.lines.push_back(folder + "\\index.txt is not written by this program: left as is");
            return;
        }
        if (lines.empty()) { fs::remove(p, ec); return; }
    }
    if (lines.empty()) return;
    std::string t = std::string(kMeshIndexHead) + "\n";
    for (auto& l : lines) t += l + "\n";
    fs::create_directories(p.parent_path(), ec);
    if (!write_text(p, t)) { rep.errors++; rep.lines.push_back("cannot write " + path_u8(p)); }
}

void convert_all(Disc& d, const fs::path& mods, ConvertReport& rep, ExportLog* log, const Library* shared_lib) {
    std::error_code ec;
    // каталог без повторов (из приложения — готовый, иначе строим: ~2 с)
    Library own;
    const Library* lib = shared_lib && shared_lib->ready ? shared_lib : nullptr;
    if (!lib) {
        if (log) { std::lock_guard<std::mutex> lk(log->mu); log->current = "catalog"; }
        own.build(d);
        lib = &own;
    }
    // ---- каталог: меши и движения
    CatalogOut cat;
    convert_catalog(d, *lib, mods, cat, rep, log);
    // ---- файлы игры: папки правок (комнаты, экраны, картинки предметов, программа) и файлы с движениями
    struct Job { const DiscFile* f; fs::path dir; };
    std::map<const DiscFile*, Job> todo;
    for (const char* c : {"rooms", "screens", "items", "other", "characters", "doors", "weapons"}) {
        if (!fs::exists(mods / c, ec)) continue;
        for (auto& e : fs::directory_iterator(mods / c, ec)) {
            if (!e.is_directory()) continue;
            const std::string folder = path_u8(e.path().filename());
            if (folder.empty() || folder[0] == '.') continue;
            const std::string stem = upper(folder);
            const std::string cs = c;
            if (cs == "characters" && lib->actor(folder)) continue;                      // каталог — выше
            if ((cs == "weapons" || cs == "items" || cs == "doors") && lib->mesh(folder)) continue;
            const DiscFile* f = nullptr;
            if (cs == "other") {
                f = stem == "SLUS_009" ? d.find("SLUS_009.22") : d.find(stem + ".BIN");
                if (!f) continue;   // DEMO*.TRG и прочее — без правок
            } else {
                f = d.find(stem + ".DAT");
            }
            if (cs == "characters" || cs == "doors" || cs == "weapons") {
                bool models = false;
                for (auto& x : fs::directory_iterator(e.path(), ec)) {
                    const std::string ext = upper(path_u8(x.path().extension()));
                    models |= ext == ".GLTF" || ext == ".GLB";
                }
                if (models)
                    rep.lines.push_back(cs + "\\" + folder + (f ? ": the old layout (models by game file): export again, models now live in "
                                                                  "characters\\<name> (regina, raptor...), weapons\\, items\\, doors\\"
                                                                : ": no such model in the catalog, skipped"));
                continue;
            }
            if (!f || f->cat != cs) { rep.lines.push_back(cs + "\\" + folder + ": no such file on the disc, skipped"); continue; }
            todo[f] = {f, e.path()};
        }
    }
    // 08.11.2026 (review 4.4): mods\other\codes.json goes into every stage file that holds a code; a stage file built before is
    // built again (or dropped when the codes went back to the game's)
    for (int n = 1; n <= 9; n++) {
        const DiscFile* f = d.find(strfmt("ST%d.BIN", n));
        if (!f || f->cat != "other" || todo.count(f)) continue;
        const fs::path out = mods / "other" / u8path(f->name);
        if (fs::exists(mods / "other" / "codes.json", ec) || fs::exists(built_marker(out), ec)) todo[f] = {f, mods / "other" / u8path(strfmt("ST%d", n))};
    }
    for (auto& kv : cat.jobs)
        if (!todo.count(kv.first)) todo[kv.first] = {kv.first, fs::path()};
    if (log) { log->total = (int)todo.size() + 2; log->done = 0; }
    const int built0 = rep.built;   // (S158) the game files built or kept below - the package's "made_on"
    PlacementCtx pctx;   // флаги «взят» во всей игре — один раз на конвертацию (только если добавляют предметы)
    for (auto& kv : todo) {
        if (log && log->cancel) break;
        const Job& t = kv.second;
        if (log) { std::lock_guard<std::mutex> lk(log->mu); log->current = t.f->name; }
        const fs::path out = mods / u8path(t.f->cat) / u8path(t.f->name);
        auto jt = cat.jobs.find(t.f);
        const std::vector<MotionJob>* jobs = jt == cat.jobs.end() ? nullptr : &jt->second;
        const int e0 = rep.errors;   // (S64) a file not built: its lines go to rep.failed (the report shows them first)
        const size_t l0 = rep.lines.size();
        if (t.f->cat == "screens") convert_screen(d, *t.f, t.dir, out, rep);
        else if (t.f->cat == "rooms") convert_room(d, *t.f, t.dir, out, rep, jobs, &pctx, true);   // (S158) with its edit
        else if (t.f->cat == "other") convert_other(d, *t.f, t.dir, out, rep);
        else if (t.f->cat == "items") convert_items(d, *t.f, t.dir, out, rep);
        else convert_motions_file(d, *t.f, out, rep, jobs);
        if (rep.errors > e0 && rep.lines.size() > l0) rep.failed.push_back({l0, rep.lines.size()});
        if (log) log->done++;
    }
    // 16.12.2026 (S158): a package remembers the disc its game files were built on - mod.json "made_on" {disc, name}; the fields
    // the studio does not set stay (as pack_save_info keeps them); written when it changes
    if (rep.built > built0 && !d.version_id.empty() && fs::is_regular_file(mods / "mod.json", ec)) {
        json mj;
        std::string me;
        const json want = {{"disc", d.version_id}, {"name", d.version_name}};
        if (load_json(mods / "mod.json", mj, me) && mj.is_object() && (!mj.contains("made_on") || mj["made_on"] != want)) {
            mj["made_on"] = want;
            write_text(mods / "mod.json", mj.dump(2) + "\n");
        }
    }
    // наш прежний вывод файлов, у которых правок больше нет (движения убрали из glTF) — убрать
    for (const char* c : {"characters", "doors", "rooms"}) {
        const fs::path md = mods / c / ".dcme";
        if (!fs::is_directory(md, ec)) continue;
        for (auto& e : fs::directory_iterator(md, ec)) {
            std::string n = path_u8(e.path().filename());
            if (n.size() < 6 || upper(n.substr(n.size() - 5)) != ".JSON") continue;
            n.resize(n.size() - 5);
            const DiscFile* f = d.find(upper(n));
            if (!f || todo.count(f)) continue;
            const fs::path out = mods / c / u8path(n);
            if (marker_ours(out, fs::path())) {
                drop_output(out, fs::path());
                rep.lines.push_back(std::string(c) + "\\" + n + ": no changes left, removed");
            }
        }
    }
    // ---- списки для игры
    for (const char* c : {"characters", "weapons", "items", "doors", "rooms"}) write_mesh_index(mods, c, cat.index[c], rep);
    convert_textures(d, *lib, mods, rep, log);
    convert_ui_textures(d, mods, rep, log);   // 21.11.2026: the section Interface's pictures, after the list above (iface_map.cpp)
    convert_faces(mods, rep);   // 25.12.2026 (S191): the changed contours of the animated faces, after them (faces.h)
    if (log) log->done++;
    write_screen_index(mods, rep);   // экраны PNG крупнее 320x240 - список для игры (convert_tex.cpp)
    if (log) log->done++;
    if (rep.built == 0 && rep.errors == 0) rep.lines.push_back("nothing to convert");
}

// 08.11.2026 (review item 24): the animations of a mods root for the merge of packages (pack_merge.cpp) - convert_catalog
// writes nothing itself (Convert all writes its index lines after it)
MotionJobs catalog_motion_jobs(Disc& d, const Library& lib, const fs::path& root, ConvertReport& rep) {
    CatalogOut cat;
    convert_catalog(d, lib, root, cat, rep, nullptr);
    return std::move(cat.jobs);
}

bool built_from_disc(const fs::path& out) {
    std::error_code ec;
    if (!fs::is_regular_file(out, ec)) return false;
    json mk;
    std::string e;
    const fs::path m = built_marker(out);
    if (!fs::exists(m, ec) || !load_json(m, mk, e) || mk.value("base", "") != "disc") return false;
    Bytes cur;
    if (!read_file(out, cur)) return false;
    return mk.value("output_sha1", "") == sha1_hex(cur.data(), cur.size());
}

// 05.12.2026 (S104, review): see convert.h
static bool copy_at(const Bytes& b, uint32_t base, uint32_t o, const PieceCopyPut& pc) {
    const uint64_t len = 12ull + pc.nt * 40ull + pc.nq * 52ull;
    if ((uint64_t)o + len > b.size()) return false;
    const uint32_t a = base + o;
    return le32(&b[o]) == a + 12 && le32(&b[o + 4]) == a + 12 + pc.nt * 40u && le16(&b[o + 8]) == pc.nt && le16(&b[o + 10]) == pc.nq &&
           bake_sig(b, o + 12, pc.nt, o + 12 + pc.nt * 40u, pc.nq) == pc.sig;
}

int copies_in_block(const Bytes& blk, uint32_t base, std::map<std::string, PieceCopyPut>& put) {
    std::set<uint32_t> taken;
    std::vector<PieceCopyPut*> rest;
    for (auto& kv : put) {
        PieceCopyPut& pc = kv.second;
        pc.unbuilt = false;
        if (pc.in_room && pc.addr >= base && copy_at(blk, base, pc.addr - base, pc)) taken.insert(pc.addr);
        else rest.push_back(&pc);
    }
    int moved = 0;
    for (PieceCopyPut* pc : rest) {
        uint32_t at = 0;
        for (uint32_t o = 0; (size_t)o + 12 <= blk.size() && !at; o += 4)
            if (le32(&blk[o]) == base + o + 12 && !taken.count(base + o) && copy_at(blk, base, o, *pc)) at = base + o;
        if (at) {
            pc->addr = at;
            pc->in_room = true;
            taken.insert(at);
            moved++;
        } else if (pc->in_room) {
            pc->in_room = false;
            pc->unbuilt = true;
        }
    }
    return moved;
}

}  // namespace dc
