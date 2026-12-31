// The merge of mod packages by records (08.11.2026, STUDIO_REVIEW_1101 3.7, item 24) - see pack_merge.h.
// Each layer's edits of a room are the files the room editors write (rooms\<ROOM>\texts.json, enemies.json, items.json,
// cameras.json, collision.json, footsteps.json, script.txt): full lists over the game's. A record of the game's (an enemy or an
// item by its place in the script, a text, a camera, a row of the collision, a zone of steps) that a layer has otherwise is
// its change; new enemies and items (no place) are added; the script goes by its lines with @places: a changed or removed
// line is the layer's change, its new lines go after the line with a place before them (#labels of a later layer move on
// when an earlier one has the same). The same record changed by two layers otherwise: the later one's (a clash, shown).
#include "pack_merge.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>

#include "packs.h"
#include "script.h"
#include "script_edit.h"

namespace dc {

namespace {

const char* const kTag = "merge";   // mod.json "generated" of the merged package

struct Layer {
    std::string dir, name;
    fs::path root;
};

bool load_doc(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return false;
    }
    return true;
}

std::string pack_name(const fs::path& root, const std::string& dir) {
    json j;
    if (load_doc(root / "mod.json", j) && j.is_object()) return j.value("name", dir);
    return dir;
}

// the layers that are on, in the game's order; the merged package is not one
std::vector<Layer> layers_on(const fs::path& mods) {
    std::vector<Layer> out;
    out.push_back({"", "mods", mods});
    for (auto& po : pack_order(mods)) {
        if (!po.second || is_merged_pack(po.first)) continue;
        const fs::path r = mods / u8path(po.first);
        out.push_back({po.first, pack_name(r, po.first), r});
    }
    return out;
}

std::string sha1_of(const fs::path& p) {
    Bytes b;
    if (!read_file(p, b)) return "";
    return sha1_hex(b.data(), b.size());
}

const char* const kEditFiles[] = {"texts.json", "enemies.json", "items.json", "cameras.json", "collision.json", "footsteps.json",
                                  "triggers.json", "script.txt", "script.json", "doors.json", "zones.json", "lights.json",
                                  "polygon_uv.json"};

bool has_edits(const fs::path& pd) {
    std::error_code ec;
    for (const char* n : kEditFiles)
        if (fs::is_regular_file(pd / n, ec)) return true;
    return false;
}

// what a layer's room is made of: its file and its edits (a changed edit not built yet counts too)
std::string layer_stamp(const fs::path& root, const std::string& stem) {
    std::string s = sha1_of(root / "rooms" / u8path(stem + ".DAT"));
    const fs::path pd = root / "rooms" / u8path(stem);
    for (const char* n : kEditFiles) {
        const std::string h = sha1_of(pd / n);
        if (!h.empty()) s += std::string(" ") + n + "=" + h;
    }
    return sha1_hex(s.data(), s.size());
}

// ---------------------------------------------------------------- records of one kind
// the game's records of the room, as the room editors write them
struct Base {
    std::vector<std::string> texts;
    json enemies = json::array(), items = json::array(), cameras = json::array(), rows = json::array(), zones = json::array();
    std::string script;
    bool script_ok = false;
};

json zone_json(const uint8_t* p) {   // a zone of footsteps.json as the collision editor writes it (coll_save)
    json q = json::array();
    for (int k = 0; k < 4; k++) q.push_back({s16(p + k * 4), s16(p + k * 4 + 2)});
    return {{"zone", q}, {"floor", p[16]}, {"material", p[17]}};
}

Base base_of(const FileContent& c) {
    Base b;
    for (auto& s : c.room.strings) b.texts.push_back(s.text);
    b.enemies = room_enemies_json(c).value("enemies", json::array());
    b.items = room_items_json(c).value("items", json::array());
    b.cameras = room_cameras_json(c.file->stem, c.room.cameras).value("cameras", json::array());
    if (c.room.coll.ok) b.rows = room_collision_json(c.file->stem, c.room.coll).value("rows", json::array());
    for (auto& t : c.room.triggers) b.zones.push_back(zone_json(t.raw));
    ScriptImage im;
    std::string err;
    if (script_decompose(c.blocks[c.room_block].data, c.room, im, err)) {
        b.script = script_to_text(im, c.file->stem);
        b.script_ok = true;
    }
    return b;
}

// one layer's records of a kind: by key (the game's ones, and ones past them by number), new ones without a key; whole -
// its list does not line up with the game's (another count): only the whole file goes
struct KIn {
    bool have = false, whole = false;
    std::vector<std::pair<std::string, json>> keyed;
    std::vector<json> fresh;
    json all = json::array();
};

struct KOut {
    bool any = false;                 // a layer changed it: the merged file is written
    json all = json::array();         // the merged list
    std::vector<std::string> keys;    // the key of each of all (by records; "" - a new one; empty - a whole file taken)
};

std::string shown_key(const std::string& kind, const std::string& key) {
    if (kind == "enemies" || kind == "items") return strfmt("@%04X", atoi(key.c_str()));
    if (kind == "texts") return "text " + key;
    if (kind == "cameras") return "camera " + key;
    if (kind == "collision") return "row " + key;
    if (kind == "footsteps") return "zone " + key;
    return key;
}

// base: the game's records by key in order; the layers' over them in order. names: the layers' names (clashes)
KOut merge_kind(const std::string& kind, const std::vector<std::pair<std::string, json>>& base, std::vector<KIn>& in,
                const std::vector<Layer>& ls, MergeRoom& room) {
    KOut o;
    std::map<std::string, json> cur;
    std::map<std::string, int> who;
    std::vector<std::string> order;
    for (auto& kv : base) { cur[kv.first] = kv.second; order.push_back(kv.first); }
    const std::map<std::string, json> game(cur.begin(), cur.end());
    std::vector<json> fresh;
    std::vector<int> changers;
    int whole_last = -1;
    for (size_t l = 0; l < in.size(); l++) {
        if (!in[l].have) continue;
        std::vector<std::string>& ch = room.layers[l].changed[kind];
        if (in[l].whole) {
            json g = json::array();
            for (auto& kv : base) g.push_back(kv.second);
            if (in[l].all == g) continue;
            ch.push_back("all of it");
            changers.push_back((int)l);
            whole_last = (int)l;
            continue;
        }
        for (auto& kv : in[l].keyed) {
            auto gi = game.find(kv.first);
            if (gi != game.end() && gi->second == kv.second) continue;
            ch.push_back(shown_key(kind, kv.first));
            if (!cur.count(kv.first)) order.push_back(kv.first);
            else if (who.count(kv.first) && cur[kv.first] != kv.second)
                room.clashes.push_back(strfmt("%s %s: %s, %s", kind.c_str(), shown_key(kind, kv.first).c_str(),
                                              ls[(size_t)who[kv.first]].name.c_str(), ls[l].name.c_str()));
            cur[kv.first] = kv.second;
            who[kv.first] = (int)l;
        }
        for (auto& f : in[l].fresh) {
            ch.push_back("new");
            fresh.push_back(f);
        }
        if (ch.empty()) room.layers[l].changed.erase(kind);
        else changers.push_back((int)l);
    }
    if (changers.empty()) return o;
    o.any = true;
    if (whole_last >= 0 && changers.size() > 1) {   // a list of another shape and other changes: the later layer's whole file
        std::string names;
        for (int l : changers) names += (names.empty() ? "" : ", ") + ls[(size_t)l].name;
        const int last = changers.back();
        room.clashes.push_back(strfmt("%s (all of it): %s - the file of %s is taken", kind.c_str(), names.c_str(), ls[(size_t)last].name.c_str()));
        o.all = in[(size_t)last].all;
        return o;
    }
    if (whole_last >= 0) {
        o.all = in[(size_t)whole_last].all;
        return o;
    }
    for (auto& k : order) { o.all.push_back(cur[k]); o.keys.push_back(k); }
    for (auto& f : fresh) { o.all.push_back(f); o.keys.push_back(""); }
    return o;
}

// a layer's list by the record's field key (offset, index, row) or its place in the list
KIn kind_in(const json& arr, const char* field, size_t base_n, bool count_whole) {
    KIn k;
    if (!arr.is_array()) return k;
    k.have = true;
    k.all = arr;
    if (count_whole && arr.size() != base_n) { k.whole = true; return k; }
    for (size_t i = 0; i < arr.size(); i++) {
        const json& e = arr[i];
        if (field && e.is_object() && e.count(field) && e[field].is_number_integer()) k.keyed.push_back({std::to_string(e[field].get<int64_t>()), e});
        else if (field && std::string(field) == "offset") k.fresh.push_back(e);   // enemies, items: a new one
        else k.keyed.push_back({std::to_string(i), e});
    }
    return k;
}

std::vector<std::pair<std::string, json>> base_keyed(const json& arr, const char* field) {
    std::vector<std::pair<std::string, json>> out;
    for (size_t i = 0; i < arr.size(); i++) {
        const json& e = arr[i];
        if (field && e.is_object() && e.count(field) && e[field].is_number_integer()) out.push_back({std::to_string(e[field].get<int64_t>()), e});
        else out.push_back({std::to_string(i), e});
    }
    return out;
}

// ---------------------------------------------------------------- the script by lines
// a line without its comment, blanks single (quotes kept as they are)
std::string code_of(const std::string& line) {
    std::string o;
    bool q = false, sp = false;
    for (size_t i = 0; i < line.size(); i++) {
        const char ch = line[i];
        if (q) {
            o += ch;
            if (ch == '\\' && i + 1 < line.size()) o += line[++i];
            else if (ch == '"') q = false;
            continue;
        }
        if (ch == ';') break;
        if (ch == '"') { q = true; if (sp && !o.empty()) o += ' '; sp = false; o += ch; continue; }
        if (ch == ' ' || ch == '\t' || ch == '\r') { sp = true; continue; }
        if (sp && !o.empty()) o += ' ';
        sp = false;
        o += ch;
    }
    return o;
}

struct SUnit {
    std::string key;    // "@0244", "text@27FC", "data@27C6", "sub 05"; "" - a new line
    std::string line;   // as written (a from line after it on the next)
    std::string code;
};

std::string unit_key(const std::string& code) {
    auto hexkey = [&](size_t at, const char* pre) -> std::string {
        char* e = nullptr;
        const unsigned long v = strtoul(code.c_str() + at, &e, 16);
        if (e == code.c_str() + at) return "";
        return strfmt("%s@%04lX", pre, v);
    };
    if (code.empty()) return "";
    if (code[0] == '@') return hexkey(1, "");
    if (code.rfind("text @", 0) == 0) return hexkey(6, "text");
    if (code.rfind("data @", 0) == 0) return hexkey(6, "data");
    if (code.rfind("sub ", 0) == 0) return strfmt("sub %02d", atoi(code.c_str() + 4));
    return "";
}

// the units of a script text; head: its comment lines before the first unit
std::vector<SUnit> script_units(const std::string& text, std::vector<std::string>* head) {
    std::vector<SUnit> out;
    std::istringstream in(text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? text.substr(3) : text);
    std::string l;
    while (std::getline(in, l)) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
        const std::string c = code_of(l);
        if (c.empty()) {
            if (out.empty() && head) head->push_back(l);
            continue;
        }
        if (c.rfind("from ", 0) == 0 && !out.empty()) {   // whose motions the enemy line above takes: part of that line
            out.back().line += "\n" + l;
            out.back().code += "\n" + c;
            continue;
        }
        out.push_back({unit_key(c), l, c});
    }
    return out;
}

// the #labels of a text (a new line's own, the references ->#N, $#N, text #N)
void labels_of(const std::string& text, std::set<int>& out) {
    std::istringstream in(text);
    std::string l;
    while (std::getline(in, l)) {
        const std::string c = code_of(l);
        for (size_t i = 0; i < c.size(); i++) {
            if (c[i] == '"') {   // a quoted text: past it
                for (i++; i < c.size() && c[i] != '"'; i++) if (c[i] == '\\') i++;
                continue;
            }
            if (c[i] != '#' || i + 1 >= c.size() || !isdigit((unsigned char)c[i + 1])) continue;
            const bool own = i == 0 || (i >= 5 && c.compare(i - 5, 5, "text ") == 0 && i == 5);
            const bool ref = (i >= 2 && c.compare(i - 2, 2, "->") == 0) || (i >= 1 && c[i - 1] == '$');
            if (own || ref) out.insert(atoi(c.c_str() + i + 1));
        }
    }
}

// the same text with every #label N as N + by (comments and quoted texts as they are)
std::string labels_moved(const std::string& text, int by) {
    std::string out;
    std::istringstream in(text);
    std::string l;
    bool first = true;
    while (std::getline(in, l)) {
        if (!first) out += "\n";
        first = false;
        std::string o;
        bool q = false;
        size_t i = 0;
        for (; i < l.size(); i++) {
            const char ch = l[i];
            if (q) {
                o += ch;
                if (ch == '\\' && i + 1 < l.size()) o += l[++i];
                else if (ch == '"') q = false;
                continue;
            }
            if (ch == ';') break;
            if (ch == '"') { q = true; o += ch; continue; }
            if (ch == '#' && i + 1 < l.size() && isdigit((unsigned char)l[i + 1])) {
                const std::string before = code_of(o);
                const bool own = before.empty() || before == "text";
                const bool ref = (o.size() >= 2 && o.compare(o.size() - 2, 2, "->") == 0) || (!o.empty() && o.back() == '$');
                if (own || ref) {
                    size_t j = i + 1;
                    while (j < l.size() && isdigit((unsigned char)l[j])) j++;
                    o += "#" + std::to_string(atoi(l.c_str() + i + 1) + by);
                    i = j - 1;
                    continue;
                }
            }
            o += ch;
        }
        out += o + l.substr(i);
    }
    return out;
}

// the scripts of the layers over the game's: false - not by lines (why in whole); the merged text in out
bool merge_script(const Base& b, const std::vector<std::string*>& texts, const std::vector<Layer>& ls, MergeRoom& room, bool& any,
                  std::string& out, std::string& whole) {
    any = false;
    std::vector<std::string> head;
    const std::vector<SUnit> bu = script_units(b.script, &head);
    std::map<std::string, size_t> at;
    for (size_t i = 0; i < bu.size(); i++)
        if (!bu[i].key.empty()) at[bu[i].key] = i;
    const size_t nb = bu.size();
    std::vector<std::string> cur(nb);
    std::vector<int> who(nb, -1);
    std::vector<bool> gone(nb, false);
    for (size_t i = 0; i < nb; i++) cur[i] = bu[i].line;
    // per place: the new lines after it of each layer (index 0 - before the first line of the game)
    std::vector<std::vector<std::string>> after(nb + 1);
    std::vector<int> changers, subs_by;
    std::set<int> used;
    for (size_t l = 0; l < texts.size(); l++) {
        if (!texts[l]) continue;
        std::string t = *texts[l];
        if (script_text_format(t) > kScriptTextFormat) { whole = ls[l].name + ": its script is of a newer studio"; return false; }
        std::set<int> mine;
        labels_of(t, mine);
        if (!mine.empty() && !used.empty()) {
            bool clash = false;
            for (int n : mine) clash |= used.count(n) > 0;
            if (clash) {   // a later layer's labels after the earlier ones'
                const int by = *used.rbegin() + 1 - *mine.begin();
                t = labels_moved(t, by);
                std::set<int> m2;
                for (int n : mine) m2.insert(n + by);
                mine.swap(m2);
            }
        }
        used.insert(mine.begin(), mine.end());
        const std::vector<SUnit> u = script_units(t, nullptr);
        std::vector<bool> seen(nb, false);
        std::vector<std::string>& ch = room.layers[l].changed["script"];
        size_t last = 0;           // after(last): where its new lines go (0 - before the first line)
        long prev = -1;
        bool new_sub = false;
        std::vector<std::pair<size_t, std::string>> adds;
        for (const SUnit& x : u) {
            auto it = x.key.empty() ? at.end() : at.find(x.key);
            if (it == at.end()) {   // a new line (a new sub too)
                if (x.code.rfind("sub ", 0) == 0) new_sub = true;
                adds.push_back({last, x.line});
                continue;
            }
            const size_t i = it->second;
            if ((long)i <= prev || seen[i]) { whole = ls[l].name + ": its script moves lines of the game"; return false; }
            prev = (long)i;
            seen[i] = true;
            last = i + 1;
            if (x.code != bu[i].code) {
                ch.push_back(bu[i].key);
                if (who[i] >= 0 && cur[i] != x.line)
                    room.clashes.push_back(strfmt("script %s: %s, %s", bu[i].key.c_str(), ls[(size_t)who[i]].name.c_str(), ls[l].name.c_str()));
                cur[i] = x.line;
                gone[i] = false;
                who[i] = (int)l;
            }
        }
        for (size_t i = 0; i < nb; i++) {
            if (seen[i]) continue;
            ch.push_back("-" + bu[i].key);
            if (who[i] >= 0 && !gone[i])
                room.clashes.push_back(strfmt("script %s: %s, %s", bu[i].key.c_str(), ls[(size_t)who[i]].name.c_str(), ls[l].name.c_str()));
            gone[i] = true;
            who[i] = (int)l;
        }
        if (!adds.empty()) {
            std::map<size_t, int> n;
            for (auto& a : adds) n[a.first]++;
            for (auto& kv : n)
                ch.push_back(kv.first == 0 ? strfmt("+%d at the start", kv.second)
                                           : strfmt("+%d after %s", kv.second, bu[kv.first - 1].key.empty() ? "a line" : bu[kv.first - 1].key.c_str()));
            for (auto& a : adds) after[a.first].push_back(a.second);
        }
        if (new_sub) subs_by.push_back((int)l);
        if (ch.empty()) room.layers[l].changed.erase("script");
        else changers.push_back((int)l);
    }
    if (subs_by.size() > 1) {   // new subroutines are numbered from the game's last one: two layers' would be the same numbers
        std::string names;
        for (int l : subs_by) names += (names.empty() ? "" : ", ") + ls[(size_t)l].name;
        whole = "script: " + names + " both add subroutines";
        return false;
    }
    if (changers.empty()) return true;
    any = true;
    std::ostringstream o;
    for (auto& h : head) o << h << "\n";
    for (auto& a : after[0]) o << a << "\n";
    for (size_t i = 0; i < nb; i++) {
        if (!gone[i]) o << cur[i] << "\n";
        for (auto& a : after[i + 1]) o << a << "\n";
    }
    out = o.str();
    return true;
}

// ---------------------------------------------------------------- one room
struct RoomWork {
    MergeRoom room;
    const DiscFile* f = nullptr;
    std::vector<Layer> ls;    // its layers (the room's)
    std::map<std::string, std::string> files;   // the merged edits: name -> text
};

std::string dump(const json& j) { return j.dump(1); }

// the room's merge without writing: what each layer changes, clashes, the merged edit files
void room_merge(Disc& d, RoomWork& w) {
    MergeRoom& r = w.room;
    FileContent c;
    if (!w.f || !analyze(d, *w.f, c) || !c.is_room) { r.why_not = "not a room of the game"; return; }
    const Base b = base_of(c);
    const size_t nl = w.ls.size();
    std::vector<fs::path> pd(nl);
    for (size_t l = 0; l < nl; l++) pd[l] = w.ls[l].root / "rooms" / u8path(r.stem);
    auto doc = [&](size_t l, const char* name, json& j) { return load_doc(pd[l] / name, j); };
    // texts
    {
        std::vector<std::pair<std::string, json>> base;
        for (size_t i = 0; i < b.texts.size(); i++) base.push_back({std::to_string(i), b.texts[i]});
        std::vector<KIn> in(nl);
        for (size_t l = 0; l < nl; l++) {
            json j;
            if (!doc(l, "texts.json", j) || !j.count("texts") || !j["texts"].is_array()) continue;
            in[l].have = true;
            for (auto& t : j["texts"])
                if (t.is_object() && t.count("index") && t.count("text") && t["index"].is_number_integer())
                    in[l].keyed.push_back({std::to_string(t["index"].get<int64_t>()), t["text"]});
        }
        const KOut o = merge_kind("texts", base, in, w.ls, r);
        if (o.any) {
            std::map<int, json> by;   // by number (the build reads the changed ones; all of them written)
            for (size_t i = 0; i < o.all.size() && i < o.keys.size(); i++) by[atoi(o.keys[i].c_str())] = o.all[i];
            json arr = json::array();
            for (auto& kv : by) arr.push_back({{"index", kv.first}, {"text", kv.second}});
            w.files["texts.json"] = dump({{"format", "dc-texts-1"}, {"room", r.stem},
                                          {"about", "Texts of the room. \\n = new line, {#N} = game glyph N, {XXXX} = control code. Any length: the script is rebuilt."},
                                          {"texts", arr}});
        }
    }
    // enemies, items: the game's by their place in the script, new ones added
    for (int it = 0; it < 2; it++) {
        const char* kind = it ? "items" : "enemies";
        const json& ga = it ? b.items : b.enemies;
        std::vector<KIn> in(nl);
        for (size_t l = 0; l < nl; l++) {
            json j;
            if (doc(l, it ? "items.json" : "enemies.json", j) && j.count(kind)) in[l] = kind_in(j[kind], "offset", ga.size(), false);
        }
        const KOut o = merge_kind(kind, base_keyed(ga, "offset"), in, w.ls, r);
        if (o.any) {
            json j = it ? room_items_json(c) : room_enemies_json(c);
            j[kind] = o.all;
            w.files[it ? "items.json" : "enemies.json"] = dump(j);
        }
    }
    // cameras (by number; another count - only whole)
    {
        std::vector<KIn> in(nl);
        for (size_t l = 0; l < nl; l++) {
            json j;
            if (doc(l, "cameras.json", j) && j.count("cameras")) in[l] = kind_in(j["cameras"], "index", b.cameras.size(), true);
        }
        const KOut o = merge_kind("cameras", base_keyed(b.cameras, "index"), in, w.ls, r);
        if (o.any) {
            json j = room_cameras_json(r.stem, c.room.cameras);
            j["cameras"] = o.all;
            w.files["cameras.json"] = dump(j);
        }
    }
    // collision (by row)
    if (c.room.coll.ok) {
        std::vector<KIn> in(nl);
        for (size_t l = 0; l < nl; l++) {
            json j;
            if (doc(l, "collision.json", j) && j.count("rows")) in[l] = kind_in(j["rows"], "row", b.rows.size(), false);
        }
        const KOut o = merge_kind("collision", base_keyed(b.rows, "row"), in, w.ls, r);
        if (o.any) {
            json j = room_collision_json(r.stem, c.room.coll);
            j["rows"] = o.all;
            w.files["collision.json"] = dump(j);
        }
    }
    // footsteps (by number; another count - only whole); triggers.json - its old name
    {
        std::vector<KIn> in(nl);
        for (size_t l = 0; l < nl; l++) {
            json j;
            if ((doc(l, "footsteps.json", j) || doc(l, "triggers.json", j)) && j.count("zones"))
                in[l] = kind_in(j["zones"], nullptr, b.zones.size(), true);
        }
        const KOut o = merge_kind("footsteps", base_keyed(b.zones, nullptr), in, w.ls, r);
        if (o.any)
            w.files["footsteps.json"] = dump({{"format", "dc-footsteps-1"}, {"room", r.stem},
                                              {"about", "Floor zones for the sound of steps: zone (x,z corners), floor level, material."},
                                              {"zones", o.all}});
    }
    // the script by lines
    {
        std::vector<std::string> st(nl);
        std::vector<std::string*> sp(nl, nullptr);
        for (size_t l = 0; l < nl; l++) {
            Bytes x;
            if (read_file(pd[l] / "script.txt", x)) {
                st[l].assign(x.begin(), x.end());
                sp[l] = &st[l];
            }
        }
        bool any_s = false;
        std::string merged, whole;
        bool have = false;
        for (auto* p : sp) have |= p != nullptr;
        if (have && !b.script_ok) r.why_not = "the game's script of the room is not read";
        else if (have && !merge_script(b, sp, w.ls, r, any_s, merged, whole)) r.why_not = whole;
        else if (any_s) w.files["script.txt"] = merged;
    }
    // files of the old builds (doors.json, zones.json, script.json): one layer's, or the later one's whole; 09.11.2026 (S32):
    // the lamps (lights.json) too - a lamp of the game is by its number, new ones by their order: the later layer's whole list
    for (const char* n : {"doors.json", "zones.json", "script.json", "lights.json", "polygon_uv.json"}) {
        std::string got, from;
        for (size_t l = 0; l < nl; l++) {
            Bytes x;
            if (!read_file(pd[l] / n, x)) continue;
            const std::string t(x.begin(), x.end());
            if (!got.empty() && t != got) r.clashes.push_back(strfmt("%s (all of it): %s, %s", n, from.c_str(), w.ls[l].name.c_str()));
            got = t;
            from = w.ls[l].name;
            r.layers[l].changed[n].push_back("all of it");
        }
        if (!got.empty()) w.files[n] = got;
    }
}

// the rooms two or more layers carry, with their layers
std::vector<RoomWork> rooms_of(Disc& d, const fs::path& mods) {
    const std::vector<Layer> ls = layers_on(mods);
    std::map<std::string, std::vector<size_t>> who;
    std::error_code ec;
    for (size_t l = 0; l < ls.size(); l++) {
        const fs::path rd = ls[l].root / "rooms";
        if (!fs::is_directory(rd, ec)) continue;
        for (auto it = fs::directory_iterator(rd, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            const std::string n = upper(path_u8(it->path().filename()));
            if (n.size() < 5 || n.compare(n.size() - 4, 4, ".DAT") != 0) continue;
            who[n.substr(0, n.size() - 4)].push_back(l);
        }
    }
    std::vector<RoomWork> out;
    for (auto& kv : who) {
        if (kv.second.size() < 2) continue;
        RoomWork w;
        w.room.stem = kv.first;
        w.f = d.find(kv.first + ".DAT");
        for (size_t l : kv.second) {
            w.ls.push_back(ls[l]);
            MergeLayer ml;
            ml.dir = ls[l].dir;
            ml.name = ls[l].name;
            const fs::path dat = ls[l].root / "rooms" / u8path(kv.first + ".DAT");
            ml.dat_sha1 = sha1_of(dat);
            ml.edits = has_edits(ls[l].root / "rooms" / u8path(kv.first));
            w.room.layers.push_back(ml);
            if (w.room.why_not.empty() && !built_from_disc(dat))
                w.room.why_not = ls[l].name + ": its rooms\\" + kv.first + ".DAT is not one the studio built from the disc";
            // no edits of the room and nothing its animations could come from: the file changes what no edit says
            std::error_code e3;
            if (w.room.why_not.empty() && !ml.edits && !fs::is_directory(ls[l].root / "characters", e3) &&
                !fs::is_directory(ls[l].root / "rooms" / u8path(kv.first) / "scene", e3))
                w.room.why_not = ls[l].name + ": its rooms\\" + kv.first + ".DAT has changes that are not in its edits";
        }
        if (!w.f || w.f->cat != "rooms") w.room.why_not = "not a room of the game";
        out.push_back(std::move(w));
    }
    return out;
}

fs::path pack_dir(const fs::path& mods) { return mods / kMergedPack; }

bool pack_ours(const fs::path& mods) {
    json j;
    return load_doc(pack_dir(mods) / "mod.json", j) && j.is_object() && j.value("generated", "") == kTag;
}

// the stamps the merged package was built from: room -> layer stamps and its file's sha1
// its record: .dcme\merge.json (a folder with a dot: the game and the package's file count pass it by)
fs::path record_path(const fs::path& mods) { return pack_dir(mods) / ".dcme" / "merge.json"; }

json merge_record(const fs::path& mods) {
    json j;
    if (!load_doc(record_path(mods), j) || !j.is_object()) j = json::object();
    if (!j.count("rooms") || !j["rooms"].is_object()) j["rooms"] = json::object();
    return j;
}

json stamps_of(const RoomWork& w) {
    json a = json::array();
    for (auto& l : w.ls) a.push_back({{"layer", l.dir.empty() ? std::string("mods") : l.dir}, {"stamp", layer_stamp(l.root, w.room.stem)}});
    return a;
}

void drop_room(const fs::path& mods, const std::string& stem) {
    std::error_code ec;
    const fs::path rd = pack_dir(mods) / "rooms";
    fs::remove(rd / u8path(stem + ".DAT"), ec);
    fs::remove(rd / ".dcme" / u8path(stem + ".DAT.json"), ec);
    fs::remove(rd / ".dcme" / u8path(stem + ".DAT.edits.json"), ec);   // (S158)
    fs::remove_all(rd / u8path(stem), ec);
}

}  // namespace

MergePlan merge_plan(Disc& d, const fs::path& mods) {
    MergePlan p;
    p.pack = merge_pack_there(mods, &p.pack_on);
    const json rec = merge_record(mods);
    for (RoomWork& w : rooms_of(d, mods)) {
        if (w.room.why_not.empty()) room_merge(d, w);
        if (w.room.why_not.empty() && p.pack && rec["rooms"].count(w.room.stem)) {
            const json& e = rec["rooms"][w.room.stem];
            w.room.fresh = e.value("layers", json::array()) == stamps_of(w) &&
                           sha1_of(pack_dir(mods) / "rooms" / u8path(w.room.stem + ".DAT")) == e.value("sha1", std::string("-"));
        }
        p.rooms.push_back(std::move(w.room));
    }
    return p;
}

bool merge_drop(const fs::path& mods, std::string& err) {
    std::error_code ec;
    const fs::path pd = pack_dir(mods);
    if (!fs::exists(pd, ec)) return true;
    if (!pack_ours(mods)) { err = path_u8(pd) + " is not made by Merge: not removed"; return false; }
    fs::remove_all(pd, ec);
    if (ec) { err = "cannot remove " + path_u8(pd) + ": " + ec.message(); return false; }
    PackSet ps;   // load_order.txt without it
    ps.scan(mods);
    return ps.save_order(err);
}

bool merge_build(Disc& d, const fs::path& mods, MergePlan& plan, ConvertReport& rep, const Library* lib, ExportLog* log) {
    std::error_code ec;
    std::vector<RoomWork> rooms = rooms_of(d, mods);
    for (RoomWork& w : rooms)
        if (w.room.why_not.empty()) room_merge(d, w);
    int want = 0;
    for (auto& w : rooms) want += w.room.why_not.empty();
    const fs::path pk = pack_dir(mods);
    const bool there = fs::exists(pk, ec);
    if (!want && !there) {   // nothing to merge and no package: nothing made
        plan = merge_plan(d, mods);
        return true;
    }
    if (there && !pack_ours(mods)) {
        rep.errors++;
        rep.lines.push_back("Merged rooms: " + path_u8(pk) + " is a folder not made by Merge: nothing written");
        plan = merge_plan(d, mods);
        return false;
    }
    fs::create_directories(pk / "rooms", ec);
    const bool had_pack = fs::exists(pk / "mod.json", ec);
    if (!had_pack)
        write_text(pk / "mod.json", json({{"name", "Merged rooms"}, {"generated", kTag}, {"author", "DC ME Studio"},
                                          {"description", "Rooms that two or more packages change, with the changes of each (made by the studio's "
                                                          "Merge; it makes it again when the packages change). Kept last."}})
                                        .dump(1));
    json rec = merge_record(mods);
    // the animations of each layer (once per layer)
    Library own;
    std::map<std::string, MotionJobs> jobs_of;
    auto jobs_for = [&](const Layer& l) -> const MotionJobs& {
        auto it = jobs_of.find(l.dir);
        if (it != jobs_of.end()) return it->second;
        if (!lib) {
            if (!own.ready) own.build(d);
            lib = &own;
        }
        ConvertReport r;
        return jobs_of[l.dir] = catalog_motion_jobs(d, *lib, l.root, r);
    };
    PlacementCtx pctx;
    if (log) log->total = want;
    std::set<std::string> keep;
    for (RoomWork& w : rooms) {
        if (!w.room.why_not.empty()) continue;
        if (log && log->cancel) break;
        if (log) { std::lock_guard<std::mutex> lk(log->mu); log->current = "Merged rooms: " + w.room.stem; }
        const json st = stamps_of(w);
        const fs::path out = pk / "rooms" / u8path(w.room.stem + ".DAT");
        if (rec["rooms"].count(w.room.stem) && rec["rooms"][w.room.stem].value("layers", json::array()) == st &&
            sha1_of(out) == rec["rooms"][w.room.stem].value("sha1", std::string("-"))) {
            keep.insert(w.room.stem);
            rep.unchanged++;
            if (log) log->done++;
            continue;
        }
        // the animations of the layers for this room, in order; one motion from two layers - the later one's
        std::vector<MotionJob> jobs;
        std::map<std::pair<int, int>, std::string> mot_by;
        bool no_source = false;
        for (size_t l = 0; l < w.ls.size(); l++) {
            const MotionJobs& mj = jobs_for(w.ls[l]);
            auto it = mj.find(w.f);
            const bool has_jobs = it != mj.end() && !it->second.empty();
            if (!w.room.layers[l].edits && !has_jobs) {
                w.room.why_not = w.ls[l].name + ": its rooms\\" + w.room.stem + ".DAT has changes that are not in its edits";
                no_source = true;
                break;
            }
            if (!has_jobs) continue;
            for (const MotionJob& j : it->second) {
                const auto k = std::make_pair(j.set_index, j.motion);
                auto m = mot_by.find(k);
                if (m != mot_by.end() && m->second != w.ls[l].name)
                    w.room.clashes.push_back(strfmt("animation %d/%d: %s, %s", j.set_index, j.motion, m->second.c_str(), w.ls[l].name.c_str()));
                mot_by[k] = w.ls[l].name;
                jobs.push_back(j);
            }
        }
        if (no_source) {
            drop_room(mods, w.room.stem);
            rep.lines.push_back("Merged rooms: " + w.room.stem + " - " + w.room.why_not);
            if (log) log->done++;
            continue;
        }
        // its merged edits into the package, then the build (the same one as Convert all's)
        const fs::path pd = pk / "rooms" / u8path(w.room.stem);
        fs::remove_all(pd, ec);
        fs::create_directories(pd, ec);
        bool wrote = true;
        for (auto& kv : w.files) wrote &= write_text(pd / u8path(kv.first), kv.second);
        ConvertReport r;
        const bool ok = wrote && convert_room(d, *w.f, pd, out, r, jobs.empty() ? nullptr : &jobs, &pctx, true);   // (S158) with its edit
        std::string names;
        for (auto& l : w.ls) names += (names.empty() ? "" : " + ") + l.name;
        if (!ok || r.errors || !fs::exists(out, ec)) {
            w.room.why_not = !wrote ? "cannot write the merged edits" : !fs::exists(out, ec) && !r.errors ? "the edits together change nothing"
                                                                                                          : "the merged room does not build";
            rep.errors += r.errors ? 1 : 0;
            rep.lines.push_back("Merged rooms: " + w.room.stem + " (" + names + ") - " + w.room.why_not);
            for (auto& x : r.lines) rep.lines.push_back("  " + x);
            drop_room(mods, w.room.stem);
            if (log) log->done++;
            continue;
        }
        rep.built++;
        for (auto& kv : r.places) rep.places[kv.first] = kv.second;   // 21.11.2026 (S81): the merged room's (the game runs it)
        for (auto& kv : r.pieces) rep.pieces[kv.first] = kv.second;   // 05.12.2026 (S104): its copies of placed pieces
        rep.lines.push_back("Merged rooms: " + w.room.stem + " (" + names + ")" +
                            (w.room.clashes.empty() ? "" : strfmt(", %d clash(es): the later one's taken", (int)w.room.clashes.size())));
        for (auto& x : w.room.clashes) rep.lines.push_back("  clash: " + x);
        for (auto& x : r.lines) rep.lines.push_back("  " + x);
        rec["rooms"][w.room.stem] = {{"layers", st}, {"sha1", sha1_of(out)}, {"clashes", w.room.clashes}};
        keep.insert(w.room.stem);
        if (log) log->done++;
    }
    // the rooms it needs no more
    std::vector<std::string> stale;
    for (auto& kv : rec["rooms"].items())
        if (!keep.count(kv.key())) stale.push_back(kv.key());
    if (fs::is_directory(pk / "rooms", ec))
        for (auto it = fs::directory_iterator(pk / "rooms", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            const std::string n = upper(path_u8(it->path().filename()));
            if (it->is_regular_file() && n.size() > 4 && n.compare(n.size() - 4, 4, ".DAT") == 0 && !keep.count(n.substr(0, n.size() - 4)))
                stale.push_back(n.substr(0, n.size() - 4));
        }
    for (auto& s : stale) {
        drop_room(mods, s);
        rec["rooms"].erase(s);
    }
    // no room left: the package stays empty - the studio merges again when two packages change one room (merge_drop: away)
    rec["about"] = "Made by the studio's Merge: each room - the layers it was built from (their files and edits).";
    fs::create_directories(record_path(mods).parent_path(), ec);
    if (!write_text(record_path(mods), rec.dump(1))) { rep.errors++; rep.lines.push_back("Merged rooms: cannot write " + path_u8(record_path(mods))); }
    fs::remove(pk / "merge.json", ec);   // its first place (08.11.2026 night)
    {   // load_order.txt: the merged package last for the game too (it puts packages not listed after the listed ones, by name)
        PackSet ps;
        ps.scan(mods);
        std::string err;
        if (!ps.save_order(err)) { rep.errors++; rep.lines.push_back("Merged rooms: " + err); }
    }
    plan = merge_plan(d, mods);
    return rep.errors == 0;
}

bool merge_pack_there(const fs::path& mods, bool* on) {
    if (on) *on = false;
    if (!pack_ours(mods)) return false;
    if (on)
        for (auto& po : pack_order(mods))
            if (is_merged_pack(po.first)) *on = po.second;
    return true;
}

}  // namespace dc
