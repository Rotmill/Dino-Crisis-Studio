// polyuv.cpp - the texture of a room polygon (polyuv.h; 10.11.2026, S37; 11.11.2026, S37x: Glows; 12.11.2026, S47: Opaque)
#include "polyuv.h"

#include <cstring>
#include <map>

namespace dc {

bool PolyUV::operator==(const PolyUV& o) const {
    return rec == o.rec && n == o.n && tpage == o.tpage && clut == o.clut && !memcmp(uv, o.uv, sizeof uv) &&
           !memcmp(xyz, o.xyz, sizeof xyz) && raw == o.raw && opq == o.opq;
}

bool poly_read(const Bytes& blk, uint32_t rec, int n, PolyUV& p, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    if (n != 3 && n != 4) return fail("not 3 or 4 corners");
    const uint32_t size = n == 4 ? 52u : 40u;
    if (rec == 0 || (uint64_t)rec + size > blk.size()) return fail("outside the room block");
    const uint8_t code = blk[rec + (n == 4 ? 39 : 31)];
    if ((code & 0xE0) != 0x20 || ((code & 0x08) != 0) != (n == 4)) return fail("not a polygon of the room mesh");
    if (!(code & 0x04)) return fail("a polygon with no texture bit");
    p = PolyUV();
    p.rec = rec;
    p.n = n;
    for (int k = 0; k < n; k++) {
        const uint8_t* c = &blk[rec + (uint32_t)k * 8];
        p.xyz[k * 3] = s16(c);
        p.xyz[k * 3 + 1] = s16(c + 2);
        p.xyz[k * 3 + 2] = s16(c + 4);
        p.uv[k * 2] = c[6];
        p.uv[k * 2 + 1] = c[7];
    }
    const uint32_t t = rec + (n == 4 ? 32u : 24u);
    p.tpage = le16(&blk[t]);
    p.clut = le16(&blk[t + 2]);
    p.raw = (int8_t)(code & 1);   // (S37x) Glows: the raw-texture bit
    return true;
}

int polys_patch(Bytes& blk, const std::vector<PolyUV>& list, std::vector<std::string>& notes) {
    int done = 0;
    for (const PolyUV& e : list) {
        PolyUV cur;
        std::string why;
        if (!poly_read(blk, e.rec, e.n, cur, &why)) {
            notes.push_back(strfmt("polygon +%X: %s - left as it is", e.rec, why.c_str()));
            continue;
        }
        if (memcmp(cur.xyz, e.xyz, sizeof cur.xyz)) {
            notes.push_back(strfmt("polygon +%X: its corners are not the ones edited - left as it is", e.rec));
            continue;
        }
        for (int k = 0; k < e.n; k++) {
            blk[e.rec + (uint32_t)k * 8 + 6] = e.uv[k * 2];
            blk[e.rec + (uint32_t)k * 8 + 7] = e.uv[k * 2 + 1];
        }
        const uint32_t t = e.rec + (e.n == 4 ? 32u : 24u);
        put16(&blk[t], e.tpage);
        put16(&blk[t + 2], e.clut);
        if (e.raw >= 0) {   // (S37x) Glows: the command's raw-texture bit; the colours 128 where it glows or stops glowing
            const uint32_t cmd = e.rec + (e.n == 4 ? 39u : 31u), col = e.rec + (e.n == 4 ? 36u : 28u);
            if (e.raw == 1 || (blk[cmd] & 1))
                for (uint32_t k = 0; k < (uint32_t)e.n; k++)
                    for (uint32_t c = 0; c < 3; c++) blk[col + k * 4 + c] = 0x80;
            blk[cmd] = (uint8_t)((blk[cmd] & 0xFE) | (e.raw == 1 ? 1 : 0));
        }
        done++;
    }
    return done;
}

json polys_json(const std::string& stem, const std::vector<PolyUV>& list) {
    json arr = json::array();
    for (const PolyUV& p : list) {
        json uv = json::array(), xyz = json::array();
        for (int k = 0; k < p.n; k++) {
            uv.push_back(p.uv[k * 2]);
            uv.push_back(p.uv[k * 2 + 1]);
            for (int a = 0; a < 3; a++) xyz.push_back(p.xyz[k * 3 + a]);
        }
        json e = {{"rec", strfmt("%X", p.rec)}, {"corners", p.n}, {"tpage", p.tpage}, {"clut", p.clut}, {"uv", uv}, {"xyz", xyz}};
        if (p.raw >= 0) e["glows"] = p.raw == 1;   // (S37x)
        if (p.opq) e["opaque"] = true;              // (S47) none: see-through, as the disc has it
        arr.push_back(e);
    }
    return {{"format", "dc-polygon-uv-1"}, {"room", stem}, {"made_by", "DinoCrisisME Studio"},
            {"about", "Polygons of the room mesh with their texture changed. rec: the record's offset in the room block (hex); "
                      "corners: 3 or 4; tpage, clut: the game's texture page and palette; uv: u, v of each corner in the record's "
                      "order (a quad is drawn as 0-1-2 and 1-3-2); xyz: the corners as the game has them - a polygon whose corners "
                      "differ is left as it is. glows: true - its texture as it is, bright, not shaded (the command's raw-texture "
                      "bit, its colours 128); false - shaded; none - as the record has it. opaque: true - its black texels (0000, "
                      "see-through on the PS1) are a colour, drawn black by the studio and the game (the room's file is not "
                      "changed by it); none - see-through, as on the disc."},   // 13.11.2026 (S52): the game reads it (exe B36F8109)
            {"polygons", arr}};
}

bool polys_from_json(const json& j, std::vector<PolyUV>& list, std::string& err) {
    list.clear();
    try {
        if (j.value("format", std::string()).rfind("dc-polygon-uv-", 0) != 0) {
            err = "not a dc-polygon-uv file";
            return false;
        }
        for (const json& x : j.at("polygons")) {
            PolyUV p;
            const json& r = x.at("rec");
            p.rec = r.is_string() ? (uint32_t)std::stoul(r.get<std::string>(), nullptr, 16) : r.get<uint32_t>();
            p.n = x.value("corners", 3);
            if (p.n != 3 && p.n != 4) {
                err = strfmt("polygon %X: %d corners", p.rec, p.n);
                return false;
            }
            p.tpage = x.at("tpage").get<uint16_t>();
            p.clut = x.at("clut").get<uint16_t>();
            const json& uv = x.at("uv");
            const json& xyz = x.at("xyz");
            if (uv.size() != (size_t)p.n * 2 || xyz.size() != (size_t)p.n * 3) {
                err = strfmt("polygon %X: uv or xyz of another size", p.rec);
                return false;
            }
            for (int k = 0; k < p.n * 2; k++) {
                const int v = uv[(size_t)k].get<int>();
                if (v < 0 || v > 255) {
                    err = strfmt("polygon %X: uv %d out of 0..255", p.rec, v);
                    return false;
                }
                p.uv[k] = (uint8_t)v;
            }
            for (int k = 0; k < p.n * 3; k++) p.xyz[k] = (int16_t)xyz[(size_t)k].get<int>();
            if (x.contains("glows")) {   // (S37x) none: as the record has it
                const json& gl = x.at("glows");
                p.raw = (gl.is_boolean() ? gl.get<bool>() : gl.get<int>() != 0) ? 1 : 0;
            }
            if (x.contains("opaque")) {   // (S47) none: see-through, as the disc has it
                const json& op = x.at("opaque");
                p.opq = (op.is_boolean() ? op.get<bool>() : op.get<int>() != 0) ? 1 : 0;
            }
            list.push_back(p);
        }
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

void polys_apply(const std::vector<PolyUV>& list, std::vector<MTri>& tris, size_t n) {
    if (list.empty()) return;
    std::map<uint32_t, const PolyUV*> by;
    for (const PolyUV& p : list) by[p.rec] = &p;
    static const int ord[3][3] = {{0, 1, 2}, {0, 1, 2}, {1, 3, 2}};   // MTri::part: a triangle, a quad's halves 0-1-2 and 1-3-2
    for (size_t i = 0; i < n && i < tris.size(); i++) {
        MTri& t = tris[i];
        if (t.group == 0xFFFF || t.part > 2 || !t.rec) continue;
        const auto it = by.find(t.rec);
        if (it == by.end() || (it->second->n == 4) != (t.part != 0)) continue;
        const PolyUV& p = *it->second;
        for (int k = 0; k < 3; k++) {
            t.v[k].u = p.uv[ord[t.part][k] * 2];
            t.v[k].v = p.uv[ord[t.part][k] * 2 + 1];
        }
        t.tpage = p.tpage;
        t.clut = p.clut;
        if (p.raw >= 0) {   // (S37x) Glows, as polys_patch writes it
            if (p.raw == 1 || (t.code & 1)) t.rgb[0] = t.rgb[1] = t.rgb[2] = 0x808080;
            t.code = (uint8_t)((t.code & 0xFE) | (p.raw == 1 ? 1 : 0));
        }
        t.opq = p.opq;   // (S47) Opaque (polygon_uv.json only: the record has no byte for it)
    }
}

}  // namespace dc
