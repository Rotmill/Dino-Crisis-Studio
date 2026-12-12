#include "pieces.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

#include "polyuv.h"   // 11.11.2026 (S38d): piece_from_build

namespace dc {

void piece_rot(int rx, int ry, int rz, float M[9]) {
    const float K = 6.28318530718f / 4096.f;
    const float cx = cosf(rx * K), sx = sinf(rx * K), cy = cosf(ry * K), sy = sinf(ry * K), cz = cosf(rz * K), sz = sinf(rz * K);
    M[0] = cy * cz;                M[1] = -cy * sz;               M[2] = sy;
    M[3] = cx * sz + sx * sy * cz; M[4] = cx * cz - sx * sy * sz; M[5] = -sx * cy;
    M[6] = sx * sz - cx * sy * cz; M[7] = sx * cz + cx * sy * sz; M[8] = cx * cy;
}

static const MeshPart* room_part(const FileContent& c) {
    for (auto& m : c.meshes)
        if (m.kind == "room" && m.block >= 0) return &m;
    return nullptr;
}

// one command line of script.txt: "@XXXX b0 b1 ...   ; comment" -> offset and bytes (references ->@ $@ are not bytes)
static bool parse_cmd(const std::string& line, uint32_t& at, std::vector<uint8_t>& b) {
    size_t p = line.find_first_not_of(" \t");
    if (p == std::string::npos || (line[p] != '@' && line[p] != '#')) return false;
    const bool fresh = line[p] == '#';                    // 08.11.2026 (item 25): a new command "#N b0 b1 ..."
    const size_t semi = line.find(';', p);
    std::istringstream in(line.substr(p + 1, semi == std::string::npos ? std::string::npos : semi - p - 1));
    std::string tok;
    if (!(in >> tok)) return false;
    char* e = nullptr;
    at = (uint32_t)strtoul(tok.c_str(), &e, fresh ? 10 : 16);
    if (*e || tok.empty()) return false;
    if (fresh) at += kNewPieceAt;
    b.clear();
    while (in >> tok) {
        if (tok.size() != 2 || !isxdigit((unsigned char)tok[0]) || !isxdigit((unsigned char)tok[1])) return false;   // reference
        b.push_back((uint8_t)strtoul(tok.c_str(), nullptr, 16));
    }
    return true;
}

// 10.11.2026 (S36): a command line's comment (after ';', trimmed), the deleted piece's command in it, the "was GROUP" mark
static std::string pc_comment(const std::string& line) {
    const size_t semi = line.find(';');
    if (semi == std::string::npos) return {};
    std::string c = line.substr(semi + 1);
    while (!c.empty() && (c.back() == '\r' || c.back() == ' ' || c.back() == '\t')) c.pop_back();
    const size_t q = c.find_first_not_of(" \t");
    return q == std::string::npos ? std::string() : c.substr(q);
}
static const std::string kDelMark = "deleted piece:";
static bool pc_deleted(const std::string& c, std::vector<uint8_t>& b, std::string& rest) {
    if (c.compare(0, kDelMark.size(), kDelMark) != 0) return false;
    const size_t bar = c.find('|');
    std::istringstream in(c.substr(kDelMark.size(), bar == std::string::npos ? std::string::npos : bar - kDelMark.size()));
    std::string tok;
    b.clear();
    while (in >> tok) {
        if (tok.size() != 2 || !isxdigit((unsigned char)tok[0]) || !isxdigit((unsigned char)tok[1])) return false;
        b.push_back((uint8_t)strtoul(tok.c_str(), nullptr, 16));
    }
    rest.clear();
    if (bar != std::string::npos) {
        const size_t q = c.find_first_not_of(" \t", bar + 1);
        if (q != std::string::npos) rest = c.substr(q);
    }
    return b.size() >= 24 && b[0] == 0x23;
}
// "was 8010001C" at the comment's start or after "| ": that group; pos/len - the mark with the " | " after it
static bool pc_was(const std::string& c, uint32_t& g, size_t* pos = nullptr, size_t* len = nullptr) {
    for (size_t p = 0; (p = c.find("was ", p)) != std::string::npos; p += 4) {
        if (p != 0 && (p < 2 || c.compare(p - 2, 2, "| ") != 0)) continue;
        if (p + 12 > c.size()) continue;
        bool hex = true;
        for (size_t k = p + 4; k < p + 12; k++) hex = hex && isxdigit((unsigned char)c[k]) != 0;
        if (!hex || (p + 12 < c.size() && c[p + 12] != ' ' && c[p + 12] != '|')) continue;
        g = (uint32_t)strtoul(c.substr(p + 4, 8).c_str(), nullptr, 16);
        if (pos) *pos = p;
        if (len) {
            size_t e = p + 12;
            while (e < c.size() && (c[e] == ' ' || c[e] == '|')) e++;
            *len = e - p;
        }
        return true;
    }
    return false;
}

json room_pieces(const FileContent& c, const std::string& text) {
    json out = json::array();
    const MeshPart* mp = room_part(c);
    std::istringstream in(text);
    std::string line;
    int sub = -1;
    std::set<uint32_t> seen;
    bool last_new = false;                                 // the line before was a CREATE put into out
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t p = line.find_first_not_of(" \t");
        if (p == std::string::npos) continue;
        if (line.compare(p, 4, "sub ") == 0) { sub = atoi(line.c_str() + p + 4); continue; }
        if (line.compare(p, 5, "from ") == 0) {   // 08.11.2026 (item 25): the piece of the line above is of another room
            if (last_new && !out.empty()) {
                PieceFrom pf;   // 11.11.2026 (S38d): or a piece of picked polygons ("polys": how many)
                if (piece_from_parse(line.substr(p + 5), pf)) {
                    out.back()["from"] = piece_from_text(pf);   // as the build names it (convert.cpp)
                    out.back()["placed"] = true;   // drawn where it stands, 0 0 0 too (no body of this room to stay in)
                    out.back()["gi"] = -1;
                    int np = 0;
                    for (const auto& g : pf.groups) np += (int)g.second.size();
                    if (pf.polys) out.back()["polys"] = np;
                }
            }
            last_new = false;
            continue;
        }
        last_new = false;
        uint32_t at = 0;
        std::vector<uint8_t> b;
        if (!parse_cmd(line, at, b)) continue;
        const std::string cm = pc_comment(line);
        bool del = false;
        if (b.size() == 4 && b[0] == 0x0D) {   // 10.11.2026 (S36): a deleted piece - its command from the comment
            std::vector<uint8_t> o;
            std::string rest;
            if (!pc_deleted(cm, o, rest)) continue;
            b = o;
            del = true;
        }
        if (b.size() < 24 || b[0] != 0x23 || !seen.insert(at).second) continue;
        last_new = !del;
        auto s16v = [&](int o) { return (int)(int16_t)(b[o] | (b[o + 1] << 8)); };
        const uint32_t grp = (uint32_t)b[8] | ((uint32_t)b[9] << 8) | ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 24);
        int gi = -1;
        if (mp)
            for (size_t k = 0; k < mp->hdrs.size(); k++)
                if (((mp->block_dest + mp->hdrs[k]) & 0x1FFFFFu) == (grp & 0x1FFFFFu)) { gi = (int)k; break; }
        json e = {{"at", at}, {"sub", sub}, {"slot", b[1]}, {"anim", b[2]}, {"group", strfmt("%08X", grp)}, {"gi", gi},
                  {"ot_mode", b[3]}, {"ot_slot", b[4] | (b[5] << 8)},
                  {"x", s16v(12)}, {"y", s16v(14)}, {"z", s16v(16)}, {"rx", s16v(18)}, {"ry", s16v(20)}, {"rz", s16v(22)}};
        e["placed"] = s16v(12) || s16v(14) || s16v(16) || s16v(18) || s16v(20) || s16v(22);
        uint32_t was = 0;
        if (pc_was(cm, was)) {   // 10.11.2026 (S36): its mesh replaced - the game's one stays named (not drawn as the room body)
            int wg = -1;
            if (mp)
                for (size_t k = 0; k < mp->hdrs.size(); k++)
                    if (((mp->block_dest + mp->hdrs[k]) & 0x1FFFFFu) == (was & 0x1FFFFFu)) { wg = (int)k; break; }
            e["was"] = strfmt("%08X", was);
            e["was_gi"] = wg;
        }
        if (del) {
            e["deleted"] = true;
            e["off"] = true;
            e["placed"] = false;
        }
        out.push_back(e);
    }
    // the same piece at the same place from several subroutines (one per camera angle) - one entry to edit: "lead" is the
    // first such command, an edit of the lead goes to all of them
    for (size_t i = 0; i < out.size(); i++) {
        int lead = (int)i;
        for (size_t j = 0; j < i; j++) {
            const json &a = out[i], &b = out[j];
            if (a["gi"] == b["gi"] && a["group"] == b["group"] && a["anim"] == b["anim"] && a["x"] == b["x"] && a["y"] == b["y"] &&
                a["z"] == b["z"] && a["rx"] == b["rx"] && a["ry"] == b["ry"] && a["rz"] == b["rz"] &&
                a.value("from", std::string()) == b.value("from", std::string()) && a.value("deleted", false) == b.value("deleted", false)) {
                lead = (int)j;
                break;
            }
        }
        out[i]["lead"] = lead;
    }
    return out;
}

// every "@XXXX ..." line of the script text in order: subroutine, offset, bytes (a reference token stops the bytes;
// "ref" tells such lines apart, they are never section edits)
struct SLine { int sub; uint32_t at; std::vector<uint8_t> b; bool ref; };
static std::vector<SLine> script_lines(const std::string& text) {
    std::vector<SLine> out;
    std::istringstream in(text);
    std::string line;
    int sub = -1;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t p = line.find_first_not_of(" \t");
        if (p == std::string::npos) continue;
        if (line.compare(p, 4, "sub ") == 0) { sub = atoi(line.c_str() + p + 4); continue; }
        if (line[p] != '@') continue;
        const size_t semi = line.find(';', p);
        std::istringstream ls(line.substr(p + 1, semi == std::string::npos ? std::string::npos : semi - p - 1));
        std::string tok;
        if (!(ls >> tok)) continue;
        char* e = nullptr;
        SLine s{sub, (uint32_t)strtoul(tok.c_str(), &e, 16), {}, false};
        if (*e) continue;
        while (ls >> tok) {
            if (tok.size() != 2 || !isxdigit((unsigned char)tok[0]) || !isxdigit((unsigned char)tok[1])) { s.ref = true; break; }
            s.b.push_back((uint8_t)strtoul(tok.c_str(), nullptr, 16));
        }
        out.push_back(std::move(s));
    }
    return out;
}

json room_item_models(const FileContent& c, const std::string& text, const json& items) {
    json out = json::array();
    const MeshPart* mp = room_part(c);
    if (!mp || !items.is_array()) return out;
    const std::vector<SLine> L = script_lines(text);
    std::map<uint32_t, size_t> by_at;
    for (size_t i = 0; i < L.size(); i++) by_at.emplace(L[i].at, i);
    auto gi_of = [&](uint32_t grp) {
        for (size_t k = 0; k < mp->hdrs.size(); k++)
            if (((mp->block_dest + mp->hdrs[k]) & 0x1FFFFFu) == (grp & 0x1FFFFFu)) return (int)k;
        return -1;
    };
    auto s16b = [](const std::vector<uint8_t>& b, size_t o) { return (int)(int16_t)(b[o] | (b[o + 1] << 8)); };
    auto mid = [](int c0, int c2) { return c2 + (c0 - c2) / 2; };   // the game: c2 + (c0 - c2) / 2, toward zero
    std::map<int, int> sec_of_offset;                                 // original records: offset -> model section
    for (auto& e : items)
        if (e.count("offset")) sec_of_offset[e["offset"].get<int>()] = e.value("model_section", 255);
    int index = -1;
    for (auto& e : items) {
        index++;
        if (e.value("removed", false) || !e.count("zone") || e["zone"].size() != 4) continue;
        int sec = e.value("model_section", -1);
        if (sec < 0 && e.count("copy_of")) {                         // a copy gets a section when saved if its model has one
            auto s = sec_of_offset.find(e["copy_of"].get<int>());
            sec = e["copy_of"].get<int>() < 0 ? 1000                  // 01.11.2026: from nothing - the common box item, with one
                : s == sec_of_offset.end() ? 255 : (s->second == 255 ? 255 : 1000);
        }
        if (sec < 0 || sec == 255) continue;
        uint32_t grp = 0, hidden = 0;
        try {
            grp = (uint32_t)std::stoul(e.value("model_group", std::string("0")), nullptr, 16);
            hidden = (uint32_t)std::stoul(e.value("hidden", std::string("0")), nullptr, 16);
        } catch (...) { continue; }
        if (hidden) continue;                                         // a hiding place: found by searching, no model
        const int gi = gi_of(grp);
        // 06.10.2026: the common item box of CORE (80180000) is not in the room file - the caller draws it (core_box)
        const bool core_box = gi < 0 && (grp & 0x1FFFFFu) == 0x180000u;
        if (gi < 0 && !core_box) continue;
        const json& q = e["zone"];
        const int x = mid(q[0][0].get<int>(), q[2][0].get<int>()), z = mid(q[0][1].get<int>(), q[2][1].get<int>());
        const int id = e.value("item", 0);
        // the game lays a weapon (id < 11) on its side: its own model in its room lies so. The common box stands - the
        // Studio writes it a turn (placement.cpp item_core_upright; player: "it lies on its side, its texture slid")
        int v[6] = {x, 0, z, 0, 0, id < 11 && !core_box ? 3072 : 0};
        // the script's own edits of this section right after the item (original records only: a copy has a new section)
        if (e.count("offset")) {
            auto it = by_at.find(e["offset"].get<uint32_t>());
            if (it != by_at.end() && L[it->second].b.size() >= 16) {
                const SLine& il = L[it->second];
                const int ox = mid(s16b(il.b, 4), s16b(il.b, 12)), oz = mid(s16b(il.b, 6), s16b(il.b, 14));
                const int dx = x - ox, dz = z - oz;                   // the zone moved here and not saved yet: as the save will do
                bool sel = false;
                for (size_t k = it->second + 1; k < L.size() && L[k].sub == il.sub; k++) {
                    const SLine& s = L[k];
                    if (s.ref || s.b.empty()) break;
                    if (s.b[0] == 0x22 && s.b.size() >= 4) { if (s.b[1] == 3 && s.b[2] == sec) { sel = true; continue; } break; }
                    if (!sel) break;
                    if (s.b[0] == 0x36 && s.b.size() >= 8) { v[0] = s16b(s.b, 2) + dx; v[1] = s16b(s.b, 4); v[2] = s16b(s.b, 6) + dz; continue; }
                    if (s.b[0] == 0x37 && s.b.size() >= 8) { v[3] = s16b(s.b, 2); v[4] = s16b(s.b, 4); v[5] = s16b(s.b, 6); continue; }
                    if (s.b[0] == 0x2A && s.b.size() >= 8) {
                        const int f = s.b[2];
                        const int val = (int)(int32_t)(s.b[4] | (s.b[5] << 8) | (s.b[6] << 16) | ((uint32_t)s.b[7] << 24));
                        if (f >= 3 && f <= 8) v[f - 3] = (int)(int16_t)(val + (f == 3 ? dx : f == 5 ? dz : 0));
                        continue;
                    }
                    break;
                }
            }
        }
        // 06.10.2026 (player: "let the item be turned - about all three axes"): its turn, written into the script on save
        if (e.count("rx") && e["rx"].is_number()) v[3] = e["rx"].get<int>() & 4095;
        if (e.count("ry") && e["ry"].is_number()) v[4] = e["ry"].get<int>() & 4095;
        if (e.count("rz") && e["rz"].is_number()) v[5] = e["rz"].get<int>() & 4095;
        out.push_back({{"item", true}, {"gi", gi}, {"group", strfmt("%08X", grp)}, {"slot", sec}, {"anim", 0}, {"placed", true},
                       {"x", v[0]}, {"y", v[1]}, {"z", v[2]}, {"rx", v[3]}, {"ry", v[4]}, {"rz", v[5]}, {"core_box", core_box},
                       {"index", index}});
    }
    return out;
}

bool piece_group(const FileContent& c, uint32_t group, int* gi, std::vector<MTri>* tris, uint32_t* len) {
    const MeshPart* mp = room_part(c);
    if (!mp || mp->block < 0 || mp->block >= (int)c.blocks.size()) return false;
    const RamBlock& b = c.blocks[mp->block];
    int k = -1;
    for (size_t i = 0; i < mp->hdrs.size(); i++)
        if (((b.dest + mp->hdrs[i]) & 0x1FFFFFu) == (group & 0x1FFFFFu)) { k = (int)i; break; }
    if (k < 0 || mp->hdrs[k] + 12 > b.data.size()) return false;
    const uint32_t h = mp->hdrs[k];
    const uint32_t nt = (uint32_t)(b.data[h + 8] | (b.data[h + 9] << 8)), nq = (uint32_t)(b.data[h + 10] | (b.data[h + 11] << 8));
    const uint32_t n = 12 + nt * 40u + nq * 52u;
    if (h + n > b.data.size()) return false;
    if (gi) *gi = k;
    if (len) *len = n;
    if (tris) {
        tris->clear();
        for (const MTri& t : mp->tris)
            if (t.group == (uint16_t)k) tris->push_back(t);
    }
    return true;
}

// 11.11.2026 (S38d): a piece of picked polygons (pieces.h)
bool piece_from_build(const FileContent& c, const PieceFrom& f, Bytes* grp, std::vector<MTri>* tris, int mid[3], std::string* err,
                      const std::vector<PolyUV>* uv) {
    auto fail = [&](const std::string& e) {
        if (err) *err = e;
        return false;
    };
    const MeshPart* mp = room_part(c);
    if (!mp || mp->block < 0 || mp->block >= (int)c.blocks.size()) return fail("no room mesh in " + f.room);
    const RamBlock& b = c.blocks[mp->block];
    Bytes own;
    if (uv && !uv->empty()) {   // the polygon textures of the mod on its records, as the build has them
        own = b.data;
        std::vector<std::string> ln;
        polys_patch(own, *uv, ln);
    }
    const Bytes& d = own.empty() ? b.data : own;
    std::vector<uint32_t> tr, qr;   // the records copied: the triangles, the quads
    for (const auto& g : f.groups) {
        int k = -1;
        for (size_t i = 0; i < mp->hdrs.size() && k < 0; i++)
            if (((b.dest + mp->hdrs[i]) & 0x1FFFFFu) == (g.first & 0x1FFFFFu)) k = (int)i;
        if (k < 0 || mp->hdrs[k] + 12 > d.size()) return fail(strfmt("no mesh group %08X in %s", g.first, f.room.c_str()));
        const uint32_t h = mp->hdrs[k], nt = le16(&d[h + 8]), nq = le16(&d[h + 10]);
        if (h + 12 + nt * 40u + nq * 52u > d.size()) return fail(strfmt("the group %08X of %s runs past its block", g.first, f.room.c_str()));
        if (!f.polys) {
            for (uint32_t i = 0; i < nt; i++) tr.push_back(h + 12 + i * 40u);
            for (uint32_t i = 0; i < nq; i++) qr.push_back(h + 12 + nt * 40u + i * 52u);
            continue;
        }
        for (const auto& p : g.second) {
            const bool t = p.first == 't';
            if (p.second < 0 || p.second >= (int)(t ? nt : nq))
                return fail(strfmt("the group %08X of %s has %u %s: no %c%d", g.first, f.room.c_str(), t ? nt : nq, t ? "triangles" : "quads",
                                   t ? 'T' : 'Q', p.second));
            if (t) tr.push_back(h + 12 + (uint32_t)p.second * 40u);
            else qr.push_back(h + 12 + nt * 40u + (uint32_t)p.second * 52u);
        }
    }
    if (tr.empty() && qr.empty()) return fail("no polygons");
    if (tr.size() > 0xFFFF || qr.size() > 0xFFFF) return fail("too many polygons");
    int lo[3] = {1 << 30, 1 << 30, 1 << 30}, hi[3] = {-(1 << 30), -(1 << 30), -(1 << 30)};
    auto box = [&](uint32_t o, int n) {
        for (int k = 0; k < n; k++)
            for (int a = 0; a < 3; a++) {
                const int v = s16(&d[o + k * 8 + a * 2]);
                lo[a] = std::min(lo[a], v);
                hi[a] = std::max(hi[a], v);
            }
    };
    for (uint32_t o : tr) box(o, 3);
    for (uint32_t o : qr) box(o, 4);
    int m[3] = {0, 0, 0};
    if (f.polys)   // the middle, rounded down - the same in the view and the build
        for (int a = 0; a < 3; a++) {
            const int s = lo[a] + hi[a];
            m[a] = s >= 0 ? s / 2 : -((1 - s) / 2);
        }
    Bytes out(12, 0);
    put16(&out[8], (uint16_t)tr.size());
    put16(&out[10], (uint16_t)qr.size());
    auto put = [&](uint32_t o, uint32_t len, int n) {
        const size_t at = out.size();
        out.insert(out.end(), d.begin() + o, d.begin() + o + len);
        for (int k = 0; k < n; k++)
            for (int a = 0; a < 3; a++) {
                uint8_t* q = &out[at + (size_t)k * 8 + (size_t)a * 2];
                put16(q, (uint16_t)(int16_t)std::clamp(s16(q) - m[a], -32768, 32767));
            }
    };
    for (uint32_t o : tr) put(o, 40, 3);
    for (uint32_t o : qr) put(o, 52, 4);
    if (tris) {
        MeshGroup g;
        g.hdr = 0;
        g.tri_off = 12;
        g.nt = (uint16_t)tr.size();
        g.quad_off = 12 + g.nt * 40u;
        g.nq = (uint16_t)qr.size();
        tris->clear();
        collect_tris(out, {g}, *tris);
        if (uv && !uv->empty()) {   // 12.11.2026 (S47): Opaque is no byte of a record (polyuv.h) - a copy takes it from its record's entry
            std::set<uint32_t> opq;
            for (const PolyUV& p : *uv)
                if (p.opq) opq.insert(p.rec);
            std::map<uint32_t, uint32_t> from;   // a record here -> its record in the room's block
            for (size_t i = 0; i < tr.size(); i++) from[12u + (uint32_t)i * 40u] = tr[i];
            for (size_t i = 0; i < qr.size(); i++) from[12u + g.nt * 40u + (uint32_t)i * 52u] = qr[i];
            if (!opq.empty())
                for (MTri& t : *tris) {
                    const auto it = from.find(t.rec);
                    if (it != from.end() && opq.count(it->second)) t.opq = 1;
                }
        }
    }
    if (mid)
        for (int a = 0; a < 3; a++) mid[a] = m[a];
    if (grp) *grp = std::move(out);
    return true;
}

// 13.11.2026 (S53, ST109: the board the player did not see break): a piece of anim type 3 - the game moves its group by an
// animation (b[18..21] of its CREATE - the animation's address, not a turn): {u32 its frames, u32 entries - 1}, the entries
// u32 (byte 0 - ticks, byte 1 - the frame), a frame of one bone - s16 root x y z, rx ry rz, then its 3 angles of 12 bits (20
// bytes; read_frame). Drawn as it rests when the animation is over: the last entry's frame - the root's move and the bone's
// turn (Rx Ry Rz, as pose_bones' root), at its place. false - not such an animation (not drawn, as before)
bool anim_pose(const FileContent& c, uint32_t ptr, int x, int y, int z, int age, float R[9], float T[3]) {
    const MeshPart* mp = room_part(c);
    if (!mp || mp->block < 0 || mp->block >= (int)c.blocks.size()) return false;
    const Bytes& blk = c.blocks[(size_t)mp->block].data;
    const uint32_t base = mp->block_dest;
    if (ptr < base || (size_t)(ptr - base) + 8 > blk.size()) return false;
    const uint32_t o = ptr - base;
    const uint32_t data = le32(&blk[o]), n1 = le32(&blk[o + 4]);
    if (n1 > 4095 || (size_t)o + 8 + (size_t)(n1 + 1) * 4 > blk.size() || data < base) return false;
    uint32_t e = le32(&blk[o + 8 + n1 * 4]);   // at rest: the last entry
    if (age >= 0) {   // (S54) the entry that stands at that age (each its byte 0 ticks, at least one)
        int t = 0;
        for (uint32_t i = 0; i <= n1; i++) {
            const uint32_t ei = le32(&blk[o + 8 + i * 4]);
            t += std::max(1, (int)(ei & 0xFF));
            if (age < t) {
                e = ei;
                break;
            }
        }
    }
    const uint32_t f = (e >> 8) & 0xFFFF;
    const size_t fo = (size_t)(data - base) + (size_t)f * 20;
    if (fo + 20 > blk.size()) return false;
    const FramePose fp = read_frame(blk, (uint32_t)fo, 1);
    const M3 r = mul(euler_xyz(0, fp.ry, 0), euler_xyz(fp.ang[0], fp.ang[1], fp.ang[2]));
    for (int k = 0; k < 9; k++) R[k] = r.m[k];
    T[0] = (float)(x + fp.tx);
    T[1] = (float)(y + fp.ty);
    T[2] = (float)(z + fp.tz);
    return true;
}

static bool anim_rest(const FileContent& c, const MeshPart& mp, const json& p, std::array<float, 12>& m) {
    (void)mp;   // (S54) anim_pose finds the room part itself
    if (p.value("anim", 0) != 3) return false;
    const uint32_t ptr = (uint32_t)(uint16_t)p.value("rx", 0) | ((uint32_t)(uint16_t)p.value("ry", 0) << 16);
    return anim_pose(c, ptr, p.value("x", 0), p.value("y", 0), p.value("z", 0), -1, m.data(), m.data() + 9);
}

std::vector<MTri> room_tris_placed(const FileContent& c, const json& pieces, std::vector<int>* src,
                                   const std::map<std::string, std::vector<MTri>>* foreign, const std::vector<MTri>* own,
                                   bool posed) {
    if (src) src->clear();
    const MeshPart* mp = room_part(c);
    if (!mp) {
        if (src && !c.meshes.empty()) src->assign(c.meshes[0].tris.size(), -1);   // 01.11.2026 (4.2.10)
        return c.meshes.empty() ? std::vector<MTri>() : c.meshes[0].tris;
    }
    std::set<int> named, body;
    std::map<int, std::vector<std::array<int, 6>>> at;   // group -> distinct places (x, y, z, rx, ry, rz)
    std::map<int, std::vector<int>> at_src;              // 01.11.2026 (4.2.10): the entry that put each place (src)
    std::set<int> item_gi;                               // an item model: the item puts its group, a bare CREATE of it does not
    for (auto& p : pieces)
        if (p.value("item", false)) item_gi.insert(p.value("gi", -1));
    std::map<int, std::vector<std::array<float, 12>>> rest;   // (S53) group -> its animated pieces as they rest (anim_rest)
    std::map<int, std::vector<int>> rest_src;
    int pi = -1;
    for (auto& p : pieces) {
        pi++;
        if (const int w = p.value("was_gi", -1); w >= 0) named.insert(w);   // 10.11.2026 (S36): a mesh replaced - the game's one
        const int gi = p.value("gi", -1);
        if (gi < 0) continue;
        named.insert(gi);
        if (p.value("off", false)) continue;              // 01.11.2026: not in the state of the room the view shows
        if (!p.value("item", false) && item_gi.count(gi) && !p.value("placed", false)) continue;
        if (p.value("anim", 0) != 0) {                    // animated (cutscene) - the animation moves it, not shown at rest
            std::array<float, 12> m;
            if (posed && mp && anim_rest(c, *mp, p, m)) {   // (S53) the view: as it rests after its animation
                auto& l = rest[gi];
                if (std::find(l.begin(), l.end(), m) == l.end()) { l.push_back(m); rest_src[gi].push_back(pi); }
            }
            continue;
        }
        if (!p.value("placed", false)) { body.insert(gi); continue; }
        const std::array<int, 6> v = {p.value("x", 0), p.value("y", 0), p.value("z", 0), p.value("rx", 0), p.value("ry", 0), p.value("rz", 0)};
        auto& l = at[gi];
        if (std::find(l.begin(), l.end(), v) == l.end()) { l.push_back(v); at_src[gi].push_back(pi); }
    }
    std::map<int, std::vector<std::array<float, 12>>> xf;   // group -> M (9) + place (3)
    for (auto& kv : at)
        for (auto& v : kv.second) {
            std::array<float, 12> m{};
            piece_rot(v[3], v[4], v[5], m.data());
            m[9] = (float)v[0]; m[10] = (float)v[1]; m[11] = (float)v[2];
            xf[kv.first].push_back(m);
        }
    for (auto& kv : rest)   // (S53) after the group's places (at_src keeps step with xf)
        for (size_t k = 0; k < kv.second.size(); k++) {
            xf[kv.first].push_back(kv.second[k]);
            at_src[kv.first].push_back(rest_src[kv.first][k]);
        }
    auto clamp16 = [](float f) { return (int16_t)std::max(-32768.0f, std::min(32767.0f, roundf(f))); };
    std::vector<MTri> out;
    const std::vector<MTri>& base = own ? *own : mp->tris;   // 12.11.2026 (S44): or the room's triangles of a model of it
    out.reserve(base.size());
    for (const MTri& t : base) {
        const int g = t.group;
        if (!named.count(g) || body.count(g)) { out.push_back(t); if (src) src->push_back(-1); }
        auto it = xf.find(g);
        if (it == xf.end()) continue;
        for (auto& m : it->second) {
            if (src) src->push_back(at_src[g][&m - it->second.data()]);
            MTri u = t;
            for (int k = 0; k < 3; k++) {
                const float x = t.v[k].x, y = t.v[k].y, z = t.v[k].z;
                u.v[k].x = clamp16(m[9] + m[0] * x + m[1] * y + m[2] * z);
                u.v[k].y = clamp16(m[10] + m[3] * x + m[4] * y + m[5] * z);
                u.v[k].z = clamp16(m[11] + m[6] * x + m[7] * y + m[8] * z);
            }
            out.push_back(u);
        }
    }
    if (foreign) {   // 08.11.2026 (item 25): the pieces of other rooms at their places (one place once, as the room's own)
        std::set<std::pair<std::string, std::array<int, 6>>> drawn;
        int fi = -1;
        for (auto& p : pieces) {
            fi++;
            const std::string from = p.value("from", std::string());
            if (from.empty() || p.value("off", false) || p.value("anim", 0) != 0) continue;
            const auto ft = foreign->find(from);
            if (ft == foreign->end()) continue;
            const std::array<int, 6> v = {p.value("x", 0), p.value("y", 0), p.value("z", 0), p.value("rx", 0), p.value("ry", 0), p.value("rz", 0)};
            if (!drawn.insert({from, v}).second) continue;
            float m[9];
            piece_rot(v[3], v[4], v[5], m);
            for (const MTri& t : ft->second) {
                MTri u = t;
                for (int k = 0; k < 3; k++) {
                    const float x = t.v[k].x, y = t.v[k].y, z = t.v[k].z;
                    u.v[k].x = clamp16(v[0] + m[0] * x + m[1] * y + m[2] * z);
                    u.v[k].y = clamp16(v[1] + m[3] * x + m[4] * y + m[5] * z);
                    u.v[k].z = clamp16(v[2] + m[6] * x + m[7] * y + m[8] * z);
                }
                u.group = 0xFFFF;   // no group of this room (the room's rules, outlines and models of mods do not take it)
                u.rec = 0;
                out.push_back(u);
                if (src) src->push_back(fi);
            }
        }
    }
    return out;
}

// 29.11.2026 (S91, ST504; the player: "this room... with spoilt textures... it is unclear whether it is that room or not. It must
// be checked, so that the studio shows just the room it should"): pieces.h
std::set<int> room_unnamed_groups(const FileContent& c, const json& pieces) {
    std::set<int> out;
    const MeshPart* mp = room_part(c);
    if (!mp || !pieces.is_array()) return out;
    std::set<int> named;
    for (auto& p : pieces) {   // as room_tris_placed names them
        if (const int w = p.value("was_gi", -1); w >= 0) named.insert(w);
        if (const int gi = p.value("gi", -1); gi >= 0) named.insert(gi);
    }
    for (const MTri& t : mp->tris)
        if (!named.count(t.group)) out.insert(t.group);
    return out;
}

bool pieces_to_script(const json& pieces, std::string& text, std::string& err) {
    std::map<uint32_t, const json*> by;
    for (auto& p : pieces)
        if (!p.value("deleted", false)) by[(uint32_t)p.value("at", 0)] = &p;   // 10.11.2026 (S36): a deleted one's line is a NOP
    std::istringstream in(text);
    std::string line, out;
    std::set<uint32_t> done;
    bool crlf = text.find("\r\n") != std::string::npos;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        uint32_t at = 0;
        std::vector<uint8_t> b;
        auto it = by.end();
        if (parse_cmd(line, at, b) && b.size() >= 24 && b[0] == 0x23 && (it = by.find(at)) != by.end()) {
            const json& p = *it->second;
            const int v[6] = {p.value("x", 0), p.value("y", 0), p.value("z", 0), p.value("rx", 0), p.value("ry", 0), p.value("rz", 0)};
            for (int k = 0; k < 6; k++) {
                const int16_t s = (int16_t)std::max(-32768, std::min(32767, v[k]));
                b[12 + k * 2] = (uint8_t)(s & 0xFF);
                b[13 + k * 2] = (uint8_t)((uint16_t)s >> 8);
            }
            const size_t semi = line.find(';');
            const std::string comment = semi == std::string::npos ? std::string() : "   " + line.substr(semi);
            std::string nl = at >= kNewPieceAt ? strfmt("#%u ", at - kNewPieceAt) : strfmt("@%04X ", at);   // 08.11.2026: a new one
            for (uint8_t x : b) nl += strfmt(" %02X", x);
            line = nl + comment;
            done.insert(at);
        }
        out += line + (crlf ? "\r\n" : "\n");
    }
    for (auto& kv : by)
        if (!done.count(kv.first)) {
            err = kv.first >= kNewPieceAt ? strfmt("the command #%u is not in the script any more", kv.first - kNewPieceAt)
                                          : strfmt("the command @%04X is not in the script any more", kv.first);
            return false;
        }
    text = out;
    return true;
}

// ---------------------------------------------------------------- 10.11.2026 (S36): a piece's line deleted, back, its mesh
static std::vector<std::string> pc_lines(const std::string& s) {   // "\r" kept
    std::vector<std::string> out;
    size_t a = 0;
    while (a < s.size()) {
        size_t b = s.find('\n', a);
        if (b == std::string::npos) b = s.size();
        out.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    return out;
}
static std::string pc_join(const std::vector<std::string>& l, bool nl_end) {
    std::string s;
    for (size_t i = 0; i < l.size(); i++) {
        s += l[i];
        if (i + 1 < l.size() || nl_end) s += '\n';
    }
    return s;
}
static std::string pc_head(uint32_t at) { return at >= kNewPieceAt ? strfmt("#%u ", at - kNewPieceAt) : strfmt("@%04X ", at); }
static std::string pc_cr(const std::string& ln) { return !ln.empty() && ln.back() == '\r' ? "\r" : ""; }
static std::string pc_line(uint32_t at, const std::vector<uint8_t>& b, const std::string& comment, const std::string& cr) {
    std::string s = pc_head(at);
    for (uint8_t x : b) s += strfmt(" %02X", x);
    if (!comment.empty()) s += "   ; " + comment;
    return s + cr;
}
static int pc_find(const std::vector<std::string>& lines, uint32_t at, std::vector<uint8_t>* b) {
    for (int i = 0; i < (int)lines.size(); i++) {
        std::string ln = lines[i];
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        uint32_t a = 0;
        std::vector<uint8_t> v;
        if (parse_cmd(ln, a, v) && a == at) {
            if (b) *b = std::move(v);
            return i;
        }
    }
    return -1;
}
static bool pc_from_at(const std::vector<std::string>& lines, int i) {
    if (i < 0 || i >= (int)lines.size()) return false;
    const size_t q = lines[i].find_first_not_of(" \t");
    return q != std::string::npos && lines[i].compare(q, 5, "from ") == 0;
}

bool piece_line_delete(std::string& text, uint32_t at, std::string& err) {
    std::vector<std::string> lines = pc_lines(text);
    std::vector<uint8_t> b;
    const int i = pc_find(lines, at, &b);
    if (i < 0 || b.size() < 24 || b[0] != 0x23) {
        err = "no CREATE " + pc_head(at) + "in the script";
        return false;
    }
    if (at >= kNewPieceAt) lines.erase(lines.begin() + i, lines.begin() + i + (pc_from_at(lines, i + 1) ? 2 : 1));
    else {
        std::string c = kDelMark;
        for (uint8_t x : b) c += strfmt(" %02X", x);
        const std::string old = pc_comment(lines[i]);
        if (!old.empty()) c += " | " + old;
        lines[i] = pc_line(at, {0x0D, 0, 0, 0}, c, pc_cr(lines[i]));
    }
    text = pc_join(lines, !text.empty() && text.back() == '\n');
    return true;
}

bool piece_line_restore(std::string& text, uint32_t at, std::string& err) {
    std::vector<std::string> lines = pc_lines(text);
    std::vector<uint8_t> b, o;
    std::string rest;
    const int i = pc_find(lines, at, &b);
    if (i < 0 || b.size() != 4 || b[0] != 0x0D || !pc_deleted(pc_comment(lines[i]), o, rest)) {
        err = "no deleted piece " + pc_head(at) + "in the script";
        return false;
    }
    lines[i] = pc_line(at, o, rest, pc_cr(lines[i]));
    text = pc_join(lines, !text.empty() && text.back() == '\n');
    return true;
}

bool piece_line_group(std::string& text, uint32_t at, uint32_t group, std::string& err) {
    std::vector<std::string> lines = pc_lines(text);
    std::vector<uint8_t> b;
    const int i = pc_find(lines, at, &b);
    if (i < 0 || b.size() < 24 || b[0] != 0x23) {
        err = "no CREATE " + pc_head(at) + "in the script";
        return false;
    }
    const uint32_t cur = (uint32_t)b[8] | ((uint32_t)b[9] << 8) | ((uint32_t)b[10] << 16) | ((uint32_t)b[11] << 24);
    std::string c = pc_comment(lines[i]);
    uint32_t was = cur;
    size_t wp = 0, wl = 0;
    if (pc_was(c, was, &wp, &wl)) c.erase(wp, wl);
    if ((was & 0x1FFFFFu) != (group & 0x1FFFFFu)) c = strfmt("was %08X", was) + (c.empty() ? std::string() : " | " + c);
    for (int k = 0; k < 4; k++) b[8 + k] = (uint8_t)(group >> (8 * k));
    lines[i] = pc_line(at, b, c, pc_cr(lines[i]));
    if (pc_from_at(lines, i + 1)) lines.erase(lines.begin() + i + 1);   // of this room now
    text = pc_join(lines, !text.empty() && text.back() == '\n');
    return true;
}

bool piece_line_bytes(const std::string& text, uint32_t at, std::vector<uint8_t>& b, std::string* from) {
    const std::vector<std::string> lines = pc_lines(text);
    const int i = pc_find(lines, at, &b);
    if (i < 0) return false;
    if (b.size() == 4 && b[0] == 0x0D) {
        std::vector<uint8_t> o;
        std::string rest;
        if (!pc_deleted(pc_comment(lines[i]), o, rest)) return false;
        b = o;
    }
    if (b.size() < 24 || b[0] != 0x23) return false;
    if (from) {
        from->clear();
        if (pc_from_at(lines, i + 1)) {
            std::string f = lines[i + 1];
            if (!f.empty() && f.back() == '\r') f.pop_back();
            *from = f.substr(f.find_first_not_of(" \t"));
        }
    }
    return true;
}

std::vector<std::string> piece_slot_uses(const std::string& text, int slot) {
    std::vector<std::string> out;
    for (std::string ln : pc_lines(text)) {
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        uint32_t at = 0;
        std::vector<uint8_t> b;
        if (!parse_cmd(ln, at, b) || b.size() < 3) continue;
        const char* what = nullptr;
        if (b[0] == 0x22 && b[1] == 3 && b[2] == slot) what = "SELECT";
        else if (b[0] == 0x2F && b[1] == 3 && b[2] == slot) what = "DESTROY";
        else if (b[0] == 0x3C && b[1] == slot) what = "SETSORT";
        else if (b[0] == 0x48 && b[1] == 3 && b[2] == slot) what = b.size() >= 4 && b[3] == 1 ? "SHOW" : "HIDE";
        else if (b[0] == 0x54 && b[1] == 3 && b[2] == slot) what = "ATTACH to it";
        if (what) out.push_back(pc_head(at) + what);
    }
    return out;
}

}  // namespace dc
