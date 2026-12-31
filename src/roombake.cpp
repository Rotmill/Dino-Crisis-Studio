// Room display bake: the shared keys, the game's export read, the bake written (roombake.h; ROOM_DISPLAY_PLAN.md section 4)
#include "roombake.h"
#include "pieces.h"   // (S203) piece_rot

#include <algorithm>
#include <array>
#include <cctype>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <mutex>

namespace dc {

uint32_t fnv1a32(const uint8_t* p, size_t n, uint32_t h) {
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x01000193u; }
    return h;
}

std::vector<BakeGroup> bake_groups(const FileContent& c) {
    std::vector<BakeGroup> out;
    if (!c.is_room || c.room_block < 0 || c.room_block >= (int)c.blocks.size()) return out;
    const RamBlock& b = c.blocks[c.room_block];
    const Bytes& d = b.data;
    for (const MeshGroup& m : c.room.groups) {
        BakeGroup g;
        g.gp = (b.dest + m.hdr) & 0x1FFFFFu;
        g.hdr = m.hdr; g.tri_off = m.tri_off; g.quad_off = m.quad_off; g.nt = m.nt; g.nq = m.nq;
        g.sig = bake_sig(d, m.tri_off, m.nt, m.quad_off, m.nq);
        out.push_back(g);
    }
    return out;
}

std::vector<BakeGroup> sky_groups(const FileContent& c) {   // (S190) roombake.h
    static const bool off = [] {
        const char* e = std::getenv("DCME_BAKE_SKY");
        return e && *e == '1';
    }();
    if (off) return {};
    std::vector<BakeGroup> g = bake_groups(c);
    if (g.empty()) return g;
    const Bytes& d = c.blocks[(size_t)c.room_block].data;
    bool any = false;
    for (BakeGroup& m : g) {
        int lo = 0, hi = 0;
        auto corners = [&](size_t o, uint32_t n) {
            for (uint32_t k = 0; k < n; k++, o += 8) {
                if (o + 2 > d.size()) return;
                const int x = (int16_t)(d[o] | (d[o + 1] << 8));
                lo = std::min(lo, x);
                hi = std::max(hi, x);
            }
        };
        for (uint32_t i = 0; i < m.nt; i++) corners(m.tri_off + (size_t)i * 40u, 3);
        for (uint32_t i = 0; i < m.nq; i++) corners(m.quad_off + (size_t)i * 52u, 4);
        if (lo < -30000 && hi > 30000) any = true;
        else m = BakeGroup();
    }
    if (!any) g.clear();
    return g;
}

// the contract: x, y, z (s16, low byte first) of vertex n of a record at +8n; all triangles in order, then all quads
uint32_t bake_sig(const Bytes& d, uint32_t tri_off, uint32_t nt, uint32_t quad_off, uint32_t nq) {
    uint32_t h = 0x811C9DC5u;
    for (uint32_t i = 0; i < nt; i++)
        for (uint32_t n = 0; n < 3; n++) {
            const size_t o = tri_off + i * 40u + n * 8u;
            if (o + 6 <= d.size()) h = fnv1a32(&d[o], 6, h);
        }
    for (uint32_t i = 0; i < nq; i++)
        for (uint32_t n = 0; n < 4; n++) {
            const size_t o = quad_off + i * 52u + n * 8u;
            if (o + 6 <= d.size()) h = fnv1a32(&d[o], 6, h);
        }
    return h;
}

// 03.12.2026 (S104): roombake.h
uint32_t piece_copy_gp(const std::string& from) {
    const uint32_t h = fnv1a32((const uint8_t*)from.data(), from.size());
    return 0x80000000u | (((h >> 16) & 0x3FFu) << 21) | 0x1F0000u | (h & 0xFFFFu);
}

static std::mutex g_copy_names_mx;
static std::map<uint32_t, std::string> g_copy_names;   // a copy's key -> its pieces ("piece 12", "pieces 12, 13, 19")

void piece_copy_name_set(uint32_t gp, const std::string& name) {
    std::lock_guard<std::mutex> lk(g_copy_names_mx);
    g_copy_names[gp] = name;
}

// every object of an array (at any depth) with a "gp" string: fn(it, the JSON pointer of its array) - true: it goes from there
static std::string ptr_key(const std::string& k) {
    std::string s;
    for (char c : k) s += c == '~' ? std::string("~0") : c == '/' ? std::string("~1") : std::string(1, c);
    return s;
}
static void gp_items(json& j, const std::string& at, const std::function<bool(json&, const std::string&)>& fn) {
    if (j.is_object()) {
        for (auto& kv : j.items()) gp_items(kv.value(), at + "/" + ptr_key(kv.key()), fn);
        return;
    }
    if (!j.is_array()) return;
    json keep = json::array();
    bool gone = false;
    for (json& e : j) {
        if (e.is_object() && e.contains("gp") && e["gp"].is_string()) {
            if (fn(e, at)) { gone = true; continue; }
        } else gp_items(e, at + "/" + std::to_string(keep.size()), fn);
        keep.push_back(std::move(e));
    }
    j = std::move(keep);
    (void)gone;
}

int bake_copies_out(json& f, const std::map<uint32_t, CopyOut>& copies) {
    if (!f.is_object()) return 0;
    json held = json::array();
    std::set<uint32_t> used;
    for (auto& kv : f.items()) {   // "groups" is an object of the groups: none of its own
        if (kv.key() == "groups") continue;
        gp_items(kv.value(), "/" + ptr_key(kv.key()), [&](json& e, const std::string& at) {
            uint32_t gp = 0;
            if (!hex_parse(e["gp"].get<std::string>(), gp) || !piece_copy_key(gp)) return false;
            const auto it = copies.find(gp);
            if (it == copies.end() || !it->second.gp) {
                held.push_back({{"at", at}, {"item", e}});
                return true;
            }
            e["gp"] = hex_up(it->second.gp, 6);
            used.insert(gp);
            return false;
        });
    }
    if (!used.empty()) {
        if (!f.contains("groups") || !f["groups"].is_object()) f["groups"] = json::object();
        json names = json::object();
        for (uint32_t k : used) {
            const CopyOut& c = copies.at(k);
            f["groups"][hex_up(c.gp, 6)] = {{"sig", hex_up(c.sig, 8)}};
            names[hex_up(c.gp, 6)] = c.from;
        }
        f["piece_copies"] = names;
    }
    if (!held.empty()) f["piece_copies_held"] = held;
    return (int)held.size();
}

void bake_copies_in(json& f) {
    if (!f.is_object()) return;
    std::map<uint32_t, uint32_t> back;   // the build's group -> the copy's key
    if (f.contains("piece_copies") && f["piece_copies"].is_object())
        for (auto& kv : f["piece_copies"].items()) {
            uint32_t gp = 0;
            if (hex_parse(kv.key(), gp) && kv.value().is_string()) back[gp & 0x1FFFFFu] = piece_copy_gp(kv.value().get<std::string>());
        }
    const json held = f.contains("piece_copies_held") && f["piece_copies_held"].is_array() ? f["piece_copies_held"] : json::array();
    if (f.contains("groups") && f["groups"].is_object() && f.contains("piece_copies") && f["piece_copies"].is_object())
        for (auto& kv : f["piece_copies"].items()) f["groups"].erase(kv.key());   // 05.12.2026: their groups too (Save puts them again)
    f.erase("piece_copies");
    f.erase("piece_copies_held");
    if (!back.empty())
        for (auto& kv : f.items()) {
            if (kv.key() == "groups") continue;
            gp_items(kv.value(), "/" + ptr_key(kv.key()), [&](json& e, const std::string&) {
                uint32_t gp = 0;
                if (!hex_parse(e["gp"].get<std::string>(), gp)) return false;
                const auto it = back.find(gp & 0x1FFFFFu);
                if (it != back.end()) e["gp"] = hex_up(it->second, 6);
                return false;
            });
        }
    for (const json& h : held) {   // back where they were (their array made again if it went)
        if (!h.is_object() || !h.contains("at") || !h["at"].is_string() || !h.contains("item")) continue;
        try {
            json& a = f[json::json_pointer(h["at"].get<std::string>())];   // made when not there
            if (a.is_null()) a = json::array();
            if (a.is_array()) a.push_back(h["item"]);
        } catch (...) {
        }
    }
}

std::set<uint32_t> bake_copy_keys(const json& f) {
    std::set<uint32_t> s;
    std::function<void(const json&)> walk = [&](const json& j) {
        if (j.is_object()) {
            for (auto& kv : j.items()) walk(kv.value());
            return;
        }
        if (!j.is_array()) return;
        for (const json& e : j) {
            uint32_t gp = 0;
            if (e.is_object() && e.contains("gp") && e["gp"].is_string()) {
                if (hex_parse(e["gp"].get<std::string>(), gp) && piece_copy_key(gp)) s.insert(gp);
            } else walk(e);
        }
    };
    if (f.is_object())
        for (auto& kv : f.items())
            if (kv.key() != "groups") walk(kv.value());
    return s;
}

bool poly_of(const std::vector<BakeGroup>& g, const MTri& t, PolyKey& k) {
    if (t.group >= g.size()) return false;
    const BakeGroup& m = g[t.group];
    k.gp = m.gp;
    if (t.part == 0) {
        if (t.rec < m.tri_off || t.rec >= m.tri_off + m.nt * 40u || (t.rec - m.tri_off) % 40u) return false;
        k.tq = 't';
        k.i = (int)((t.rec - m.tri_off) / 40u);
    } else {
        if (t.rec < m.quad_off || t.rec >= m.quad_off + m.nq * 52u || (t.rec - m.quad_off) % 52u) return false;
        k.tq = 'q';
        k.i = (int)((t.rec - m.quad_off) / 52u);
    }
    return true;
}

std::string hex_up(uint32_t v, int digits) {
    char b[16];
    snprintf(b, sizeof b, "%0*X", digits, v);
    return b;
}

bool hex_parse(const std::string& s, uint32_t& v) {
    if (s.empty() || s.size() > 8) return false;
    for (char ch : s) if (!isxdigit((unsigned char)ch)) return false;
    v = (uint32_t)strtoul(s.c_str(), nullptr, 16);
    return true;
}

std::string room_st(const std::string& stem) {
    if (stem.size() != 5 || stem.compare(0, 2, "ST") != 0) return "";
    for (int i = 2; i < 5; i++) if (!isxdigit((unsigned char)stem[i])) return "";
    std::string s = stem.substr(2);
    for (char& ch : s) ch = (char)toupper((unsigned char)ch);
    return s;
}

json poly_json(const PolyKey& k) {
    json j = {{"gp", hex_up(k.gp, 6)}};
    if (k.tq) { j["t"] = std::string(1, k.tq); j["i"] = k.i; }
    return j;
}

bool poly_from(const json& j, PolyKey& k) {
    if (!j.is_object() || !j.contains("gp") || !j["gp"].is_string() || !hex_parse(j["gp"].get<std::string>(), k.gp)) return false;
    k.tq = 0;
    k.i = -1;
    if (j.contains("t") && j["t"].is_string() && j.contains("i") && j["i"].is_number_integer()) {
        const std::string t = j["t"].get<std::string>();
        if (t != "t" && t != "q") return false;
        k.tq = t[0];
        k.i = j["i"].get<int>();
    }
    return true;
}

std::string poly_name(const PolyKey& k) {
    if (piece_copy_key(k.gp)) {   // 03.12.2026 (S104): a copy's - by its pieces
        std::string n;
        {
            std::lock_guard<std::mutex> lk(g_copy_names_mx);
            const auto it = g_copy_names.find(k.gp);
            n = it != g_copy_names.end() ? it->second : "copy " + hex_up(k.gp & 0xFFFFu, 4);
        }
        return k.tq ? strfmt("%s %c%d", n.c_str(), k.tq, k.i) : n;
    }
    return k.tq ? strfmt("%06X %c%d", k.gp, k.tq, k.i) : hex_up(k.gp, 6);
}

static std::string str_of(const json& v) {
    if (v.is_string()) return v.get<std::string>();
    if (v.is_boolean()) return v.get<bool>() ? "1" : "0";
    if (v.is_number_integer()) return std::to_string(v.get<long long>());
    if (v.is_number()) { std::string s = strfmt("%g", v.get<double>()); return s; }
    return "";
}

bool read_export(const fs::path& f, RoomExport& e) {
    e = RoomExport();
    Bytes b;
    if (!read_file(f, b)) { e.err = "cannot read " + path_u8(f); return false; }
    e.fnv = hex_up(fnv1a32(b.data(), b.size()), 8);
    try {
        e.j = json::parse(b.begin(), b.end());
    } catch (const std::exception& x) {
        e.err = std::string("not JSON: ") + x.what();
        return false;
    }
    if (!e.j.is_object() || !e.j.contains("version") || !e.j["version"].is_number_integer() || e.j["version"].get<int>() < 1) { e.err = "not an export (version)"; return false; }
    e.made = e.j.contains("made") && e.j["made"].is_string() ? e.j["made"].get<std::string>() : std::string();
    if (e.j.contains("decisions") && e.j["decisions"].is_array())
        for (const json& d : e.j["decisions"]) {
            ExpDecision x;
            if (!poly_from(d, x.k)) continue;
            x.rule = d.value("rule", std::string());
            x.modes = d.value("modes", std::string("both"));
            x.act = d.value("act", std::string());
            if (d.contains("shots") && d["shots"].is_array())
                for (const json& s : d["shots"]) if (s.is_number_integer()) x.shots.push_back(s.get<int>());
            x.value = d.contains("value") && d["value"].is_number() ? d["value"].get<double>() : 0;
            x.dry = d.value("dry", false);
            if (!x.rule.empty() && !x.act.empty()) e.dec.push_back(x);
        }
    if (e.j.contains("rules") && e.j["rules"].is_object())
        for (auto& kv : e.j["rules"].items()) e.rules[kv.key()] = str_of(kv.value());
    for (const char* key : {"rules_unread", "no_preview"})
        if (e.j.contains(key) && e.j[key].is_array())
            for (const json& s : e.j[key])
                if (s.is_string()) (key[0] == 'r' ? e.unread : e.no_preview).insert(s.get<std::string>());
    e.ok = true;
    return true;
}

bool rule_on(const std::string& v) { return !v.empty() && v != "0"; }

std::string mark_of_act(const std::string& act) {
    if (act == "drop") return "hide";
    if (act == "side") return "side_only";
    return act;   // push, pull, twin_lose, two_sided, keep
}

bool mode_has(const std::string& modes, int mode) {
    return modes.empty() || modes == "both" || (mode == 0 ? modes == "orig" || modes == "original" : modes == "modern");
}

bool shots_have(const json& shots, int shot) {
    if (!shots.is_array() || shots.empty()) return true;
    for (const json& s : shots) if (s.is_number_integer() && s.get<int>() == shot) return true;
    return false;
}

json bake_doc_new() {
    return {{"pieces", json::array()}, {"marks", json::array()}, {"rules", json::object()}, {"cut", json::array()},
            {"shot_cut", json::object()}, {"scenes", json::array()}};
}

// 22.12.2026 (S183, the player: "what to remove? Twin winner ... yes"; before, 09.12: "I do not like the rules of twins at all"): no
// Twin winner any more. A bake made with it reads as his own marks: the winner's mark goes; a polygon the bake put behind it
// ("from": "twin_win", with its "move") - his Push by that very move, so the game has it where it was. None for a double Hide doubles
// takes out (a hide "from" double) and for one with an Original position of his own; his own Pull or Push of it - the two together, as
// the game added them (S187, the review)
static std::string word_of(const json& o, const char* k) {   // a text field of a mark, none - empty
    const auto it = o.find(k);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}
static json own_marks(const json& marks) {
    json out = json::array();
    std::set<PolyKey> home, dbl;
    std::map<PolyKey, size_t> own;   // his Pull or Push of a polygon: its place in out
    bool win = false;
    for (const json& k : marks) {
        const std::string m = word_of(k, "mark");
        if (k.contains("from")) {
            PolyKey p;
            if (word_of(k, "from") == "double" && poly_from(k, p)) dbl.insert(p);
            continue;
        }
        if (m == "twin_win") {
            win = true;
            continue;
        }
        PolyKey p;
        if ((m == "pull" || m == "push") && poly_from(k, p)) own[p] = out.size();
        if (m == "home" && poly_from(k, p)) home.insert(p);
        out.push_back(k);
    }
    if (win)
        for (const json& k : marks) {
            PolyKey p;
            if (word_of(k, "from") != "twin_win" || !k.contains("move") || !poly_from(k, p) || home.count(p) || dbl.count(p)) continue;
            if (const auto at = own.find(p); at != own.end()) {
                json& o = out[at->second];
                const json& b = k["move"];
                if (o.contains("move") && o["move"].is_array() && o["move"].size() == 3 && b.is_array() && b.size() == 3)
                    for (size_t i = 0; i < 3; i++)
                        if (o["move"][i].is_number() && b[i].is_number())
                            o["move"][i] = std::round((o["move"][i].get<double>() + b[i].get<double>()) * 1000.0) / 1000.0;
                continue;
            }
            json mk = poly_json(p);
            mk["mark"] = "push";
            mk["value"] = 2.0;
            mk["move"] = k["move"];
            out.push_back(mk);
        }
    return out;
}

json bake_doc_of_file(const json& file) {
    // 21.11.2026 (S81): the file's names of its cutscenes back to the studio's (bake_places_in)
    json named;
    if (file.is_object() && file.contains("script_places")) {
        named = file;
        bake_places_in(named);
    }
    // 03.12.2026 (S104): the copies of pieces by their keys of the Studio, the entries held in place (bake_copies_out)
    if (file.is_object() && (file.contains("piece_copies") || file.contains("piece_copies_held"))) {
        if (named.is_null()) named = file;
        bake_copies_in(named);
    }
    const json& f = named.is_null() ? file : named;
    json d = bake_doc_new();
    if (!f.is_object()) return d;
    if (f.contains("pieces") && f["pieces"].is_array()) d["pieces"] = f["pieces"];
    if (f.contains("marks") && f["marks"].is_array()) d["marks"] = own_marks(f["marks"]);
    if (f.contains("rules_set") && f["rules_set"].is_array() && f.contains("rules") && f["rules"].is_object())
        for (const json& k : f["rules_set"])
            if (k.is_string() && f["rules"].contains(k.get<std::string>())) d["rules"][k.get<std::string>()] = str_of(f["rules"][k.get<std::string>()]);
    if (f.contains("scenes") && f["scenes"].is_array()) {   // (06.11.2026: a scene's marks "from" - the bake's own, as the room's)
        d["scenes"] = f["scenes"];
        for (json& e : d["scenes"])
            if (e.is_object() && e.contains("marks") && e["marks"].is_array()) e["marks"] = own_marks(e["marks"]);
    }
    // Original's cut of the shots back into the player's settings
    if (f.contains("orig_cut") && f["orig_cut"].is_array())
        for (const json& x : f["orig_cut"]) {
            if (!x.is_object() || !x.contains("shot") || !x["shot"].is_number_integer()) continue;
            const int rec = x["shot"].get<int>();
            json sc = json::object();
            for (const char* w : {"near", "radius"})
                if (x.contains(w) && x[w].is_number_integer()) sc[w] = x[w];
            if (x.contains("shape") && x["shape"].is_object()) sc["shape"] = x["shape"];   // 07.11.2026: the shot's cut shape
            if (!sc.empty()) d["shot_cut"][std::to_string(rec)] = sc;
            for (int w = 0; w < 2; w++) {
                const char* name = w == 0 ? "cut" : "keep";
                if (!x.contains(name) || !x[name].is_array()) continue;
                for (const json& p : x[name]) {
                    PolyKey k;
                    if (!poly_from(p, k)) continue;
                    json c = poly_json(k);
                    c["shot"] = rec;
                    c["cut"] = w == 0;
                    d["cut"].push_back(c);
                }
            }
            for (int w = 0; w < 2; w++) {   // 02.12.2026 (S96): the sides in the shot (In camera N of the Marks)
                const char* name = w == 0 ? "one" : "two";
                if (!x.contains(name) || !x[name].is_array()) continue;
                for (const json& p : x[name]) {
                    PolyKey k;
                    if (!poly_from(p, k)) continue;
                    json c = poly_json(k);
                    c["shot"] = rec;
                    c["side"] = name;
                    if (!d.contains("shot_sides") || !d["shot_sides"].is_array()) d["shot_sides"] = json::array();
                    d["shot_sides"].push_back(c);
                }
            }
        }
    for (const char* k : {"layers", "poly_layers", "layers_on", "layers_hide", "doubles_hide"})   // 12.11.2026 (S39): the pieces' layers
        if (f.contains(k)) d[k] = f.at(std::string(k));
    if (f.contains("two_sided_tex") && f["two_sided_tex"].is_array()) d["two_sided_tex"] = f["two_sided_tex"];   // (S58)
    if (f.contains("one_sided_tex") && f["one_sided_tex"].is_array()) d["one_sided_tex"] = f["one_sided_tex"];   // (S78)
    if (f.contains("all_scenes") && f["all_scenes"].is_object()) d["all_scenes"] = f["all_scenes"];   // (S79)
    return d;
}

// 13.11.2026 (S58): the room's two-sided textures (roombake.h)
static bool tex_entry(const json& e, uint16_t& tp, uint16_t& cl) {
    if (!e.is_object() || !e.contains("tpage") || !e.contains("clut") || !e["tpage"].is_string() || !e["clut"].is_string()) return false;
    uint32_t a = 0, b = 0;
    if (!hex_parse(e["tpage"].get<std::string>(), a) || !hex_parse(e["clut"].get<std::string>(), b) || a > 0xFFFF || b > 0xFFFF) return false;
    tp = (uint16_t)a;
    cl = (uint16_t)b;
    return true;
}

// (S78) a list of the room's textures by its key - "two_sided_tex", "one_sided_tex"
static std::set<std::pair<uint16_t, uint16_t>> tex_list(const json& doc, const char* key) {
    std::set<std::pair<uint16_t, uint16_t>> s;
    if (!doc.is_object() || !doc.contains(key) || !doc[key].is_array()) return s;
    for (const json& e : doc[key]) {
        uint16_t tp = 0, cl = 0;
        if (tex_entry(e, tp, cl)) s.insert({tp, cl});
    }
    return s;
}

static void tex_list_set(json& doc, const char* key, uint16_t tpage, uint16_t clut, bool on) {
    if (!doc.is_object()) return;
    json keep = json::array();
    bool had = false;
    if (doc.contains(key) && doc[key].is_array())
        for (const json& e : doc[key]) {
            uint16_t tp = 0, cl = 0;
            if (tex_entry(e, tp, cl) && tp == tpage && cl == clut) { had = true; if (!on) continue; }
            keep.push_back(e);
        }
    if (on && !had) keep.push_back(json{{"tpage", hex_up(tpage, 4)}, {"clut", hex_up(clut, 4)}});
    if (keep.empty()) doc.erase(std::string(key));
    else doc[key] = keep;
}

std::set<std::pair<uint16_t, uint16_t>> two_sided_tex(const json& doc) { return tex_list(doc, "two_sided_tex"); }

bool two_sided_tex_has(const json& doc, uint16_t tpage, uint16_t clut) { return two_sided_tex(doc).count({tpage, clut}) > 0; }

void two_sided_tex_set(json& doc, uint16_t tpage, uint16_t clut, bool on) {
    tex_list_set(doc, "two_sided_tex", tpage, clut, on);
    if (on) tex_list_set(doc, "one_sided_tex", tpage, clut, false);   // (S78) one of the two lists
}

std::set<std::pair<uint16_t, uint16_t>> one_sided_tex(const json& doc) { return tex_list(doc, "one_sided_tex"); }

void one_sided_tex_set(json& doc, uint16_t tpage, uint16_t clut, bool on) {
    tex_list_set(doc, "one_sided_tex", tpage, clut, on);
    if (on) tex_list_set(doc, "two_sided_tex", tpage, clut, false);
}

// 20.11.2026 (S79): the cutscenes' texture sides (roombake.h)
int tex_all_side(const json& s) {
    if (!s.is_object() || !s.contains("tex_all") || !s["tex_all"].is_string()) return 0;
    const std::string v = s["tex_all"].get<std::string>();
    return v == "one_sided" ? 1 : v == "two_sided" ? 2 : 0;
}

void tex_all_side_set(json& s, int side) {
    if (!s.is_object()) return;
    if (side == 1) s["tex_all"] = "one_sided";
    else if (side == 2) s["tex_all"] = "two_sided";
    else s.erase("tex_all");
}

static bool scene_is(const json& e, const std::string& id) {
    return e.is_object() && e.contains("id") && e["id"].is_string() && e["id"].get<std::string>() == id;
}

const json* scene_entry_find(const json& doc, const std::string& id) {
    if (id.empty() || !doc.is_object() || !doc.contains("scenes") || !doc["scenes"].is_array()) return nullptr;
    for (const json& e : doc["scenes"])
        if (scene_is(e, id)) return &e;
    return nullptr;
}

json* scene_entry_make(json& doc, const std::string& id) {
    if (id.empty() || !doc.is_object()) return nullptr;
    if (!doc.contains("scenes") || !doc["scenes"].is_array()) doc["scenes"] = json::array();
    for (json& e : doc["scenes"])
        if (scene_is(e, id)) return &e;
    doc["scenes"].push_back(json{{"id", id}});
    return &doc["scenes"].back();
}

const json* all_scenes_find(const json& doc) {
    return doc.is_object() && doc.contains("all_scenes") && doc["all_scenes"].is_object() ? &doc["all_scenes"] : nullptr;
}

json* all_scenes_make(json& doc) {
    if (!doc.is_object()) return nullptr;
    if (!doc.contains("all_scenes") || !doc["all_scenes"].is_object()) doc["all_scenes"] = json::object();
    return &doc["all_scenes"];
}

void scene_sides_tidy(json& doc) {
    if (!doc.is_object()) return;
    if (doc.contains("all_scenes") && (!doc["all_scenes"].is_object() || doc["all_scenes"].empty())) doc.erase("all_scenes");
    if (!doc.contains("scenes") || !doc["scenes"].is_array()) return;
    json keep = json::array();
    bool gone = false;
    for (const json& e : doc["scenes"]) {
        if (e.is_object() && e.size() == 1 && e.contains("id")) {
            gone = true;
            continue;
        }
        keep.push_back(e);
    }
    if (gone) doc["scenes"] = keep;
}

bool SceneSides::any() const {
    return all[0] || all[1] || !one[0].empty() || !one[1].empty() || !two[0].empty() || !two[1].empty();
}

int SceneSides::side(uint16_t tpage, uint16_t clut, bool textured) const {
    for (int k = 0; k < 2; k++) {
        if (textured && one[k].count({tpage, clut})) return 1;
        if (textured && two[k].count({tpage, clut})) return 2;
        if (all[k]) return all[k];
    }
    return 0;
}

SceneSides scene_sides(const json& doc, const std::string& id) {
    SceneSides r;
    if (id.empty()) return r;
    const json* sc[2] = {scene_entry_find(doc, id), all_scenes_find(doc)};
    for (int k = 0; k < 2; k++)
        if (sc[k]) {
            r.one[k] = one_sided_tex(*sc[k]);
            r.two[k] = two_sided_tex(*sc[k]);
            r.all[k] = tex_all_side(*sc[k]);
        }
    return r;
}

// 21.11.2026 (S81): the names of a file's cutscenes (ScriptPlaces)
namespace {
template <class F>
void scene_names(json& file, F&& fn) {   // fn(the string, true for a cutscene's "id") - the "cut" of its shots and its keys too
    if (!file.is_object() || !file.contains("scenes") || !file["scenes"].is_array()) return;
    auto cut = [&](json& o) {
        if (o.is_object() && o.contains("cut") && o["cut"].is_string()) fn(o["cut"], false);
    };
    for (json& e : file["scenes"]) {
        if (!e.is_object()) continue;
        if (e.contains("id") && e["id"].is_string()) fn(e["id"], true);
        if (e.contains("shots") && e["shots"].is_array())
            for (json& s : e["shots"]) cut(s);
        if (e.contains("groups") && e["groups"].is_array())
            for (json& g : e["groups"])
                if (g.is_object() && g.contains("keys") && g["keys"].is_array())
                    for (json& k : g["keys"]) cut(k);
    }
}

void name_split(const std::string& s, bool scene, std::string& mine, std::string& tail) {   // a shot's "06D0.2": "06D0" + ".2"
    const size_t dot = scene ? std::string::npos : s.find('.');
    mine = s.substr(0, dot);
    tail = dot == std::string::npos ? std::string() : s.substr(dot);
}

// a name without its tail -> its command's key in ScriptPlaces: "S0610" -> "0610", "N3" -> "N3" (a cutscene); "06D0", "N3" as
// they are (a shot); "" - it names no command ("#3")
std::string place_key(const std::string& mine, bool scene) {
    if (mine.empty() || mine[0] == '#' || mine[0] == '~') return std::string();
    if (scene) return mine[0] == 'S' ? mine.substr(1) : mine[0] == 'N' ? mine : std::string();
    return mine;
}
}  // namespace

void bake_places_out(json& file, const ScriptPlaces& places) {
    if (!file.is_object()) return;
    file.erase("script_places");
    if (places.empty()) return;
    auto built = [&](const std::string& mine, bool scene) -> std::string {   // its name in the file; "" - not in the script built
        const auto it = places.find(place_key(mine, scene));
        return it == places.end() ? std::string() : scene ? "S" + it->second : it->second;
    };
    std::set<std::string> taken;   // the file's names of the commands built
    scene_names(file, [&](json& v, bool scene) {
        std::string mine, tail;
        name_split(v.get<std::string>(), scene, mine, tail);
        const std::string b = built(mine, scene);
        if (!b.empty()) taken.insert(b);
    });
    json tab = json::object();
    scene_names(file, [&](json& v, bool scene) {
        std::string mine, tail;
        name_split(v.get<std::string>(), scene, mine, tail);
        std::string b = built(mine, scene);
        if (b.empty()) {
            if (!taken.count(mine)) return;
            b = "~" + mine;
        }
        if (b != mine) tab[b] = mine;
        v = b + tail;
    });
    if (!tab.empty()) file["script_places"] = tab;
}

void bake_places_in(json& file) {
    if (!file.is_object() || !file.contains("script_places")) return;
    const json tab = file["script_places"];
    file.erase("script_places");
    if (!tab.is_object()) return;
    scene_names(file, [&](json& v, bool scene) {
        std::string mine, tail;
        name_split(v.get<std::string>(), scene, mine, tail);
        const auto it = tab.find(mine);
        if (it != tab.end() && it->is_string()) v = it->get<std::string>() + tail;
    });
}

int bake_places_rekey(const fs::path& bf, const ScriptPlaces& places, json* now, std::string& err) {
    json f;
    if (!bake_read(bf, f, err)) return -1;
    if (!f.contains("scenes") || !f["scenes"].is_array() || f["scenes"].empty()) return 0;
    json g = f;
    bake_places_in(g);
    bake_places_out(g, places);
    if (g == f) return 0;
    if (!bake_write(bf, g, err)) return -1;
    if (now) *now = g;
    return 1;
}

bool export_has_modern(const RoomExport* e) {
    return e && e->ok && e->j.is_object() && e->j.contains("modern") && e->j["modern"].is_array() && !e->j["modern"].empty();
}

json bake_file(const json& doc, const std::string& st, const std::vector<BakeGroup>& g, const RoomExport* e,
               const std::map<std::string, std::string>& game_rules, const json& orig_cut, const std::string& made,
               const std::vector<ExpDecision>* dec) {
    json f = {{"version", 1}, {"room", st}, {"made_by", "DinoCrisisME Studio"}, {"made", made}};
    if (e && e->ok) {
        f["from_export"] = e->made;
        f["export_fnv"] = e->fnv;
        if (e->j.contains("data") && e->j["data"].is_string()) f["from_data"] = e->j["data"];   // "settings" - the rules only
    }
    json groups = json::object();
    for (const BakeGroup& x : g) groups[hex_up(x.gp, 6)] = {{"sig", hex_up(x.sig, 8)}};
    f["groups"] = groups;
    // one room for both modes (player 06.11: "not two instances, one etalon... whatever mode it is in, it stays the same"): the
    // base is the game's one set (the Modern set of the export), with no export - every group the room's script places
    f["base"] = export_has_modern(e) ? "modern" : "room";
    f["pieces"] = doc.value("pieces", json::array());
    const json set = doc.value("rules", json::object());
    auto value = [&](const std::string& rule, bool dry) -> std::string {
        if (set.contains(rule)) return str_of(set[rule]);
        auto it = game_rules.find(rule);
        if (it != game_rules.end()) return it->second;
        if (rule.rfind("user:", 0) == 0) return "1";   // the player's own marks in the game
        return dry ? "0" : "1";                        // a rule not in the catalog: as the game had it
    };
    // the player's marks (of the room: both modes, every shot), then the decisions of the rules on, as the game makes them (their
    // modes and shots), but on a polygon (or a group) the player marked - it is his
    // 08.11.2026: his Original position ("home") is no polygon of his - the rules' decisions of it stay, but their moves; the
    // mark itself goes as a move of nothing (the game adds a polygon's moves up)
    json marks = json::array();
    std::set<PolyKey> mine, home;
    for (const json& m : doc.value("marks", json::array())) {
        PolyKey k;
        const bool h = m.contains("mark") && m["mark"].is_string() && m["mark"].get<std::string>() == "home";
        if (poly_from(m, k)) (h ? home : mine).insert(k);
        json c = m;
        if (h && !c.contains("move")) c["move"] = json::array({0, 0, 0});
        marks.push_back(c);
    }
    std::set<std::string> seen;
    const std::vector<ExpDecision>* dl = dec ? dec : e && e->ok ? &e->dec : nullptr;
    if (dl)
        for (const ExpDecision& d : *dl) {
            if (!rule_on(value(d.rule, d.dry))) continue;
            if (mine.count(d.k) || mine.count(PolyKey{d.k.gp, 0, -1})) continue;
            const std::string act = mark_of_act(d.act);
            if ((act == "pull" || act == "push" || act == "twin_lose" || act == "move") && (home.count(d.k) || home.count(PolyKey{d.k.gp, 0, -1})))
                continue;
            json m = poly_json(d.k);
            m["mark"] = act;
            m["modes"] = d.modes.empty() ? std::string("both") : d.modes;
            m["shots"] = d.shots;
            if (d.value != 0) m["value"] = d.value;
            m["from"] = d.rule;
            if (seen.insert(m.dump()).second) marks.push_back(m);
        }
    f["marks"] = marks;
    // Original: the cut in front of the camera of each shot the player set (depth, radius, polygons cut and kept)
    f["orig_cut"] = orig_cut.is_array() ? orig_cut : json::array();
    json rules = json::object();
    for (auto& kv : game_rules) if (!kv.second.empty()) rules[kv.first] = kv.second;
    json rules_set = json::array();
    for (auto& kv : set.items()) { rules[kv.key()] = str_of(kv.value()); rules_set.push_back(kv.key()); }
    f["rules"] = rules;
    f["rules_set"] = rules_set;
    f["scenes"] = doc.value("scenes", json::array());
    // 12.11.2026 (S39): the pieces' layers as the player set them (the game reads past them: their marks "from" layer are
    // ui_rooms.cpp bake_layers')
    for (const char* k : {"layers", "poly_layers", "layers_on", "layers_hide", "doubles_hide"})
        if (doc.is_object() && doc.contains(k)) f[k] = doc.at(std::string(k));
    // 13.11.2026 (S58): the room's two-sided textures (the game: pt_renderer.c bk_tex_two)
    if (doc.is_object() && doc.contains("two_sided_tex") && doc["two_sided_tex"].is_array() && !doc["two_sided_tex"].empty())
        f["two_sided_tex"] = doc["two_sided_tex"];
    // 20.11.2026 (S78): the room's one-sided textures (the game: the main session's)
    if (doc.is_object() && doc.contains("one_sided_tex") && doc["one_sided_tex"].is_array() && !doc["one_sided_tex"].empty())
        f["one_sided_tex"] = doc["one_sided_tex"];
    // 20.11.2026 (S79): every cutscene's texture sides (a cutscene's own are in its entry of "scenes")
    if (doc.is_object() && doc.contains("all_scenes") && doc["all_scenes"].is_object() && !doc["all_scenes"].empty())
        f["all_scenes"] = doc["all_scenes"];
    return f;
}

bool bake_read(const fs::path& f, json& file, std::string& err) {
    Bytes b;
    if (!read_file(f, b)) { err = "cannot read " + path_u8(f); return false; }
    try {
        file = json::parse(b.begin(), b.end());
    } catch (const std::exception& x) {
        err = std::string("not JSON: ") + x.what();
        return false;
    }
    if (!file.is_object() || !file.contains("version") || !file["version"].is_number_integer() || file["version"].get<int>() < 1) { err = "not a bake (version)"; return false; }
    return true;
}

bool bake_write(const fs::path& f, const json& file, std::string& err, std::string* kept) {
    std::string bak;
    Bytes b;
    std::error_code ec;
    if (fs::is_regular_file(f, ec) && read_file(f, b) && !b.empty()) {   // (S182, the review) one that does not read: aside, nothing of it lost
        const json old = json::parse(b.begin(), b.end(), nullptr, false);
        if (!old.is_object()) {
            bak = put_aside(f);
            if (bak.empty()) { err = path_u8(f) + " does not read and cannot be put aside"; return false; }
        }
    }
    if (!write_text(f, file.dump(1) + "\n", WF_DISK | WF_WHOLE)) {   // (S182) the game reads it: whole or none
        put_back(f, bak);
        err = "cannot write " + path_u8(f);
        return false;
    }
    if (kept) *kept = bak;
    return true;
}

std::string bake_state(const json* f, const RoomExport* e, const std::vector<BakeGroup>& g, std::string& why,
                       const std::string& calc_fnv, int calc_n) {
    why.clear();
    if (!f) return "Not baked";
    if (f->contains("groups") && (*f)["groups"].is_object())
        for (auto& kv : (*f)["groups"].items()) {
            uint32_t gp = 0, sig = 0;
            if (!hex_parse(kv.key(), gp)) continue;
            // 03.12.2026 (S104): a copy of a piece the build put there (no group of the disc; the game checks its sig)
            if (f->contains("piece_copies") && (*f)["piece_copies"].is_object() && (*f)["piece_copies"].contains(kv.key())) continue;
            const BakeGroup* now = nullptr;
            for (const BakeGroup& x : g) if (x.gp == gp) now = &x;
            const std::string s = kv.value().is_object() ? kv.value().value("sig", std::string()) : std::string();
            if (!now) { why = "group " + kv.key() + " is not on this disc"; return "Out of date"; }
            if (hex_parse(s, sig) && sig != now->sig) { why = "group " + kv.key() + " differs on this disc"; return "Out of date"; }
        }
    // 07.11.2026 (player: "no, it is not baked" of a Draft the game took): the state as the dev game takes the file
    // (pt_renderer.c bk_load) - its base the room's own set, its export the same as at the bake (export_fnv)
    const std::string base = f->value("base", std::string());
    if (base != "room") {
        why = "Made over the game's set \"" + base + "\": the game takes a bake of the room's own set only (base room) - not taken";
        return "Not taken";
    }
    if (e && e->ok) {
        if (f->value("from_export", std::string()) != e->made || f->value("export_fnv", std::string()) != e->fnv) {
            why = f->contains("export_fnv") ? "The game's export changed after the bake (" + e->made + "): the game does not take it - Save again"
                                            : "The game's export (" + e->made + ") came after the bake: Save again to bake with it";
            return "Out of date";
        }
        int fresh = 0;
        const json r = f->value("rules", json::object());
        for (auto& kv : e->rules) if (!kv.second.empty() && !r.contains(kv.first)) fresh++;
        if (fresh) { why = strfmt("%d rules are new in the game", fresh); return "Out of date"; }
        // 4.5 P15: a number of a rule with decisions changed - its decisions were made at the export's value (a switch on or
        // off is no change: the export has its live or dry decisions)
        std::set<std::string> dec_rules;
        for (const ExpDecision& d : e->dec) dec_rules.insert(d.rule);
        auto flag = [](const std::string& v) { return v.empty() || v == "0" || v == "1"; };
        for (const std::string& k : dec_rules) {
            const auto it = e->rules.find(k);
            if (it == e->rules.end() || !r.contains(k) || !r[k].is_string()) continue;
            const std::string v = r[k].get<std::string>();
            if (v != it->second && !(flag(v) && flag(it->second))) {
                why = k + " is " + v + " here, its decisions were made at " + (it->second.empty() ? std::string("the default") : it->second) +
                      ": Test in game with it for a new export";
                return "Out of date";
            }
        }
    }
    // 09.11.2026 (S28): baked with the decisions the calculation made on the room's saves - other ones now (a new save, a rule)
    const json cd = f->value("calc_decisions", json::object());
    const std::string was = cd.is_object() ? cd.value("fnv", std::string()) : std::string();
    if (!was.empty() && !calc_fnv.empty() && was != calc_fnv) {
        why = strfmt("The calculation on the room's saves decides otherwise now (%d decisions;\na new save or a rule set here): Save again", calc_n);
        return "Out of date";
    }
    why = "The game takes it when it enters the room";
    if (!f->contains("from_export")) why += ".\nMade with no export of the game: the room's pieces and your marks";
    else if (f->value("from_data", std::string()) == "settings")
        why += ".\nMade from the rules of the room only: the game's shots, sets and the rules' decisions\nby polygon come with its calculation (4.6)";
    if (!was.empty()) {   // 30.11.2026 (S93): its n has the held ones too (a rule set off here, a polygon of the player's)
        const int held = cd.contains("held") && cd["held"].is_array() ? (int)cd["held"].size() : 0;
        why += strfmt(".\nWith the %d decisions of the rules the calculation made on the room's saves", cd.value("n", 0) - held);
        if (held > 0) why += strfmt(" (%d more held in it)", held);
    } else if (!calc_fnv.empty() && calc_n > 0)   // (S93) the game's rules act live in its own auto-bake only; in a bake of the
        // Studio it keeps them off (pt_renderer.c, DC_ROOM_BAKE_STUDIO_QUIET)
        why += strfmt(".\nWithout the %d decisions of the rules the calculation makes on the room's saves:\n%s; Save bakes them", calc_n,
                      f->value("made_by", std::string()) == "DinoCrisisME auto-bake" ? "the game's rules act live here (an auto-bake)"
                                                                                       : "the game keeps its rules off in a room the Studio baked");
    return "Baked";
}

std::string now_stamp() {
    time_t t = time(nullptr);
    struct tm lt;
    localtime_s(&lt, &t);
    char b[32];
    strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &lt);
    return b;
}

// ---------------------------------------------------------------- 08.11.2026 (R8): the collision bake, contract 4.3 v1
namespace {

int floor_ndiff(const FloorRec& a, const FloorRec& b) {
    int n = (a.type != b.type) + (a.flags != b.flags) + (a.pad != b.pad) + (a.x != b.x) + (a.z != b.z) + (a.sx != b.sx) + (a.sz != b.sz);
    for (int k = 0; k < 4; k++) n += a.h[k] != b.h[k];
    return n;
}
int wall_ndiff(const WallRec& a, const WallRec& b) {
    return (a.type != b.type) + (a.flag != b.flag) + (a.lvl_lo != b.lvl_lo) + (a.lvl_hi != b.lvl_hi) + (a.x != b.x) + (a.z != b.z) +
           (a.sx != b.sx) + (a.sz != b.sz) + (a.attr != b.attr) + (a.spare != b.spare);
}

// the fields of a record: all (an add) or, with was, only the changed ones (a set); pad - only when not 0 or changed
json floor_json(const FloorRec& f, const FloorRec* was) {
    json o = json::object();
    if (!was || was->type != f.type) o["type"] = f.type;
    if (!was || was->flags != f.flags) o["flags"] = f.flags;
    if (was ? was->pad != f.pad : f.pad != 0) o["pad"] = f.pad;
    if (!was || was->x != f.x) o["x"] = f.x;
    if (!was || was->z != f.z) o["z"] = f.z;
    if (!was || was->sx != f.sx) o["sx"] = f.sx;
    if (!was || was->sz != f.sz) o["sz"] = f.sz;
    if (!was || memcmp(was->h, f.h, sizeof f.h) != 0) o["h"] = {f.h[0], f.h[1], f.h[2], f.h[3]};
    return o;
}
json wall_json(const WallRec& w, const WallRec* was) {
    json o = json::object();
    if (!was || was->type != w.type) o["type"] = w.type;
    if (!was || was->flag != w.flag) o["flag"] = w.flag;
    if (!was || was->lvl_lo != w.lvl_lo) o["lvl_lo"] = w.lvl_lo;
    if (!was || was->lvl_hi != w.lvl_hi) o["lvl_hi"] = w.lvl_hi;
    if (!was || was->x != w.x) o["x"] = w.x;
    if (!was || was->z != w.z) o["z"] = w.z;
    if (!was || was->sx != w.sx) o["sx"] = w.sx;
    if (!was || was->sz != w.sz) o["sz"] = w.sz;
    if (!was || was->attr != w.attr) o["attr"] = w.attr;
    if (!was || was->spare != w.spare) o["spare"] = w.spare;
    return o;
}

template <class T> bool cb_num(const json& o, const char* k, T& v, long long lo, long long hi, std::string& err) {
    if (!o.count(k)) return true;
    const json& j = o.at(k);
    if (!j.is_number_integer()) { err = std::string("\"") + k + "\" is not a whole number"; return false; }
    const long long n = j.get<long long>();
    if (n < lo || n > hi) { err = strfmt("\"%s\" %lld is out of %lld..%lld", k, n, lo, hi); return false; }
    v = (T)n;
    return true;
}
bool floor_put(const json& o, FloorRec& f, std::string& err) {
    if (!o.is_object()) { err = "the fields of a floor are not an object"; return false; }
    if (!cb_num(o, "type", f.type, 0, 255, err) || !cb_num(o, "flags", f.flags, 0, 255, err) || !cb_num(o, "pad", f.pad, 0, 65535, err) ||
        !cb_num(o, "x", f.x, -32768, 32767, err) || !cb_num(o, "z", f.z, -32768, 32767, err) || !cb_num(o, "sx", f.sx, 0, 65535, err) ||
        !cb_num(o, "sz", f.sz, 0, 65535, err))
        return false;
    if (o.count("h")) {
        const json& h = o.at("h");
        if (!h.is_array() || h.size() != 4) { err = "\"h\" is not 4 heights"; return false; }
        for (int k = 0; k < 4; k++) {
            if (!h[k].is_number_integer() || h[k].get<long long>() < -32768 || h[k].get<long long>() > 32767) {
                err = "a height of \"h\" is out of -32768..32767";
                return false;
            }
            f.h[k] = (int16_t)h[k].get<long long>();
        }
    }
    return true;
}
bool wall_put(const json& o, WallRec& w, std::string& err) {
    if (!o.is_object()) { err = "the fields of a wall are not an object"; return false; }
    return cb_num(o, "type", w.type, 0, 255, err) && cb_num(o, "flag", w.flag, 0, 255, err) && cb_num(o, "lvl_lo", w.lvl_lo, 0, 255, err) &&
           cb_num(o, "lvl_hi", w.lvl_hi, 0, 255, err) && cb_num(o, "x", w.x, -32768, 32767, err) && cb_num(o, "z", w.z, -32768, 32767, err) &&
           cb_num(o, "sx", w.sx, 0, 65535, err) && cb_num(o, "sz", w.sz, 0, 65535, err) && cb_num(o, "attr", w.attr, 0, 65535, err) &&
           cb_num(o, "spare", w.spare, -32768, 32767, err);
}

// one row: the disc's records a, the studio's b - a's records in their order, some out, some changed, then the new ones. The
// cheapest such reading: a record as it was 0, changed 100 + its changed fields, out or new 100 (so a record kept in place wins
// over a delete and an add); its sets and dels by the disc's numbers, then the adds
template <class R, class ND, class JS>
void cb_row(int row, const std::vector<R>& a, const std::vector<R>& b, ND ndiff, JS tojson, json& out) {
    const int na = (int)a.size(), nb = (int)b.size(), W = nb + 1;
    std::vector<int> D((size_t)(na + 1) * W, INT_MAX / 4);
    std::vector<uint8_t> how((size_t)(na + 1) * W, 0);   // 1 - a[i-1] out, 2 - a[i-1] is b[j-1]
    D[0] = 0;
    for (int i = 1; i <= na; i++)
        for (int j = 0; j <= std::min(i, nb); j++) {
            int best = D[(size_t)(i - 1) * W + j] + 100, h = 1;
            if (j > 0) {
                const int nd = ndiff(a[i - 1], b[j - 1]);
                const int c = D[(size_t)(i - 1) * W + j - 1] + (nd ? 100 + nd : 0);
                if (c < best) { best = c; h = 2; }
            }
            D[(size_t)i * W + j] = best;
            how[(size_t)i * W + j] = (uint8_t)h;
        }
    int k = 0, bestk = INT_MAX;
    for (int j = 0; j <= std::min(na, nb); j++) {
        const int c = D[(size_t)na * W + j] + (nb - j) * 100;
        if (c < bestk) { bestk = c; k = j; }
    }
    std::vector<json> ed;   // from the last record of the disc back
    for (int i = na, j = k; i > 0; i--) {
        if (j > 0 && how[(size_t)i * W + j] == 2) {
            if (ndiff(a[i - 1], b[j - 1])) ed.push_back({{"row", row}, {"i", i - 1}, {"set", tojson(b[j - 1], &a[i - 1])}});
            j--;
        } else ed.push_back({{"row", row}, {"del", i - 1}});
    }
    for (auto it = ed.rbegin(); it != ed.rend(); ++it) out.push_back(*it);
    for (int j = k; j < nb; j++) out.push_back({{"row", row}, {"add", tojson(b[j], nullptr)}});
}

}  // namespace

uint32_t collision_sig(const Collision& c) {
    uint32_t h = 0x811C9DC5u;
    for (int r = 0; r < 17; r++) {
        if (r < (int)c.floors.size())
            for (const FloorRec& f : c.floors[r]) h = fnv1a32((const uint8_t*)&f, sizeof f, h);
        if (r < (int)c.walls.size())
            for (const WallRec& w : c.walls[r]) h = fnv1a32((const uint8_t*)&w, sizeof w, h);
    }
    return h;
}

json collision_bake(const std::string& st, const Collision& disc, const Collision& edited, const std::string& made) {
    static_assert(sizeof(FloorRec) == 20 && sizeof(WallRec) == 16, "the records as on the disc");
    static const std::vector<FloorRec> nf;
    static const std::vector<WallRec> nw;
    json fl = json::array(), wl = json::array();
    for (int r = 0; r < 17; r++) {
        cb_row(r, r < (int)disc.floors.size() ? disc.floors[r] : nf, r < (int)edited.floors.size() ? edited.floors[r] : nf, floor_ndiff, floor_json, fl);
        cb_row(r, r < (int)disc.walls.size() ? disc.walls[r] : nw, r < (int)edited.walls.size() ? edited.walls[r] : nw, wall_ndiff, wall_json, wl);
    }
    json j = {{"version", 1}, {"room", st}, {"sig", hex_up(collision_sig(disc), 8)}, {"floors", fl}, {"walls", wl},
              {"made_by", "DinoCrisisME Studio"}};
    if (!made.empty()) j["made"] = made;
    return j;
}

bool collision_bake_apply(const Collision& disc, const json& bake, Collision& out, std::string& err) {
    try {
        if (!bake.is_object() || !bake.count("version") || !bake.at("version").is_number_integer() || bake.at("version").get<int>() != 1) {
            err = "not a collision bake of version 1";
            return false;
        }
        uint32_t sig = 0;
        if (!bake.count("sig") || !bake.at("sig").is_string() || !hex_parse(bake.at("sig").get<std::string>(), sig) || sig != collision_sig(disc)) {
            err = "its sig is not of this collision (the records of the room differ)";
            return false;
        }
        std::vector<std::vector<FloorRec>> fl(17), fadd(17);
        std::vector<std::vector<WallRec>> wl(17), wadd(17);
        std::vector<std::vector<uint8_t>> foff(17), woff(17);
        for (int r = 0; r < 17; r++) {
            if (r < (int)disc.floors.size()) fl[r] = disc.floors[r];
            if (r < (int)disc.walls.size()) wl[r] = disc.walls[r];
            foff[r].assign(fl[r].size(), 0);
            woff[r].assign(wl[r].size(), 0);
        }
        auto each = [&](const char* key, bool walls) {
            if (!bake.count(key)) return true;
            const json& arr = bake.at(key);
            if (!arr.is_array()) { err = std::string("\"") + key + "\" is not a list"; return false; }
            for (const json& e : arr) {
                if (!e.is_object() || !e.count("row") || !e.at("row").is_number_integer()) { err = std::string(key) + ": an edit with no row"; return false; }
                const int row = e.at("row").get<int>();
                if (row < 0 || row >= 17) { err = strfmt("%s: row %d is not 0..16", key, row); return false; }
                const int n = walls ? (int)wl[row].size() : (int)fl[row].size();
                const char* what = e.count("set") ? "i" : e.count("del") ? "del" : nullptr;
                if (what) {
                    const int i = e.count(what) && e.at(what).is_number_integer() ? e.at(what).get<int>() : -1;
                    if (i < 0 || i >= n) { err = strfmt("%s: row %d has no record %d on the disc", key, row, i); return false; }
                    if (!e.count("set")) (walls ? woff : foff)[row][i] = 1;
                    else if (walls ? !wall_put(e.at("set"), wl[row][i], err) : !floor_put(e.at("set"), fl[row][i], err)) return false;
                } else if (e.count("add")) {
                    if (walls) {
                        WallRec w{};
                        if (!wall_put(e.at("add"), w, err)) return false;
                        wadd[row].push_back(w);
                    } else {
                        FloorRec f{};
                        if (!floor_put(e.at("add"), f, err)) return false;
                        fadd[row].push_back(f);
                    }
                } else { err = strfmt("%s: an edit of row %d is none of set, add, del", key, row); return false; }
            }
            return true;
        };
        if (!each("floors", false) || !each("walls", true)) return false;
        out = disc;
        out.floors.assign(17, {});
        out.walls.assign(17, {});
        for (int r = 0; r < 17; r++) {
            for (size_t i = 0; i < fl[r].size(); i++)
                if (!foff[r][i]) out.floors[r].push_back(fl[r][i]);
            out.floors[r].insert(out.floors[r].end(), fadd[r].begin(), fadd[r].end());
            for (size_t i = 0; i < wl[r].size(); i++)
                if (!woff[r][i]) out.walls[r].push_back(wl[r][i]);
            out.walls[r].insert(out.walls[r].end(), wadd[r].begin(), wadd[r].end());
            if (fl[r].size() + fadd[r].size() > 255 || wl[r].size() + wadd[r].size() > 255) {
                err = strfmt("row %d would have over 255 records", r);
                return false;
            }
        }
        return true;
    } catch (const std::exception& ex) {
        err = ex.what();
        return false;
    }
}

bool collision_same(const Collision& a, const Collision& b) {
    for (int r = 0; r < 17; r++) {
        const size_t fa = r < (int)a.floors.size() ? a.floors[r].size() : 0, fb = r < (int)b.floors.size() ? b.floors[r].size() : 0;
        const size_t wa = r < (int)a.walls.size() ? a.walls[r].size() : 0, wb = r < (int)b.walls.size() ? b.walls[r].size() : 0;
        if (fa != fb || wa != wb) return false;
        if (fa && memcmp(a.floors[r].data(), b.floors[r].data(), fa * sizeof(FloorRec)) != 0) return false;
        if (wa && memcmp(a.walls[r].data(), b.walls[r].data(), wa * sizeof(WallRec)) != 0) return false;
    }
    return true;
}

// ---- 13.11.2026 (S49): the groups the story changes (roombake.h RoomDyn; a port of the main session's dynscan.py, line by line)
namespace {
// the lengths of the script's commands as dynscan.py has them (the game's pt_renderer.c ss_index)
const uint8_t kDynOpSize[128] = {1,  4, 4, 4,  0, 4,  4, 4,  4, 8,  4, 4, 0,  4, 0, 0,  0, 0, 4, 4, 4, 8, 4, 4, 4, 1, 1, 1,  1, 1, 1,  1,
                                 24, 8, 4, 32, 8, 4,  4, 4,  32, 8, 8, 8, 4,  4, 20, 4, 4, 4, 4, 4, 4, 8, 8, 8, 4, 4, 12, 4, 8, 12, 4, 8,
                                 12, 4, 20, 8, 8, 8,  8, 4,  4, 4,  4, 12, 32, 8, 8, 8, 8, 8, 4, 12, 4, 12, 28, 8, 8, 20, 4, 44, 4, 4, 20, 12,
                                 4,  4, 8, 8,  4, 4,  4, 8,  8, 4,  8, 4, 4,  4, 4, 4,  1, 1, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,  4, 4, 4,  4};
struct DynSec {
    const Bytes& s;
    explicit DynSec(const Bytes& b) : s(b) {}
    int b8(int64_t a) const { return a >= 0 && a < (int64_t)s.size() ? s[(size_t)a] : 0; }
    uint32_t u32(int64_t a) const { return a >= 0 && a + 4 <= (int64_t)s.size() ? le32(&s[(size_t)a]) : 0; }
    int s16(int64_t a) const { return a >= 0 && a + 2 <= (int64_t)s.size() ? (int)(int16_t)(s[(size_t)a] | (s[(size_t)a + 1] << 8)) : 0; }
    int size(int64_t pc) const {
        const int op = b8(pc);
        switch (op) {
        case 0x0F: case 0x01: case 0x05: case 0x22: case 0x48: case 0x04: case 0x10: case 0x0C: case 0x0E: case 0x26: case 0x2F: return 4;
        case 0x29: case 0x3C: return 8;
        case 0x23: return 32;
        case 0x5A: return 4 + 8 * b8(pc + 3);
        case 0x28: {   // a zone: its length by its type (the game's table 0x80019310, as script.cpp has it)
            const int t = b8(pc + 2);
            if (t >= 12) return 4;
            return t == 0 ? 48 : t == 1 ? 40 : t == 3 ? 36 : t == 4 ? 44 : t == 7 ? 52 : 32;
        }
        default: return kDynOpSize[op & 127];
        }
    }
};
struct DynOp { int64_t pc; char k; int slot; uint32_t v; };
struct DynSt { uint32_t g[64]; uint8_t v[64]; int nf, steps; };

// 26.12.2026 (S200): where a jump goes: FOR 09 / 17 (its end), JUMP 0C, BRANCH 0E - so far on; NEXT 0A - so far back
int64_t dyn_jump(const DynSec& S, int64_t pc) { return S.b8(pc) == 0x0A ? pc - S.s16(pc + 2) : pc + S.s16(pc + 2); }

// the commands of a routine the game can come to, by their place (its jumps followed: no text or data behind it)
std::vector<int64_t> dyn_flow(const DynSec& S, int64_t from, int64_t end) {
    std::set<int64_t> met;
    std::vector<int64_t> todo{from};
    while (!todo.empty() && met.size() < 8000) {
        int64_t pc = todo.back();
        todo.pop_back();
        while (pc >= from && pc + 4 <= end && met.insert(pc).second) {
            const int op = S.b8(pc), sz = S.size(pc);
            if (op == 0x04 || op == 0x05 || op == 0x10 || op == 0x11 || (op == 0x28 && S.b8(pc + 2) >= 12)) break;
            if (op == 0x09 || op == 0x0A || op == 0x0C || op == 0x0E || op == 0x17) {
                todo.push_back(dyn_jump(S, pc));
                if (op == 0x0C || (op == 0x0E && S.b8(pc + 1) == 0)) break;
            }
            if (!sz) break;
            pc += sz;
        }
    }
    return std::vector<int64_t>(met.begin(), met.end());
}

// 26.12.2026 (S200): roombake.h RoomDyn::moved
void dyn_moved(const DynSec& S, const std::vector<int64_t>& subpc, const std::vector<int64_t>& subend, const std::vector<char>& init,
               const std::vector<char>& camsub, const std::vector<int>& cam_roots, int stage,
               std::map<int, std::map<uint32_t, std::set<int>>>& out) {
    constexpr int kStill = 12;   // mm: a patch of the light map; what goes no farther and back stands
    const int n = (int)subpc.size();
    std::vector<std::vector<int64_t>> L((size_t)n);
    for (int i = 0; i < n; i++) L[(size_t)i] = dyn_flow(S, subpc[(size_t)i], subend[(size_t)i]);
    auto cls = [&](int i) { return i == 0 || init[(size_t)i] ? 'i' : camsub[(size_t)i] ? 's' : 'e'; };
    // the routines the game comes to
    std::vector<char> on((size_t)n, 0);
    std::vector<int> todo;
    auto go = [&](int i) {
        if (i < 0 || i >= n || on[(size_t)i]) return;
        on[(size_t)i] = 1;
        todo.push_back(i);
    };
    go(0);
    for (int c : cam_roots) go(c);
    while (!todo.empty()) {
        const int i = todo.back();
        todo.pop_back();
        for (int64_t pc : L[(size_t)i]) {
            const int op = S.b8(pc);
            if (op == 0x01 || op == 0x05 || op == 0x0F) go(S.s16(pc + 2));   // FORK, RESTART, CALL
            else if (op == 0x28 && S.b8(pc + 2) == 3) go(S.s16(pc + 30));    // a run zone: Regina walks in
            else if (op == 0x5B) go(S.b8(pc + 27));                          // a follower's
        }
    }
    struct Start { int sub; size_t at; int op; };
    std::vector<std::vector<Start>> by((size_t)n);              // a routine -> the commands that start it
    std::map<int, std::map<uint32_t, bool>> made;               // slot -> its groups; true - only cameras' routines put it, at the room's zero
    for (int i = 0; i < n; i++) {
        if (!on[(size_t)i]) continue;
        for (size_t k = 0; k < L[(size_t)i].size(); k++) {
            const int64_t pc = L[(size_t)i][k];
            const int op = S.b8(pc);
            if (op == 0x01 || op == 0x05 || op == 0x0F) {
                const int to = S.s16(pc + 2);
                if (to >= 0 && to < n) by[(size_t)to].push_back({i, k, op});
            } else if (op == 0x23) {
                const uint32_t g = S.u32(pc + 8) & 0x1FFFFFu;
                const bool body = cls(i) == 's' && !S.u32(pc + 12) && !S.u32(pc + 16) && !S.u32(pc + 20);
                const auto it = made[S.b8(pc + 1)].emplace(g, body).first;
                it->second = it->second && body;
                if (S.b8(pc + 2)) out[S.b8(pc + 1)][g].insert(i);   // made with an animation or a routine of the stage that moves it
            }
        }
    }
    // the group in the slot when command `at` of routine s runs: made there before it by s or by what starts s; else each put there
    std::function<void(int, size_t, int, std::set<int>&, std::set<uint32_t>&)> own = [&](int s, size_t at, int sl, std::set<int>& met, std::set<uint32_t>& g) {
        for (size_t m = at; m-- > 0;) {
            const int64_t pc = L[(size_t)s][m];
            if (S.b8(pc) != 0x23 || S.b8(pc + 1) != sl) continue;
            g.insert(S.u32(pc + 8) & 0x1FFFFFu);
            return;
        }
        if (!met.insert(s).second) return;
        for (const Start& q : by[(size_t)s])
            if (cls(q.sub) != 'i') own(q.sub, q.at, sl, met, g);
    };
    auto there = [&](int s, size_t at, int sl) {
        std::set<int> met;
        std::set<uint32_t> g;
        own(s, at, sl, met, g);
        const auto it = made.find(sl);
        if (!g.empty() || it == made.end()) return g;
        for (const auto& [x, body] : it->second)
            if (!body) g.insert(x);
        if (g.empty())
            for (const auto& [x, body] : it->second) g.insert(x);
        return g;
    };
    struct Go { int sub, field, v; int64_t loop; };                        // v - what a CALC adds, mm; 0 - not known
    std::map<std::pair<int, uint32_t>, std::vector<Go>> gos;
    struct Hang { int slot; uint32_t g; int cat, num; };
    std::vector<Hang> hangs;
    int shaft = 0;                                                         // slots 0.. of the walls the lift of the stage runs round
    for (int i = 0; i < n; i++) {
        if (!on[(size_t)i]) continue;
        const std::vector<int64_t>& C = L[(size_t)i];
        std::vector<std::pair<int64_t, int64_t>> loops;                    // a jump back: from where it goes to, to itself
        for (int64_t pc : C) {
            const int op = S.b8(pc);
            if ((op == 0x0A || op == 0x0C || op == 0x0E) && dyn_jump(S, pc) <= pc) loops.push_back({dyn_jump(S, pc), pc});
        }
        auto loop_of = [&](int64_t pc) {                                   // the innermost loop it is in, -1 - run once
            int64_t at = -1, len = 0;
            for (const auto& [a, b] : loops)
                if (a <= pc && pc <= b && (at < 0 || b - a < len)) { at = a; len = b - a; }
            return at;
        };
        auto place_op = [&](int64_t pc) {                                  // the property it writes (3..8), 1 - by its own (31, 33, 36, 37), 0 - none
            const int op = S.b8(pc), f = op == 0x39 ? S.b8(pc + 1) : S.b8(pc + 2);
            if (op == 0x31 || op == 0x33 || op == 0x36 || op == 0x37) return 1;
            return (op == 0x2A || op == 0x2B || op == 0x39 || op == 0x51) && f >= 3 && f <= 8 ? f : 0;
        };
        auto calc_v = [&](int64_t pc) { return S.b8(pc) == 0x2B && S.b8(pc + 1) <= 1 ? (S.b8(pc + 1) ? -1 : 1) * (int)S.u32(pc + 4) : 0; };
        std::set<std::pair<int, int>> her;                                 // what she is put elsewhere by at once (property, how much)
        int cat = -1, num = -1;
        for (int64_t pc : C) {
            if (S.b8(pc) == 0x22) { cat = S.b8(pc + 1); num = S.b8(pc + 2); }
            else if (cat == 2 && num == 10 && place_op(pc) >= 3 && calc_v(pc) && loop_of(pc) < 0) her.insert({place_op(pc), std::abs(calc_v(pc))});
        }
        auto note = [&](int s, size_t at, int sl, int64_t pc) {            // the piece in slot sl at command `at` of routine s
            const int op = S.b8(pc), f = place_op(pc), v = calc_v(pc);
            const bool adds = op == 0x31 || op == 0x33 || op == 0x2B || op == 0x51;
            const int64_t lp = loop_of(pc);
            if (cls(i) != 'e' && !adds) return;                            // put in its place by the start, or for a camera's own view
            if (cls(i) == 'i' && lp < 0) return;
            if (v && lp < 0 && her.count({f, std::abs(v)})) return;        // the whole scene, she too
            for (uint32_t g : there(s, at, sl)) gos[{sl, g}].push_back({i, f, v, lp});
        };
        cat = num = -1;
        for (size_t k = 0; k < C.size(); k++) {
            const int64_t pc = C[k];
            const int op = S.b8(pc);
            if (op == 0x22) { cat = S.b8(pc + 1); num = S.b8(pc + 2); }
            else if (op == 0x54 && cat == 3) {
                for (uint32_t g : there(i, k, num)) hangs.push_back({num, g, S.b8(pc + 1), S.b8(pc + 2)});
            } else if (place_op(pc) && cat == 3) note(i, k, num, pc);
            else if (place_op(pc) && cat < 0)                              // called with a piece picked (ST100's 11, ST401's 22)
                for (const Start& q : by[(size_t)i]) {
                    if (q.op != 0x0F) continue;
                    int c = -1, m = -1;
                    for (size_t x = 0; x < q.at; x++)
                        if (S.b8(L[(size_t)q.sub][x]) == 0x22) { c = S.b8(L[(size_t)q.sub][x] + 1); m = S.b8(L[(size_t)q.sub][x] + 2); }
                    if (c == 3) note(q.sub, q.at, m, pc);
                }
            else if (op == 0x58 && S.b8(pc + 2) == 0x16 && (stage == 4 || stage == 6 || stage == 9)) shaft = stage == 4 ? 3 : 5;
        }
    }
    for (const auto& [key, G] : gos) {
        std::map<std::array<int64_t, 3>, std::pair<int, int>> t;           // a round of a loop: what it adds up to, how far it goes
        bool still = true;
        for (const Go& g : G) {
            still = still && g.v && g.field >= 3 && g.field <= 5;
            auto& q = t[{(int64_t)g.sub, g.loop, (int64_t)g.field}];
            q.first += g.v;
            q.second += std::abs(g.v);
        }
        for (const auto& kv : t) still = still && kv.second.first == 0 && kv.second.second <= 2 * kStill;
        if (still) continue;
        for (const Go& g : G) out[key.first][key.second].insert(g.sub);
    }
    for (int round = 0; round < 8; round++) {                              // what hangs on a piece that moves, on an actor
        bool more = false;
        for (const Hang& h : hangs) {
            const auto p = out.find(h.num);
            if (!(h.cat == 2 || (h.cat == 3 && p != out.end() && !p->second.empty()))) continue;
            std::set<int> who;
            if (h.cat == 3)
                for (const auto& kv : p->second) who.insert(kv.second.begin(), kv.second.end());
            more = out[h.slot].emplace(h.g, who).second || more;
        }
        if (!more) break;
    }
    for (int sl = 0; sl < shaft; sl++) out.erase(sl);
}

// 26.12.2026 (S203): roombake.h RoomDyn::start. The start: routine 0, what it calls (0F) and goes on as (05). A flag it tests (14, 26, 52) and a
// value it compares (15, 29: the room she comes in from) are answered both ways, the same each time along a way; a flag of category 3 is a
// signal of the room, clear as she comes in. A way that never ends (a loop on a flag) is none
void dyn_start(const DynSec& S, const std::vector<int64_t>& subpc, RoomDyn& d) {
    constexpr size_t kStates = 60000;
    struct At {
        int64_t pc = 0;
        std::vector<int64_t> ret;                                 // where its calls go back to
        std::map<int, int> slot;                                  // slot -> its piece (d.start)
        std::map<int, bool> flag;                                 // category * 1000 + number: the answer, or what the way set
        std::map<std::pair<int, int>, bool> cmp;                  // a value (what is selected, its property) with a number: equal or not
        std::set<int> forks;                                      // the routines it set off
        int yes = 0, no = 0, var = -1, val = 0, cat = 0, num = 0; // the last answer (the bits a BRANCH asks, known set and known clear), what it compared; SELECT
    };
    const int n = (int)subpc.size();
    std::map<RoomDyn::StartPiece, int> id;
    auto piece = [&](int64_t pc) {
        RoomDyn::StartPiece p;
        p.slot = S.b8(pc + 1);
        p.gp = S.u32(pc + 8) & 0x1FFFFFu;
        for (int k = 0; k < 6; k++) p.at[(size_t)k] = (int16_t)S.s16(pc + 12 + 2 * k);
        const auto it = id.emplace(p, (int)d.start.size());
        if (it.second) d.start.push_back(p);
        return it.first->second;
    };
    auto answer = [](At& a, int bits) { a.yes = bits; a.no = ~bits; a.var = -1; };
    std::set<std::vector<int64_t>> seen;
    std::map<std::set<int>, std::set<std::set<int>>> ends;        // the routines set off -> the pieces in the slots
    std::vector<At> todo(1);
    todo[0].pc = n ? subpc[0] : -1;
    while (!todo.empty()) {
        At a = std::move(todo.back());
        todo.pop_back();
        for (int steps = 0; a.pc >= 0 && a.pc + 4 <= (int64_t)S.s.size() && steps < 8000; steps++) {
            const int op = S.b8(a.pc), arg = S.s16(a.pc + 2);
            if (op == 0x01 || op == 0x05 || op == 0x0C || op == 0x0E || op == 0x0F) {
                std::vector<int64_t> k{a.pc, a.yes, a.no, a.var, a.val, a.cat, a.num, (int64_t)a.ret.size()};
                k.insert(k.end(), a.ret.begin(), a.ret.end());
                for (const auto& [s, p] : a.slot) k.push_back(p);
                k.push_back(-1);
                for (const auto& [f, v] : a.flag) k.push_back(f * 2 + v);
                k.push_back(-1);
                for (const auto& [c, v] : a.cmp) k.insert(k.end(), {c.first, c.second, v});
                k.push_back(-1);
                k.insert(k.end(), a.forks.begin(), a.forks.end());
                if (!seen.insert(std::move(k)).second) break;
                if (seen.size() > kStates) {                      // no word on this room
                    d.start.clear();
                    return;
                }
            }
            if (op == 0x11 || (op == 0x28 && S.b8(a.pc + 2) >= 12) || ((op == 0x04 || op == 0x10) && a.ret.empty())) {
                std::set<int> on;
                for (const auto& [s, p] : a.slot) on.insert(p);
                ends[a.forks].insert(std::move(on));
                break;
            }
            if (op == 0x04 || op == 0x10) {
                a.pc = a.ret.back();
                a.ret.pop_back();
                continue;
            }
            if (op == 0x05 || op == 0x0F) {
                if (arg < 0 || arg >= n || a.ret.size() >= 8) {
                    if (op == 0x05) break;
                } else {
                    if (op == 0x0F) a.ret.push_back(a.pc + 4);
                    a.pc = subpc[(size_t)arg];
                    continue;
                }
            } else if (op == 0x0C) {
                a.pc += arg;
                continue;
            } else if (op == 0x0E) {
                const int b = (int8_t)S.b8(a.pc + 1);
                if (b == 0 || ((a.yes >> (b & 31)) & 1)) {
                    a.pc += arg;
                    continue;
                }
                if (!((a.no >> (b & 31)) & 1)) {                  // not known: the other way too
                    At o = a;
                    o.pc += arg;
                    if ((b == 1 || b == 6) && a.var >= 0) {
                        const auto say = [&](At& x, bool eq) {
                            x.cmp[{x.var, x.val}] = eq;
                            x.yes = eq ? 0x2A : 0x40;
                            x.no = eq ? ~0x2A : 0x02;
                        };
                        say(o, b == 1);
                        say(a, b == 6);
                    }
                    todo.push_back(std::move(o));
                }
            } else if (op == 0x01) a.forks.insert(arg);
            else if (op == 0x14 || op == 0x26 || op == 0x52) {
                const int key = op == 0x52 ? 11000 + S.b8(a.pc + 1) : S.b8(a.pc + 1) * 1000 + S.b8(a.pc + 2);
                const auto it = a.flag.find(key);
                if (it != a.flag.end()) answer(a, it->second ? 0x02 : 0x40);
                else if (key / 1000 == 3) answer(a, 0x40);
                else {
                    At o = a;
                    o.flag[key] = true;
                    answer(o, 0x02);
                    o.pc += S.size(o.pc);
                    todo.push_back(std::move(o));
                    a.flag[key] = false;
                    answer(a, 0x40);
                }
            } else if (op == 0x25) a.flag[S.b8(a.pc + 1) * 1000 + S.b8(a.pc + 2)] = S.b8(a.pc + 3) != 0;
            else if (op == 0x22) { a.cat = S.b8(a.pc + 1); a.num = S.b8(a.pc + 2); }
            else if (op == 0x15 || op == 0x29) {
                a.var = a.cat << 16 | a.num << 8 | S.b8(a.pc + 2);
                a.val = (int)S.u32(a.pc + 4);
                a.yes = a.no = 0;
                for (auto it = a.cmp.lower_bound({a.var, INT_MIN}); it != a.cmp.end() && it->first.first == a.var; ++it) {
                    if (it->second) {                             // it is that number
                        a.yes = it->first.second == a.val ? 0x2A : it->first.second < a.val ? 0x70 : 0x4C;
                        a.no = ~a.yes;
                        break;
                    }
                    if (it->first.second == a.val) { a.yes = 0x40; a.no = 0x02; }
                }
            } else if (op == 0x49 || op == 0x5C) { a.yes = a.no = 0; a.var = -1; }   // the game's own state
            else if (op == 0x23 && S.b8(a.pc + 1) < 64) a.slot[S.b8(a.pc + 1)] = piece(a.pc);
            else if (op == 0x2F && S.b8(a.pc + 1) == 3) a.slot.erase(S.b8(a.pc + 2));
            const int sz = S.size(a.pc);
            if (!sz) break;
            a.pc += sz;
        }
    }
    // what a routine set off may put up: every CREATE it comes to, with what it calls, goes on as and sets off
    std::function<void(int, std::set<int>&, std::set<int>&)> puts = [&](int i, std::set<int>& met, std::set<int>& out) {
        if (i < 0 || i >= n || !met.insert(i).second) return;
        for (int64_t pc : dyn_flow(S, subpc[(size_t)i], (int64_t)S.s.size())) {
            const int op = S.b8(pc);
            if (op == 0x01 || op == 0x05 || op == 0x0F) puts(S.s16(pc + 2), met, out);
            else if (op == 0x23) out.insert(piece(pc));
        }
    };
    std::set<std::vector<uint8_t>> ways;
    for (const auto& [forks, on] : ends) {
        std::set<int> met, more;
        for (int f : forks) puts(f, met, more);
        for (const std::set<int>& o : on) {
            std::vector<uint8_t> w(4096, 0);
            for (int p : more) if (p < 4096) w[(size_t)p] = 2;
            for (int p : o) if (p < 4096) w[(size_t)p] = 1;
            ways.insert(std::move(w));
        }
    }
    for (std::vector<uint8_t> w : ways) {
        w.resize(d.start.size());
        d.start_ways.push_back(std::move(w));
    }
}
}  // namespace

// 26.12.2026 (S203): roombake.h
std::map<int, std::set<uint32_t>> room_start_goes(const FileContent& c, const RoomDyn& d) {
    constexpr int N = 16;                                         // the floor of a piece looked at in N x N points
    constexpr float kNear = 60.f;                                 // mm: what lies on it stands there too
    std::map<int, std::set<uint32_t>> out;
    if (!c.is_room || c.room_block < 0 || c.room_block >= (int)c.blocks.size()) return out;
    const RamBlock& b = c.blocks[(size_t)c.room_block];
    struct Box { bool made = false, ok = false; float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}; };
    std::vector<Box> box(d.start.size());
    auto box_of = [&](size_t i) -> const Box& {
        Box& q = box[i];
        if (q.made) return q;
        q.made = true;
        const RoomDyn::StartPiece& p = d.start[i];
        float M[9];
        piece_rot(p.at[3], p.at[4], p.at[5], M);
        auto corner = [&](size_t at) {
            if (at + 6 > b.data.size()) return;
            float v[3];
            for (int j = 0; j < 3; j++) v[j] = (float)(int16_t)(b.data[at + 2 * (size_t)j] | (b.data[at + 2 * (size_t)j + 1] << 8));
            for (int j = 0; j < 3; j++) {
                const float w = M[j * 3] * v[0] + M[j * 3 + 1] * v[1] + M[j * 3 + 2] * v[2] + (float)p.at[(size_t)j];
                q.lo[j] = std::min(q.lo[j], w);
                q.hi[j] = std::max(q.hi[j], w);
            }
            q.ok = true;
        };
        for (const MeshGroup& m : c.room.groups) {
            if (((b.dest + m.hdr) & 0x1FFFFFu) != p.gp) continue;
            for (size_t t = 0; t < m.nt; t++) for (size_t k = 0; k < 3; k++) corner((size_t)m.tri_off + 40 * t + 8 * k);
            for (size_t t = 0; t < m.nq; t++) for (size_t k = 0; k < 4; k++) corner((size_t)m.quad_off + 52 * t + 8 * k);
            break;
        }
        return q;
    };
    for (size_t i = 0; i < d.start.size(); i++) {
        bool some = false, none = false;
        for (const auto& w : d.start_ways) { some = some || w[i] == 1; none = none || !w[i]; }
        if (!some || !none) continue;
        const Box& q = box_of(i);
        if (!q.ok) continue;
        std::vector<char> other(d.start.size(), 1);               // a piece of another version: never there together with it
        for (const auto& w : d.start_ways)
            if (w[i] == 1)
                for (size_t j = 0; j < other.size(); j++) other[j] = other[j] && w[j] != 1;
        for (const auto& w : d.start_ways) {
            if (w[i]) continue;
            int got = 0;
            for (int s = 0; s < N * N; s++) {
                const float x = q.lo[0] + (q.hi[0] - q.lo[0]) * ((float)(s % N) + 0.5f) / N, z = q.lo[2] + (q.hi[2] - q.lo[2]) * ((float)(s / N) + 0.5f) / N;
                for (size_t j = 0; j < other.size(); j++) {
                    if (!w[j] || !other[j]) continue;
                    const Box& o = box_of(j);
                    if (o.ok && x >= o.lo[0] - kNear && x <= o.hi[0] + kNear && z >= o.lo[2] - kNear && z <= o.hi[2] + kNear && q.lo[1] <= o.hi[1] + kNear &&
                        q.hi[1] >= o.lo[1] - kNear) {
                        got++;
                        break;
                    }
                }
            }
            if (got * 2 >= N * N) continue;
            out[d.start[i].slot].insert(d.start[i].gp);
            break;
        }
    }
    return out;
}

bool room_dyn_inputs(const Bytes& blk, const RoomInfo& r, Bytes& sec, std::vector<int>& cam_subs) {
    sec.clear();
    cam_subs.clear();
    if (!r.ok || !r.script_size || (size_t)r.script_off + r.script_size > blk.size()) return false;
    sec.assign(blk.begin() + r.script_off, blk.begin() + r.script_off + r.script_size);
    for (const CameraRec& c : r.cameras) cam_subs.push_back(c.raw[2]);
    return true;
}

RoomDyn room_dyn(const Bytes& sec, const std::vector<int>& cam_roots, int stage) {
    RoomDyn d;
    const DynSec S(sec);
    const uint32_t n = S.u32(0) / 4;
    if (sec.size() < 8 || n == 0 || n > 4096 || (size_t)n * 4 > sec.size()) {
        d.err = "no script";
        return d;
    }
    std::vector<int64_t> subpc(n);
    for (uint32_t i = 0; i < n; i++) subpc[i] = S.u32(4 * i);
    auto sub_end = [&](uint32_t i) {
        int64_t e = (int64_t)sec.size();
        for (int64_t q : subpc)
            if (q > subpc[i] && q < e) e = q;
        return e;
    };
    // the shot routines: the cameras' own and what they call or fork; then the observer tasks that read the camera
    std::vector<char> camsub(n, 0);
    std::function<int(int, int, int)> walk = [&](int idx, int mode, int depth) -> int {
        if (idx < 0 || idx >= (int)n || depth > 8) return 0;
        if (mode == 0) {
            if (camsub[idx]) return 0;
            camsub[idx] = 1;
        }
        int64_t pc = subpc[idx];
        const int64_t end = sub_end((uint32_t)idx);
        int camsel = 0, res = 0, steps = 0;
        while (pc + 4 <= end && steps < 8000) {
            steps++;
            const int op = S.b8(pc);
            if (op == 0x0F || op == 0x01 || op == 0x05) {
                if (mode == 0) walk(S.s16(pc + 2), 0, depth + 1);
                pc += 4;
                continue;
            }
            if (op == 0x22) { camsel = S.b8(pc + 1) == 5; pc += 4; continue; }
            if (op == 0x29) {
                if (mode == 1 && camsel) res = 1;
                pc += 8;
                continue;
            }
            const int sz = S.size(pc);
            if (!sz) break;
            pc += sz;
        }
        return res;
    };
    for (int c : cam_roots)
        if (c) walk(c, 0, 0);
    for (uint32_t i = 1; i < n; i++)
        if (!camsub[i] && walk((int)i, 1, 0)) walk((int)i, 0, 0);
    camsub[0] = 0;
    // init: routine 0 and what it CALLs / RESTARTs
    std::vector<char> init(n, 0);
    init[0] = 1;
    for (int it = 0; it < 4; it++)
        for (uint32_t i = 0; i < n; i++) {
            if (!init[i]) continue;
            int64_t pc = subpc[i];
            const int64_t end = sub_end(i);
            int st = 0;
            while (pc + 4 <= end && st < 8000) {
                st++;
                if (S.b8(pc) == 0x0F || S.b8(pc) == 0x05) {
                    const int a = S.s16(pc + 2);
                    if (a > 0 && a < (int)n) init[a] = 1;
                }
                const int sz = S.size(pc);
                if (!sz) break;
                pc += sz;
            }
        }
    auto ops = [&](uint32_t i) {   // a linear scan of routine i
        std::vector<DynOp> out;
        int64_t pc = subpc[i];
        const int64_t end = sub_end(i);
        int st = 0;
        while (pc + 4 <= end && st < 8000) {
            st++;
            const int op = S.b8(pc);
            if (op == 0x23 && pc + 32 <= end) out.push_back({pc, 'C', S.b8(pc + 1), S.u32(pc + 8) & 0x1FFFFFu});
            else if (op == 0x2F && S.b8(pc + 1) == 3) out.push_back({pc, 'D', S.b8(pc + 2), 0});
            else if (op == 0x48 && S.b8(pc + 1) == 3) out.push_back({pc, 'S', S.b8(pc + 2), (uint32_t)S.b8(pc + 3)});
            const int sz = S.size(pc);
            if (!sz) break;
            pc += sz;
        }
        return out;
    };
    // the start states: init played for each answer of its flag tests
    std::function<void(int, int, uint32_t, DynSt&)> play = [&](int idx, int depth, uint32_t mask, DynSt& st) {
        if (depth > 6 || idx < 0 || idx >= (int)n) return;
        int64_t pc = subpc[idx];
        int cond = 0;
        while (pc >= 0 && pc + 4 <= (int64_t)sec.size() && st.steps < 6000) {
            st.steps++;
            const int op = S.b8(pc), arg = S.s16(pc + 2);
            if (op == 0x04 || op == 0x10) return;
            if (op == 0x0F) { play(arg, depth + 1, mask, st); pc += 4; continue; }
            if (op == 0x01) { pc += 4; continue; }
            if (op == 0x05) { play(arg, depth + 1, mask, st); return; }
            if (op == 0x0C) { pc += arg; continue; }
            if (op == 0x26) {
                cond = st.nf < 31 && ((mask >> st.nf) & 1) ? 2 : 64;
                st.nf++;
                pc += 4;
                continue;
            }
            if (op == 0x0E) {
                const int k = (int8_t)S.b8(pc + 1);
                pc += k == 0 || (k > 0 && k < 31 && ((cond >> k) & 1)) ? arg : 4;
                continue;
            }
            if (op == 0x23) {
                const int sl = S.b8(pc + 1);
                if (sl < 64) { st.g[sl] = S.u32(pc + 8) & 0x1FFFFFu; st.v[sl] = 1; }
                pc += 32;
                continue;
            }
            if (op == 0x2F) {
                const int sl = S.b8(pc + 2);
                if (S.b8(pc + 1) == 3 && sl < 64) { st.g[sl] = 0; st.v[sl] = 0; }
                pc += 4;
                continue;
            }
            if (op == 0x48) {
                const int sl = S.b8(pc + 2);
                if (S.b8(pc + 1) == 3 && sl < 64) st.v[sl] = S.b8(pc + 3) ? 1 : 0;
                pc += 4;
                continue;
            }
            const int sz = S.size(pc);
            if (!sz) return;
            pc += sz;
        }
    };
    std::vector<DynSt> states;
    int nmax = 0;
    uint32_t lim = 1, mask = 0;
    while (mask < lim && mask < 64) {
        DynSt st;
        memset(&st, 0, sizeof st);
        play(0, 0, mask, st);
        if (st.nf > nmax) {
            nmax = st.nf;
            lim = 1u << std::min(nmax, 6);
        }
        if (!(st.nf < 31 && (mask >> st.nf) != 0)) {
            bool dup = false;
            for (const DynSt& t : states)
                if (!memcmp(t.g, st.g, sizeof st.g) && !memcmp(t.v, st.v, sizeof st.v)) { dup = true; break; }
            if (!dup) states.push_back(st);
        }
        mask++;
    }
    std::map<uint32_t, std::set<char>> why;
    auto add = [&](uint32_t g, char w, int by) {
        if (!g) return;
        why[g].insert(w);
        if (by >= 0) d.by[g].insert(by);
    };
    for (const DynSt& s : states)
        for (int sl = 0; sl < 64; sl++) {
            const uint32_t G = s.g[sl];
            if (!G) continue;
            d.slots[G].insert(sl);
            if (!s.v[sl]) continue;
            bool all = true;
            for (const DynSt& t : states) {
                bool any = false;
                for (int q = 0; q < 64 && !any; q++) any = t.g[q] == G && t.v[q];
                if (!any) { all = false; break; }
            }
            if (!all) add(G, 'a', -1);
        }
    std::map<int, std::set<char>> swhy;   // a slot's own letters
    auto sadd = [&](int sl, char w) {
        if (sl >= 0 && sl < 64) swhy[sl].insert(w);
    };
    for (int sl = 0; sl < 64; sl++) {   // what the slot shows at entry (a group or nothing) differs between the states
        std::set<uint32_t> at;
        for (const DynSt& s : states) at.insert(s.g[sl] && s.v[sl] ? s.g[sl] : 0u);
        if (at.size() > 1) sadd(sl, 'a');
    }
    std::map<int, std::set<uint32_t>> ev_create;
    std::set<int> shot_hide, shot_show, ev_show;
    for (uint32_t i = 0; i < n; i++) {
        const char kind = i == 0 || init[i] ? 'i' : camsub[i] ? 's' : 'e';
        // counted as dynscan counts them: a routine both init and a shot's is in both counts (ST612 sub 17)
        if (init[i]) { d.n_init++; d.inits.insert((int)i); }
        if (i > 0 && camsub[i]) { d.n_shot++; d.shots.insert((int)i); }
        if (i > 0 && !camsub[i] && !init[i]) d.n_event++;
        for (const DynOp& o : ops(i)) {
            if (o.k == 'S' && o.slot < 64) {
                if (kind == 's') (o.v ? shot_show : shot_hide).insert(o.slot);
                else if (kind == 'e' && o.v) ev_show.insert(o.slot);
            }
            if (kind == 's' && o.k == 'S') d.cam_toggle.insert(o.slot);
            if (kind != 'e') continue;
            if (o.k == 'S') d.ev_toggle[o.slot].insert((int)i);
            if (o.k == 'C') {
                add(o.v, 'b', (int)i);
                ev_create[o.slot].insert(o.v);
                if (o.v) d.slots[o.v].insert(o.slot);
                sadd(o.slot, 'b');
            }
            if ((o.k == 'C' || o.k == 'D') && o.slot < 64) {
                bool had = false;
                for (const DynSt& s : states) {
                    add(s.g[o.slot], 'c', (int)i);
                    had = had || s.g[o.slot] != 0;
                }
                if (had || o.k == 'D') sadd(o.slot, 'c');
            }
        }
    }
    for (const auto& [sl, who] : d.ev_toggle) {
        if (d.cam_toggle.count(sl) || sl >= 64) continue;
        sadd(sl, 'e');
        for (const DynSt& s : states)
            for (int w : who) add(s.g[sl], 'e', w);
        auto it = ev_create.find(sl);
        if (it != ev_create.end())
            for (uint32_t g : it->second)
                for (int w : who) add(g, 'e', w);
    }
    // the narrow rule (the game's): the story changes the piece's visibility for good, on a slot no shot routine toggles
    for (uint32_t i = 1; i < n; i++) {
        if (init[i] || camsub[i]) continue;
        const std::vector<DynOp> o = ops(i);
        std::map<int, std::vector<uint32_t>> seq;
        for (const DynOp& x : o)
            if (x.k == 'S' && x.slot < 64 && !d.cam_toggle.count(x.slot)) seq[x.slot].push_back(x.v);
        for (const auto& [sl, vs] : seq)
            for (const DynSt& s : states) {
                const uint32_t G = s.g[sl];
                if (G && s.v[sl]) {
                    if (vs.back() == 0) {
                        add(G, 'H', (int)i);
                        sadd(sl, 'H');
                    }
                } else if (std::any_of(vs.begin(), vs.end(), [](uint32_t v) { return v != 0; })) {
                    if (G) add(G, 'S', (int)i);
                    auto it = ev_create.find(sl);
                    if (it != ev_create.end())
                        for (uint32_t g : it->second) add(g, 'S', (int)i);
                    if (G || it != ev_create.end()) sadd(sl, 'S');
                }
            }
        std::map<int, uint32_t> made;
        for (const DynOp& x : o) {
            if (x.k == 'C') made[x.slot] = x.v;
            else if (x.k == 'S' && x.v == 0 && made.count(x.slot) && !d.cam_toggle.count(x.slot)) {
                add(made[x.slot], 'P', (int)i);
                sadd(x.slot, 'P');
            }
        }
    }
    // the studio's own: a slot a shot routine hides, no shot routine and no event shows, and either the routines of every camera
    // hide it (whichever camera the room shows first) or it is hidden or empty at the start in every state - its groups are
    // never seen in the game. A camera with no routine of its own, or one whose routines leave the slot alone, shows the slot
    // as the start left it
    std::vector<std::set<int>> hides_of(n);   // routine -> the slots it hides (SHOW 3 slot 0)
    for (uint32_t i = 0; i < n; i++)
        for (const DynOp& o : ops(i))
            if (o.k == 'S' && o.v == 0 && o.slot < 64) hides_of[i].insert(o.slot);
    std::vector<std::set<int>> cam_hides;     // per camera: the slots its routine and what that calls or forks hide
    for (int root : cam_roots) {
        std::set<int> hs;
        std::vector<char> seen(n, 0);
        std::vector<int> todo;
        if (root > 0 && root < (int)n) todo.push_back(root);
        while (!todo.empty()) {
            const int idx = todo.back();
            todo.pop_back();
            if (seen[idx]) continue;
            seen[idx] = 1;
            hs.insert(hides_of[idx].begin(), hides_of[idx].end());
            int64_t pc = subpc[idx];
            const int64_t end = sub_end((uint32_t)idx);
            int steps = 0;
            while (pc + 4 <= end && steps < 8000) {   // as walk reads a routine
                steps++;
                const int op = S.b8(pc);
                if (op == 0x0F || op == 0x01 || op == 0x05) {
                    const int a = S.s16(pc + 2);
                    if (a > 0 && a < (int)n && !seen[a]) todo.push_back(a);
                    pc += 4;
                    continue;
                }
                if (op == 0x22) { pc += 4; continue; }
                if (op == 0x29) { pc += 8; continue; }
                const int sz = S.size(pc);
                if (!sz) break;
                pc += sz;
            }
        }
        cam_hides.push_back(hs);
    }
    for (int sl : shot_hide) {
        if (shot_show.count(sl) || ev_show.count(sl)) continue;
        bool start_seen = false;
        for (const DynSt& s : states) start_seen = start_seen || (s.g[sl] && s.v[sl]);
        bool hidden = !start_seen;
        if (start_seen && !cam_hides.empty()) {
            hidden = true;
            for (const std::set<int>& hs : cam_hides) hidden = hidden && hs.count(sl) > 0;
        }
        if (!hidden) continue;
        std::set<uint32_t> gs;
        for (const DynSt& s : states)
            if (s.g[sl]) gs.insert(s.g[sl]);
        auto it = ev_create.find(sl);
        if (it != ev_create.end())
            for (uint32_t g : it->second)
                if (g) gs.insert(g);
        if (gs.empty()) continue;
        d.never[sl] = gs;
        for (uint32_t g : gs) d.never_of[g].insert(sl);
    }
    // 26.12.2026 (S200): what the script moves or turns while she is in the room
    std::vector<int64_t> subend(n);
    for (uint32_t i = 0; i < n; i++) subend[i] = sub_end(i);
    dyn_moved(S, subpc, subend, init, camsub, cam_roots, stage, d.moved);
    dyn_start(S, subpc, d);   // (S203)
    for (const auto& [sl, gs] : d.moved)
        for (const auto& [g, who] : gs) {
            sadd(sl, 'm');
            add(g, 'm', -1);
            for (int w : who) add(g, 'm', w);
        }
    for (const auto& [g, w] : why) d.why[g] = std::string(w.begin(), w.end());   // a std::set<char>: upper case first, as Python sorts
    for (const auto& [sl, w] : swhy) d.slot_why[sl] = std::string(w.begin(), w.end());
    d.subs = (int)n;
    d.states = (int)states.size();
    d.flag_tests = nmax;
    d.ok = true;
    return d;
}

// ---- 03.12.2026 (S102): roombake.h RoomShotSeen - the game's walks of the room build (pt_renderer.c rb_run, rb_islot_take,
// rb_init_swap_apply, the room state's rbc_* and rsv_note), command by command
namespace {
struct ShotWalk {
    const DynSec S;
    const std::map<int, bool>& flags;
    RoomShotSeen& out;
    uint32_t n = 0;
    std::set<int64_t> seen;                     // rb_seen: each command once a walk (the game keeps 4096 of them)
    bool rbc = false;                           // the room state's walk (rbc_*); else the build's (rb_put)
    bool track = false, straight = false;       // the build's walk of the start and its straight part
    uint32_t any[64] = {}, islot[64] = {};
    uint8_t vis[64] = {};
    std::vector<uint32_t> built, drops, keep;   // rb_put's set; taken out of a slot by the straight part; made by a fork of it
    ShotWalk(const Bytes& b, const std::map<int, bool>& f, RoomShotSeen& o) : S(b), flags(f), out(o) {}
    bool flag(int bank, int bit) {
        const int key = bank * 1000 + bit;
        auto it = flags.find(key);
        const bool v = it != flags.end() && it->second;
        bool had = false;
        for (const auto& a : out.asked) had = had || a.first == key;
        if (!had) out.asked.push_back({key, v});
        return v;
    }
    bool seen_pc(int64_t pc) {
        if (seen.count(pc)) return true;
        if (seen.size() < 4096) seen.insert(pc);
        return false;
    }
    static void add(std::vector<uint32_t>& v, uint32_t g) {
        if (std::find(v.begin(), v.end(), g) == v.end()) v.push_back(g);
    }
    void take(int slot) {   // rb_islot_take
        if (slot < 0 || slot >= 64) return;
        const uint32_t old = islot[slot];
        islot[slot] = 0;
        if (old) add(drops, old);
    }
    void run(int idx, int depth) {
        if (depth > 8 || idx < 0 || (uint32_t)idx >= n) return;
        const int64_t end = (int64_t)S.s.size();
        int64_t pc = S.u32(4 * (int64_t)idx);
        int cond = 0, steps = 0;
        while (pc >= 0 && pc + 4 <= end && steps++ < 8000) {
            if (seen_pc(pc)) return;
            const int op = S.b8(pc);
            if (op == 0x04 || op == 0x10) return;
            if (op == 0x0F || op == 0x01) {   // CALL, FORK
                const bool sv = straight;
                if (op == 0x01) straight = false;
                run(S.s16(pc + 2), depth + 1);
                if (op == 0x01) straight = sv;
                pc += 4;
                continue;
            }
            if (op == 0x05) {   // RESTART: the rest is not the straight part
                straight = false;
                run(S.s16(pc + 2), depth + 1);
                return;
            }
            if (op == 0x18) straight = false;   // WAITFLAG
            if (op == 0x0C) {
                pc += S.s16(pc + 2);
                continue;
            }
            if (op == 0x26) {
                cond = flag(S.b8(pc + 1), S.b8(pc + 2)) ? 2 : 64;
                pc += 4;
                continue;
            }
            if (op == 0x0E) {
                const int b = (int)(int8_t)S.b8(pc + 1);
                if (b == 0 || ((cond >> (b & 31)) & 1)) pc += S.s16(pc + 2);
                else pc += 4;
                continue;
            }
            if (op == 0x23) {
                if (pc + 32 > end) return;
                const int sl = S.b8(pc + 1);
                const uint32_t gp = S.u32(pc + 8) & 0x1FFFFFFFu;
                const bool bare = !S.u32(pc + 12) && !S.u32(pc + 16) && !S.u32(pc + 20) && gp >= 0x100000u && gp + 12 < 0x200000u;
                if (rbc) {
                    if (sl < 64) {
                        vis[sl] = 1;
                        any[sl] = gp & 0x1FFFFFu;
                    }
                } else if (bare) {
                    if (track && sl < 64) {
                        if (straight) {
                            if (islot[sl] != gp) take(sl);
                            islot[sl] = gp;
                        } else add(keep, gp);
                    }
                    add(built, gp);
                } else if (track && straight && sl < 64) take(sl);
                pc += 32;
                continue;
            }
            if (op == 0x2F) {
                const int sl = S.b8(pc + 2);
                if (S.b8(pc + 1) == 3) {
                    if (rbc && sl < 64) {
                        any[sl] = 0;
                        vis[sl] = 0;
                    }
                    if (track && straight) take(sl);
                }
                pc += 4;
                continue;
            }
            if (op == 0x5A) {
                pc += 4 + 8 * S.b8(pc + 3);
                continue;
            }
            if (op == 0x28) {
                if (S.b8(pc + 2) >= 12) return;   // the handler holds the task there
                pc += S.size(pc);
                continue;
            }
            if (op == 0x3C) {
                pc += 8;
                continue;
            }
            if (op == 0x48) {
                const int sl = S.b8(pc + 2);
                if (rbc && S.b8(pc + 1) == 3 && sl < 64) vis[sl] = S.b8(pc + 3) ? 1 : 0;
                pc += 4;
                continue;
            }
            const int sz = kDynOpSize[op & 127];
            if (!sz) return;
            pc += sz;
        }
    }
    void state(int root) {   // the room state of one camera record: the start, then its routine
        std::fill(std::begin(any), std::end(any), 0u);
        std::fill(std::begin(vis), std::end(vis), (uint8_t)0);
        seen.clear();
        run(0, 0);
        if (root) {
            seen.clear();
            run(root, 0);
        }
        seen.clear();
        for (int sl = 0; sl < 64; sl++) {
            if (!any[sl]) continue;
            out.slot_any.insert({sl, any[sl]});
            if (vis[sl]) out.slot_gp.insert({sl, any[sl]});
            if (root && any[sl] >= 0x100000u) {   // rsv_note
                out.noted.insert(any[sl]);
                if (vis[sl]) out.shown.insert(any[sl]);
            }
        }
    }
};
}  // namespace

RoomShotSeen room_shot_seen(const Bytes& sec, const std::vector<int>& cam_roots, const std::map<int, bool>& flags) {
    RoomShotSeen o;
    const uint32_t n = sec.size() >= 8 ? le32(&sec[0]) / 4 : 0;
    if (n == 0 || n > 4096 || (size_t)n * 4 > sec.size()) return o;
    ShotWalk W(sec, flags, o);
    W.n = n;
    // the build: the start, its straight part followed (rb_init_swap_apply after it), then every camera's routine - one walk
    W.track = W.straight = true;
    W.run(0, 0);
    W.track = W.straight = false;
    for (uint32_t g : W.drops) {
        bool held = std::find(W.keep.begin(), W.keep.end(), g) != W.keep.end();
        for (int k = 0; k < 64 && !held; k++) held = W.islot[k] == g;
        if (!held) W.built.erase(std::remove(W.built.begin(), W.built.end(), g), W.built.end());
    }
    for (int r : cam_roots)
        if (r) W.run(r, 0);
    for (uint32_t g : W.built) o.made.insert(g & 0x1FFFFFu);
    // the room state: each camera record with a routine (the first 64), its own walks; none - the start alone
    W.rbc = true;
    for (size_t c = 0; c < cam_roots.size() && c < 64; c++)
        if (cam_roots[c]) {
            o.routines = true;
            W.state(cam_roots[c]);
        }
    if (!o.routines) W.state(0);
    o.ok = true;
    return o;
}

bool room_shot_same(const RoomShotSeen& s, const std::map<int, bool>& flags) {
    for (const auto& [key, v] : s.asked) {
        auto it = flags.find(key);
        if ((it != flags.end() && it->second) != v) return false;
    }
    return true;
}

uint64_t room_shot_sig(const RoomShotSeen& s) {
    uint64_t h = 1469598103934665603ull;
    for (const auto& [key, v] : s.asked) h = (h ^ ((uint64_t)(uint32_t)key * 2u + (v ? 1u : 0u))) * 1099511628211ull;
    return h | 1u;
}

bool room_shot_built(const RoomShotSeen& s, uint32_t gp) {
    gp &= 0x1FFFFFu;
    return s.ok && s.made.count(gp) && (s.shown.count(gp) || !s.noted.count(gp));
}

bool room_shot_whole(const RoomShotSeen& s, int k, uint32_t gp) {
    gp &= 0x1FFFFFu;
    if (!s.ok || !s.slot_gp.count({k, gp})) return false;
    for (auto it = s.slot_any.lower_bound({k, 0u}); it != s.slot_any.end() && it->first == k; ++it)
        if (it->second != gp) return false;   // another shot leaves another group there: the game takes no place of it
    return true;
}

std::string room_dyn_narrow(const RoomDyn& d) {
    std::string s;
    for (const auto& [g, w] : d.why) {
        std::string k;
        for (char c : w)
            if (c == 'H' || c == 'S' || c == 'P') k += c;
        if (!k.empty()) s += (s.empty() ? "" : " ") + hex_up(g, 6) + ":" + k;
    }
    return s;
}

bool room_dyn_never(const RoomDyn& d, uint32_t gp) {
    auto nv = d.never_of.find(gp);
    if (nv == d.never_of.end()) return false;
    auto sl = d.slots.find(gp);
    if (sl != d.slots.end())
        for (int x : sl->second)
            if (!nv->second.count(x)) return false;   // it stands in a slot the game shows too
    return true;
}

static std::string dyn_label_of(const std::string& w) {   // letters -> the short label
    auto has = [&](char c) { return w.find(c) != std::string::npos; };
    if (has('P')) return "prop";
    if (has('H')) return "hides";
    if (has('S')) return "shows";
    if (has('b') || has('c')) return "swap";
    if (has('m')) return "moves";   // (S200)
    if (has('a')) return "flags";
    return "story";
}

std::string room_dyn_label(const RoomDyn& d, uint32_t gp) {
    if (room_dyn_never(d, gp)) return "never";
    auto it = d.why.find(gp);
    if (it == d.why.end()) return std::string();
    return dyn_label_of(it->second);
}

std::string room_dyn_slot_label(const RoomDyn& d, int slot) {
    if (d.never.count(slot)) return "never";
    auto it = d.slot_why.find(slot);
    if (it == d.slot_why.end()) return std::string();
    return dyn_label_of(it->second);
}

std::string room_dyn_slot_words(const RoomDyn& d, int slot) {
    std::string s;
    auto line = [&](const std::string& t) { s += (s.empty() ? "" : "\n") + t; };
    const std::string n = std::to_string(slot);
    if (d.never.count(slot))
        line("Never seen in the game: no shot and no event shows slot " + n + ", the cameras' routines hide it or it is hidden from "
             "the start. To show it, the routines of the shots that hide it are to show it (SHOW 3 " + n + " = 1, not = 0)");
    auto it = d.slot_why.find(slot);
    const std::string w = it != d.slot_why.end() ? it->second : std::string();
    auto has = [&](char c) { return w.find(c) != std::string::npos; };
    if (has('H')) line("H - an event hides slot " + n + " for good (it is seen at the start)");
    if (has('S')) line("S - an event shows slot " + n + " later (hidden or empty at the start)");
    if (has('P')) line("P - a prop of a scene: an event puts a piece in slot " + n + ", then hides it");
    if (has('b')) line("b - an event puts a piece in slot " + n);
    if (has('c')) line("c - an event takes slot " + n + ": removes its piece or puts another one there (a swap)");
    if (has('m')) line("m - the script moves or turns the piece of slot " + n + " while she is in the room");
    if (has('e')) line("e - an event shows or hides slot " + n + ", no shot does");
    if (has('a'))
        line("a - a version of the room: what slot " + n + " shows at entry differs between story states (its CREATE is in a branch "
             "of a flag test of the script, or a flag test hides it)");
    if (has('H') || has('S') || has('P')) line("The game leaves it to the story, as 1.07 did: a bake that draws it always does not hold it");
    return s;
}

std::string room_dyn_words(const RoomDyn& d, uint32_t gp) {
    std::string s;
    auto line = [&](const std::string& t) { s += (s.empty() ? "" : "\n") + t; };
    auto it = d.why.find(gp);
    const std::string w = it != d.why.end() ? it->second : std::string();
    auto has = [&](char c) { return w.find(c) != std::string::npos; };
    if (has('H')) line("H - an event hides it for good (it is seen at the start)");
    if (has('S')) line("S - an event shows it later (hidden or not there at the start)");
    if (has('P')) line("P - a prop of a scene: an event puts it in, then hides it");
    if (has('b')) line("b - an event puts it in its slot");
    if (has('c')) line("c - an event takes its slot: removes it or puts another piece there (a swap)");
    if (has('m')) line("m - the script moves or turns it while she is in the room");
    if (has('e')) line("e - an event shows or hides its slot, no shot does");
    if (has('a')) line("a - a version of the room: seen in some story states at entry, not in all");
    auto nv = d.never_of.find(gp);
    if (nv != d.never_of.end()) {
        std::string sl;
        for (int x : nv->second) sl += (sl.empty() ? "" : ", ") + std::to_string(x);
        line(std::string(room_dyn_never(d, gp) ? "Never seen in the game" : "Not seen in slot " + sl + " (seen in its other slots)") +
             ": no shot or event shows slot " + sl + ", the cameras' routines hide it or it is hidden from the start");
    }
    auto sl = d.slots.find(gp);
    if (sl != d.slots.end() && !sl->second.empty()) {
        std::string t;
        for (int x : sl->second) t += (t.empty() ? "" : ", ") + std::to_string(x);
        line("Slot " + t + " of the script");
    }
    auto b = d.by.find(gp);
    if (b != d.by.end() && !b->second.empty()) {
        std::string t;
        for (int x : b->second) t += (t.empty() ? "" : ", ") + strfmt("%02d", x);
        line("By sub " + t);
    }
    return s;
}

// 29.11.2026 (S91, ST504; the player: "this room... with spoilt textures... it is unclear whether it is that room or not. It must
// be checked, so that the studio shows just the room it should"): roombake.h. The game's md_body_at_origin: the group's polygons
// around the room's origin, of a group laid out as the room block's - its triangles right after its header, its quads right
// after them (the game reads no other: ta == H + 12, qa == ta + 40 nt)
static bool body_at_origin(const Bytes& d, const BakeGroup& g) {
    if (g.nt + g.nq <= 0 || g.nt > 8000 || g.nq > 8000) return false;
    if (g.tri_off != g.hdr + 12u || g.quad_off != g.tri_off + 40u * (uint32_t)g.nt) return false;
    int x0 = 32767, x1 = -32768, z0 = 32767, z1 = -32768;
    for (int i = 0; i < g.nt + g.nq; i++) {
        const size_t p = i < g.nt ? g.tri_off + 40u * (size_t)i : g.quad_off + 52u * (size_t)(i - g.nt);
        for (int n = 0, nv = i < g.nt ? 3 : 4; n < nv; n++) {   // a vertex: x, y, z, w of 2 bytes
            const size_t o = p + 8u * (size_t)n;
            if (o + 6 > d.size()) return false;
            const int x = (int16_t)(d[o] | (d[o + 1] << 8)), z = (int16_t)(d[o + 4] | (d[o + 5] << 8));
            x0 = std::min(x0, x);
            x1 = std::max(x1, x);
            z0 = std::min(z0, z);
            z1 = std::max(z1, z);
        }
    }
    const int gx = x0 > 0 ? x0 : (x1 < 0 ? -x1 : 0), gz = z0 > 0 ? z0 : (z1 < 0 ? -z1 : 0);
    return gx <= 500 && gz <= 500 && x1 - x0 <= 4000 && z1 - z0 <= 4000;
}

std::map<uint32_t, int> room_body_out(const FileContent& c, const std::vector<BakeGroup>& groups, const std::set<int>& unnamed,
                                      const json& bake) {
    std::map<uint32_t, int> out;
    if (!c.is_room || c.room_block < 0 || c.room_block >= (int)c.blocks.size() || unnamed.empty()) return out;
    auto str = [](const json& o, const char* k) {
        return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
    };
    std::set<uint32_t> always, force, never;   // the bake's own pieces (a scene's do not make the room's body)
    if (bake.is_object() && bake.contains("pieces") && bake["pieces"].is_array())
        for (const json& p : bake["pieces"]) {
            uint32_t gp = 0;
            if (!hex_parse(str(p, "gp"), gp)) continue;
            gp &= 0x1FFFFFu;
            const std::string s = str(p, "show");
            if (s == "never") never.insert(gp);
            else if (s == "always") always.insert(gp);
            else if (s == "force") {   // the game: Always too
                always.insert(gp);
                force.insert(gp);
            }
        }
    // a mark of the player's on it (no "from": not a rule's or the calculation's decision) - as the game counts them: of any kind,
    // on any polygon of it or on the whole group, whatever its "t" (its group's "gp" is enough)
    std::set<uint32_t> own;
    if (bake.is_object() && bake.contains("marks") && bake["marks"].is_array())
        for (const json& mk : bake["marks"]) {
            uint32_t gp = 0;
            if (str(mk, "from").empty() && hex_parse(str(mk, "gp"), gp)) own.insert(gp & 0x1FFFFFu);
        }
    const Bytes& d = c.blocks[(size_t)c.room_block].data;
    for (int gi : unnamed) {
        if (gi < 0 || gi >= (int)groups.size()) continue;
        const BakeGroup& g = groups[(size_t)gi];
        const uint32_t gp = g.gp & 0x1FFFFFu;
        if (never.count(gp)) continue;   // its piece's Hide: its own why
        // a model the game places itself first: Show does not draw such a one at the room's zero either, so its why must not say
        // it would. What is drawn is the game's in any order (it asks the bake first)
        if (g.nt + g.nq < 3 || body_at_origin(d, g)) out[gp] = 2;
        else if (!always.count(gp)) out[gp] = 1;   // the bake does not keep it: the game's body does not take it
        else if (!force.count(gp) && !own.count(gp)) out[gp] = 1;   // he never set it up
    }
    return out;
}

}  // namespace dc
