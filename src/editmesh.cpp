// editmesh.cpp - a mod's edits of a room's bake (editmesh.h): the rule both the studio and the game lay them over the base by
#include "editmesh.h"

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "roombake.h"

namespace dc {

const char* const kEditMeshFormat = "dcme-edit-mesh-1";
const char* const kEditMeshFile = "edit_mesh.json";

namespace {

enum EmKind { EM_TOP, EM_OBJ, EM_LIST, EM_WHOLE };

EmKind em_kind(const std::string& k) {
    static const char* const top[] = {"version", "room", "base", "made_by", "made", "rules", "rules_set", "from_data",
                                      "from_export", "export_fnv", "format", "base_made", "removed"};
    for (const char* t : top)
        if (k == t) return EM_TOP;
    if (k == "groups" || k == "layers" || k == "shot_cut") return EM_OBJ;   // (S182) shot_cut, cut, shot_sides - the studio's document only (the file has orig_cut)
    static const char* const list[] = {"pieces", "marks", "smooth", "poly_layers", "two_sided_tex", "one_sided_tex", "orig_cut", "scenes", "cut", "shot_sides"};
    for (const char* t : list)
        if (k == t) return EM_LIST;
    return EM_WHOLE;
}

// a section of a document whose form is not its kind's (a list not a list, an object not an object): whole
EmKind em_kind_of(const std::string& s, std::initializer_list<const json*> docs) {
    EmKind k = em_kind(s);
    if (k != EM_OBJ && k != EM_LIST) return k;
    for (const json* d : docs) {
        if (!d || !d->is_object() || !d->contains(s)) continue;
        const json& v = (*d)[s];
        if ((k == EM_OBJ && !v.is_object()) || (k == EM_LIST && !v.is_array())) return EM_WHOLE;
    }
    return k;
}

// a hex value by its number ("0085", "85", "85" in lower case - one key); not hex - as written, marked
std::string em_hex_s(const std::string& s) {
    uint32_t v = 0;
    return hex_parse(s, v) ? strfmt("%X", v) : "?" + s;
}

std::string em_hex(const json& r, const char* field) {
    if (!r.is_object() || !r.contains(field)) return std::string();
    const json& v = r[field];
    if (v.is_string()) return em_hex_s(v.get<std::string>());
    return "?" + v.dump();
}

bool em_poly(const json& r) { return r.contains("t") && r["t"].is_string() && r.contains("i") && r["i"].is_number_integer(); }

bool em_poly_sec(const std::string& s) { return s == "marks" || s == "smooth" || s == "poly_layers"; }

// a record's key in its list section (editmesh.h)
std::string em_key(const std::string& s, const json& r) {
    if (!r.is_object()) return "#" + r.dump();
    if (em_poly_sec(s)) return em_hex(r, "gp") + (em_poly(r) ? "|" + r["t"].get<std::string>() + "|" + std::to_string(r["i"].get<long long>()) : std::string());
    if (s == "pieces") return em_hex(r, "gp");
    if (s == "cut" || s == "shot_sides")
        return (r.contains("shot") ? r["shot"].dump() : std::string()) + "|" + em_hex(r, "gp") + (em_poly(r) ? "|" + r["t"].get<std::string>() + "|" + std::to_string(r["i"].get<long long>()) : std::string());
    if (s == "two_sided_tex" || s == "one_sided_tex") return em_hex(r, "tpage") + "|" + em_hex(r, "clut");
    if (s == "orig_cut") return em_hex(r, "off") + "|" + (r.contains("shot") ? r["shot"].dump() : std::string());
    if (s == "scenes") return r.contains("id") ? r["id"].dump() : std::string();
    return "#" + r.dump();
}

// the key's fields of a record (an entry of "removed")
json em_key_rec(const std::string& s, const json& r) {
    if (!r.is_object()) return r;
    json k = json::object();
    auto take = [&](const char* f) {
        if (r.contains(f)) k[f] = r[f];
    };
    if (em_poly_sec(s)) {
        take("gp");
        if (em_poly(r)) {
            take("t");
            take("i");
        }
    } else if (s == "pieces") take("gp");
    else if (s == "cut" || s == "shot_sides") {
        take("shot");
        take("gp");
        if (em_poly(r)) {
            take("t");
            take("i");
        }
    } else if (s == "two_sided_tex" || s == "one_sided_tex") {
        take("tpage");
        take("clut");
    } else if (s == "orig_cut") {
        take("off");
        take("shot");
    } else if (s == "scenes") take("id");
    else return r;
    return k;
}

// nothing there: none, an empty list or object
bool em_none(const json* v) { return !v || v->is_null() || ((v->is_array() || v->is_object()) && v->empty()); }

const json* em_sec(const json& d, const std::string& s) { return d.is_object() && d.contains(s) ? &d[s] : nullptr; }

const json* em_removed(const json& mod, const std::string& s) {
    const json* rm = em_sec(mod, "removed");
    return rm && rm->is_object() && rm->contains(s) ? &(*rm)[s] : nullptr;
}

bool em_whole_gone(const json* x) { return x && x->is_boolean() && x->get<bool>(); }

// the sections of the documents (their top keys left out; "removed"'s too)
std::set<std::string> em_secs(std::initializer_list<const json*> docs) {
    std::set<std::string> out;
    for (const json* d : docs) {
        if (!d || !d->is_object()) continue;
        for (auto it = d->begin(); it != d->end(); ++it)
            if (em_kind(it.key()) != EM_TOP) out.insert(it.key());
        if (const json* rm = em_sec(*d, "removed"); rm && rm->is_object())
            for (auto it = rm->begin(); it != rm->end(); ++it)
                if (em_kind(it.key()) != EM_TOP) out.insert(it.key());
    }
    return out;
}

}  // namespace

json em_base_none(const std::string& room) { return {{"version", 1}, {"room", room}, {"base", "room"}}; }

json em_apply(const json& base, const json& mod) {
    json r = base.is_object() ? base : json::object();
    if (!mod.is_object()) return r;
    for (const std::string& s : em_secs({&mod})) {
        const json* m = em_sec(mod, s);
        const json* x = em_removed(mod, s);
        const EmKind k = em_kind_of(s, {&r, &mod});
        if (k == EM_WHOLE) {
            if (em_whole_gone(x)) r.erase(s);
            if (m) r[s] = *m;
            continue;
        }
        if (k == EM_OBJ) {
            std::set<std::string> kill;
            if (x && x->is_array())
                for (const json& e : *x) kill.insert(em_hex(e, "gp"));
            if (m)
                for (auto it = m->begin(); it != m->end(); ++it) kill.insert(em_hex_s(it.key()));
            json keep = json::object();
            if (const json* o = em_sec(r, s))
                for (auto it = o->begin(); it != o->end(); ++it)
                    if (!kill.count(em_hex_s(it.key()))) keep[it.key()] = it.value();
            if (m)
                for (auto it = m->begin(); it != m->end(); ++it) keep[it.key()] = it.value();
            r[s] = keep;
            continue;
        }
        std::set<std::string> kill;
        if (x && x->is_array())
            for (const json& e : *x) kill.insert(em_key(s, e));
        if (m)
            for (const json& e : *m) kill.insert(em_key(s, e));
        json out = json::array();
        if (const json* o = em_sec(r, s))
            for (const json& e : *o)
                if (!kill.count(em_key(s, e))) out.push_back(e);
        if (m)
            for (const json& e : *m) out.push_back(e);
        r[s] = out;
    }
    return r;
}

json em_diff(const json& full, const json& base, const std::string& room, const std::string& made) {
    json d = {{"format", kEditMeshFormat}, {"room", room}, {"made_by", "DinoCrisisME Studio"}, {"made", made}};
    const json* bm = em_sec(base, "made");
    d["base_made"] = bm && bm->is_string() ? bm->get<std::string>() : std::string();
    json removed = json::object();
    for (const std::string& s : em_secs({&full, &base})) {
        const json* f = em_sec(full, s);
        const json* b = em_sec(base, s);
        const EmKind k = em_kind_of(s, {&full, &base});
        if (k == EM_WHOLE) {
            const bool fe = em_none(f), be = em_none(b);
            if (fe && be) continue;
            if (fe) removed[s] = true;
            else if (be || f->dump() != b->dump()) d[s] = *f;
            continue;
        }
        if (k == EM_OBJ) {
            std::map<std::string, std::pair<std::string, const json*>> fm, bmap;   // its key -> its name as written, its value
            if (f)
                for (auto it = f->begin(); it != f->end(); ++it) fm[em_hex_s(it.key())] = {it.key(), &it.value()};
            if (b)
                for (auto it = b->begin(); it != b->end(); ++it) bmap[em_hex_s(it.key())] = {it.key(), &it.value()};
            json out = json::object(), rm = json::array();
            for (const auto& kv : fm) {
                const auto it = bmap.find(kv.first);
                if (it == bmap.end() || it->second.second->dump() != kv.second.second->dump()) out[kv.second.first] = *kv.second.second;
            }
            for (const auto& kv : bmap)
                if (!fm.count(kv.first)) rm.push_back({{"gp", kv.second.first}});
            if (!out.empty()) d[s] = out;
            if (!rm.empty()) removed[s] = rm;
            continue;
        }
        // a list: the records of a key as a set of their texts (their order in the list does not matter)
        std::map<std::string, std::vector<std::string>> fk, bk;
        if (f)
            for (const json& e : *f) fk[em_key(s, e)].push_back(e.dump());
        if (b)
            for (const json& e : *b) bk[em_key(s, e)].push_back(e.dump());
        for (auto* m : {&fk, &bk})
            for (auto& kv : *m) std::sort(kv.second.begin(), kv.second.end());
        std::set<std::string> changed;
        for (const auto& kv : fk) {
            const auto it = bk.find(kv.first);
            if (it == bk.end() || it->second != kv.second) changed.insert(kv.first);
        }
        json out = json::array(), rm = json::array();
        if (f)
            for (const json& e : *f)
                if (changed.count(em_key(s, e))) out.push_back(e);
        std::set<std::string> gone;
        if (b)
            for (const json& e : *b) {
                const std::string key = em_key(s, e);
                if (!fk.count(key) && gone.insert(key).second) rm.push_back(em_key_rec(s, e));
            }
        if (!out.empty()) d[s] = out;
        if (!rm.empty()) removed[s] = rm;
    }
    if (!removed.empty()) d["removed"] = removed;
    return d;
}

json em_own(const json& edits, const json& full, const json& again, const json& base) {
    if (!edits.is_object() || !again.is_object()) return edits;
    // the groups of the modder's geometry: another sig in full's "groups" than in the base's, or a group only one of them has (a
    // group neither has there - a mark of the bake on a polygon of no group of the room - is not his)
    std::set<std::string> his;
    {
        std::map<std::string, std::string> bs, fs;
        if (const json* bg = em_sec(base, "groups"); bg && bg->is_object())
            for (auto it = bg->begin(); it != bg->end(); ++it) bs[em_hex_s(it.key())] = it.value().dump();
        if (const json* fg = em_sec(full, "groups"); fg && fg->is_object())
            for (auto it = fg->begin(); it != fg->end(); ++it) fs[em_hex_s(it.key())] = it.value().dump();
        for (const auto& kv : fs) {
            const auto x = bs.find(kv.first);
            if (x == bs.end() || x->second != kv.second) his.insert(kv.first);
        }
        for (const auto& kv : bs)
            if (!fs.count(kv.first)) his.insert(kv.first);
    }
    // a key the studio's own way of baking may be left at: one of no group (a section with none) or of a group not of his geometry
    auto may = [&](const std::string& gp) { return gp.empty() || !his.count(gp); };
    json r = json::object(), removed = json::object();
    for (auto it = edits.begin(); it != edits.end(); ++it)
        if (em_kind(it.key()) == EM_TOP && it.key() != "removed") r[it.key()] = it.value();
    for (const std::string& s : em_secs({&edits})) {
        const json* m = em_sec(edits, s);
        const json* x = em_removed(edits, s);
        const json* f = em_sec(full, s);
        const json* a = em_sec(again, s);
        const EmKind k = em_kind_of(s, {&full, &base, &again, &edits});
        if (k == EM_WHOLE) {
            const bool fe = em_none(f), ae = em_none(a);
            if ((fe && ae) || (!fe && !ae && f->dump() == a->dump())) continue;   // the studio's own
            if (m) r[s] = *m;
            if (x) removed[s] = *x;
            continue;
        }
        if (k == EM_OBJ) {
            std::map<std::string, std::string> fv, av;
            if (f)
                for (auto it = f->begin(); it != f->end(); ++it) fv[em_hex_s(it.key())] = it.value().dump();
            if (a)
                for (auto it = a->begin(); it != a->end(); ++it) av[em_hex_s(it.key())] = it.value().dump();
            json out = json::object(), rm = json::array();
            if (m)
                for (auto it = m->begin(); it != m->end(); ++it) {
                    const std::string key = em_hex_s(it.key());
                    const auto fi = fv.find(key), ai = av.find(key);
                    if (!(fi != fv.end() && ai != av.end() && fi->second == ai->second && may(key))) out[it.key()] = it.value();
                }
            if (x && x->is_array())
                for (const json& e : *x) {
                    const std::string key = em_hex(e, "gp");
                    if (!(!av.count(key) && may(key))) rm.push_back(e);
                }
            if (!out.empty()) r[s] = out;
            if (!rm.empty()) removed[s] = rm;
            continue;
        }
        // a list: a key's records as a set of their texts
        std::map<std::string, std::vector<std::string>> fk, ak;
        if (f)
            for (const json& e : *f) fk[em_key(s, e)].push_back(e.dump());
        if (a)
            for (const json& e : *a) ak[em_key(s, e)].push_back(e.dump());
        for (auto* mm : {&fk, &ak})
            for (auto& kv : *mm) std::sort(kv.second.begin(), kv.second.end());
        auto gp_of = [&](const json& e) { return em_poly_sec(s) || s == "pieces" ? em_hex(e, "gp") : std::string(); };
        json out = json::array(), rm = json::array();
        if (m)
            for (const json& e : *m) {
                const std::string key = em_key(s, e);
                const auto fi = fk.find(key), ai = ak.find(key);
                if (!(fi != fk.end() && ai != ak.end() && fi->second == ai->second && may(gp_of(e)))) out.push_back(e);
            }
        if (x && x->is_array())
            for (const json& e : *x)
                if (!(!ak.count(em_key(s, e)) && may(gp_of(e)))) rm.push_back(e);
        if (!out.empty()) r[s] = out;
        if (!rm.empty()) removed[s] = rm;
    }
    if (!removed.empty()) r["removed"] = removed;
    return r;
}

json em_compose(const json& a, const json& b) {
    if (!a.is_object()) return b.is_object() ? b : json::object();
    if (!b.is_object()) return a;
    json r = json::object();
    for (const char* t : {"format", "room", "made_by", "made", "base_made"}) {
        if (b.contains(t)) r[t] = b[t];
        else if (a.contains(t)) r[t] = a[t];
    }
    json removed = json::object();
    for (const std::string& s : em_secs({&a, &b})) {
        const json* ma = em_sec(a, s);
        const json* mb = em_sec(b, s);
        const json* xa = em_removed(a, s);
        const json* xb = em_removed(b, s);
        const EmKind k = em_kind_of(s, {&a, &b});
        if (k == EM_WHOLE) {
            if (mb) r[s] = *mb;
            else if (em_whole_gone(xb)) removed[s] = true;
            else if (ma) r[s] = *ma;
            else if (em_whole_gone(xa)) removed[s] = true;
            continue;
        }
        if (k == EM_OBJ) {
            json o = json::object(), rm = json::array();
            std::set<std::string> bk, ak;   // the keys b decides; a's own records
            if (mb)
                for (auto it = mb->begin(); it != mb->end(); ++it) {
                    bk.insert(em_hex_s(it.key()));
                    o[it.key()] = it.value();
                }
            if (xb && xb->is_array())
                for (const json& e : *xb) {
                    const std::string key = em_hex(e, "gp");
                    if (bk.insert(key).second) rm.push_back(e);
                }
            if (ma)
                for (auto it = ma->begin(); it != ma->end(); ++it) {
                    const std::string key = em_hex_s(it.key());
                    ak.insert(key);
                    if (!bk.count(key)) o[it.key()] = it.value();
                }
            if (xa && xa->is_array())
                for (const json& e : *xa) {
                    const std::string key = em_hex(e, "gp");
                    if (!bk.count(key) && !ak.count(key)) {
                        bk.insert(key);   // once
                        rm.push_back(e);
                    }
                }
            if (!o.empty()) r[s] = o;
            if (!rm.empty()) removed[s] = rm;
            continue;
        }
        std::set<std::string> bk, ak, gone;
        if (mb)
            for (const json& e : *mb) bk.insert(em_key(s, e));
        const std::set<std::string> b_own = bk;
        if (xb && xb->is_array())
            for (const json& e : *xb) bk.insert(em_key(s, e));
        json out = json::array(), rm = json::array();
        if (ma)
            for (const json& e : *ma) {
                const std::string key = em_key(s, e);
                ak.insert(key);
                if (!bk.count(key)) out.push_back(e);
            }
        if (mb)
            for (const json& e : *mb) out.push_back(e);
        if (xb && xb->is_array())
            for (const json& e : *xb) {
                const std::string key = em_key(s, e);
                if (!b_own.count(key) && gone.insert(key).second) rm.push_back(e);
            }
        if (xa && xa->is_array())
            for (const json& e : *xa) {
                const std::string key = em_key(s, e);
                if (!bk.count(key) && !ak.count(key) && gone.insert(key).second) rm.push_back(e);
            }
        if (!out.empty()) r[s] = out;
        if (!rm.empty()) removed[s] = rm;
    }
    if (!removed.empty()) r["removed"] = removed;
    return r;
}

bool em_empty(const json& mod) {
    if (!mod.is_object()) return true;
    for (auto it = mod.begin(); it != mod.end(); ++it) {
        const EmKind k = em_kind_of(it.key(), {&mod});
        if (k == EM_TOP) continue;
        if (k == EM_WHOLE || !it.value().empty()) return false;
    }
    if (const json* rm = em_sec(mod, "removed"); rm && rm->is_object())
        for (auto it = rm->begin(); it != rm->end(); ++it) {
            if (em_kind(it.key()) == EM_TOP) continue;
            if (em_whole_gone(&it.value()) || (it.value().is_array() && !it.value().empty())) return false;
        }
    return true;
}

json em_canon(const json& v) {
    if (v.is_object()) {
        json r = json::object();
        for (auto it = v.begin(); it != v.end(); ++it) r[it.key()] = em_canon(it.value());
        return r;
    }
    if (!v.is_array()) return v;
    std::vector<std::pair<std::string, json>> e;
    e.reserve(v.size());
    for (const json& x : v) {
        json c = em_canon(x);
        std::string k = c.dump();
        e.emplace_back(std::move(k), std::move(c));
    }
    std::sort(e.begin(), e.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    json r = json::array();
    for (auto& x : e) r.push_back(std::move(x.second));
    return r;
}

std::string em_summary(const json& mod) {
    if (!mod.is_object()) return std::string();
    auto count = [](const json& v) { return v.is_array() || v.is_object() ? (int)v.size() : 1; };
    std::string a, b;
    for (auto it = mod.begin(); it != mod.end(); ++it) {
        if (em_kind(it.key()) == EM_TOP) continue;
        a += strfmt("%s%s %d", a.empty() ? "" : ", ", it.key().c_str(), count(it.value()));
    }
    if (const json* rm = em_sec(mod, "removed"); rm && rm->is_object())
        for (auto it = rm->begin(); it != rm->end(); ++it) {
            if (em_kind(it.key()) == EM_TOP) continue;
            b += strfmt("%s%s %s", b.empty() ? "" : ", ", it.key().c_str(),
                        it.value().is_array() ? std::to_string(it.value().size()).c_str() : "whole");
        }
    return a + (!a.empty() && !b.empty() ? "; " : "") + (b.empty() ? std::string() : "removed: " + b);
}

bool em_read(const fs::path& f, json& mod, std::string* err) {
    Bytes b;
    if (!read_file(f, b)) {
        if (err) *err = "cannot read " + path_u8(f);
        return false;
    }
    try {
        mod = json::parse(b.begin(), b.end());
    } catch (const std::exception& x) {
        if (err) *err = std::string("not JSON: ") + x.what();
        return false;
    }
    const json* fm = em_sec(mod, "format");
    if (!mod.is_object() || !fm || !fm->is_string() || fm->get<std::string>() != kEditMeshFormat) {
        if (err) *err = std::string("not a file of mesh edits (format ") + kEditMeshFormat + ")";
        return false;
    }
    return true;
}

bool em_write(const fs::path& f, const json& mod, std::string& err) {
    if (!write_text(f, mod.dump(1) + "\n", WF_DISK | WF_WHOLE)) {   // (S182) the game reads it: whole or none
        err = "cannot write " + path_u8(f);
        return false;
    }
    return true;
}

}  // namespace dc
