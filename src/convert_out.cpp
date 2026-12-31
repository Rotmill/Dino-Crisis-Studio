// 07.12.2026 (S109): out of convert.cpp - convert_out.h
#include "convert_out.h"

#include <algorithm>
#include <cstring>

namespace dc {

uint32_t align2k(uint32_t v) { return (v + 2047u) & ~2047u; }

// Блок с новым содержимым (plain - распакованный вид) на место записи entry. ⭐ Каждый блок занимает СТОЛЬКО ЖЕ секторов,
// сколько на диске: загрузчик игры другую раскладку не принимает (05.10.2026, титул: блок на 2 сектора короче - в RAM нули,
// экран чёрный; в прежних секторах - цел). LZSS короче - добиваем литералами (lzss_encode_min), длиннее - «не влезает».
bool rebuild_container(const Bytes& orig, const std::vector<DatEntry>& ents, int entry, const Bytes& plain, uint32_t limit,
                       Bytes& out, std::string& err, bool grow_last) {
    const bool may_grow = grow_last && entry == (int)ents.size() - 1;
    std::vector<Bytes> data(ents.size());
    for (size_t i = 0; i < ents.size(); i++) {
        if ((int)i != entry) data[i].assign(orig.begin() + ents[i].offset, orig.begin() + ents[i].offset + ents[i].size);
    }
    const uint32_t sectors = (ents[entry].size + 2047u) / 2048u;
    if (ents[entry].type == 7 || ents[entry].type == 8) {
        Bytes enc = lzss_encode(plain.data(), plain.size());
        const bool grown = enc.size() > sectors * 2048u;
        if (grown && !may_grow) {
            err = strfmt("the packed block is %u bytes, the game has room for %u (%u sectors)", (unsigned)enc.size(), sectors * 2048u, sectors);
            return false;
        }
        if (!grown && (enc.size() + 2047u) / 2048u < sectors)   // (S155) the parse just made, not packed again
            enc = lzss_encode_min(plain.data(), plain.size(), (sectors - 1) * 2048u + 1, &enc);
        Bytes check;
        if (!lzss_decode(enc.data(), enc.size(), check) || check != plain || (!grown && (enc.size() + 2047u) / 2048u != sectors)) {
            err = "internal error: packing check failed";
            return false;
        }
        data[entry] = std::move(enc);
    } else {
        // 15.11.2026 (S64, the player's ST50B: its room block is plain - type 0, the file's last block; a piece put into the room
        // moved the room's script to the block's end, 102 -> 107 sectors): the last block may grow as a packed one does (Dino
        // Crisis ME reads the file from mods; the caller checks the room's RAM); shorter, or not the last one - as before
        const uint32_t need = (uint32_t)((plain.size() + 2047u) / 2048u);
        if (need != sectors && !(may_grow && need > sectors)) {
            err = strfmt("the block is %u bytes, it must stay within %u sectors", (unsigned)plain.size(), sectors);
            return false;
        }
        data[entry] = plain;
    }
    uint32_t t = 0x800;
    for (auto& d : data) t = align2k(t + (uint32_t)d.size());
    if (t > limit && !may_grow) {
        err = strfmt("the file would be %u bytes, the game has room for %u", t, limit);
        return false;
    }
    out.assign(orig.begin(), orig.begin() + std::min<size_t>(0x800, orig.size()));
    out.resize(0x800, 0);
    for (size_t i = 0; i < ents.size(); i++) put32(&out[i * 16 + 4], (uint32_t)data[i].size());
    for (auto& d : data) {
        out.insert(out.end(), d.begin(), d.end());
        out.resize(align2k((uint32_t)out.size()), 0);
    }
    return true;
}

bool load_json(const fs::path& p, json& j, std::string& err) {
    Bytes b;
    if (!read_file(p, b)) { err = "cannot read"; return false; }
    try {
        j = json::parse(b.begin(), b.end());
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

// путь от папки base через «/» (так его пишут списки index.txt)
std::string rel_to(const fs::path& p, const fs::path& base) {
    std::error_code ec;
    std::string r = path_u8(fs::relative(p, base, ec));
    if (ec || r.empty()) r = path_u8(p);
    for (auto& ch : r) if (ch == '\\') ch = '/';
    return r;
}

// ---------------------------------------------------------------- свой прежний вывод
// Метка собранного файла - mods\<папка>\.dcme\<ИМЯ>.json (sha1 вывода): родной файл игрока в mods (без метки или с чужим
// sha1) - основа сборки, наш прежний - пересобирается с диска. Прежнее место метки (до 06.10) - <папка правок>\.dcme_built.json.
fs::path built_marker(const fs::path& out) { return out.parent_path() / ".dcme" / u8path(path_u8(out.filename()) + ".json"); }

bool marker_ours(const fs::path& out, const fs::path& old_marker) {
    if (!fs::exists(out)) return false;
    Bytes cur;
    read_file(out, cur);
    const std::string h = sha1_hex(cur.data(), cur.size());
    json mk;
    std::string e;
    const fs::path m = built_marker(out);
    if (fs::exists(m) && load_json(m, mk, e) && mk.value("output_sha1", "") == h) return true;
    return !old_marker.empty() && fs::exists(old_marker) && load_json(old_marker, mk, e) && mk.value("output_sha1", "") == h;
}

void write_marker(const fs::path& out, const json& mk, const fs::path& old_marker) {
    std::error_code ec;
    const fs::path m = built_marker(out);
    fs::create_directories(m.parent_path(), ec);
    write_text(m, mk.dump(1));
    if (!old_marker.empty()) fs::remove(old_marker, ec);
}

// 02.11.2026: родной файл игрока, поверх которого лёг наш вывод, - копией в mods\<папка>\.dcme\<ИМЯ>.base: основа следующих
// сборок (иначе со второй сборки основой стал бы диск и правки игрока пропали), вернётся на место, когда правок не останется
fs::path player_base(const fs::path& out) { return out.parent_path() / ".dcme" / u8path(path_u8(out.filename()) + ".base"); }

void drop_output(const fs::path& out, const fs::path& old_marker) {
    std::error_code ec;
    const fs::path pb = player_base(out);
    if (fs::exists(pb, ec)) {   // под выводом лежал родной файл игрока - вернуть его
        fs::rename(pb, out, ec);
        if (ec) return;   // не вышло - вывод, метка и копия как были, следующая сборка попробует снова
    } else {
        fs::remove(out, ec);
    }
    fs::remove(built_marker(out), ec);
    fs::remove(built_edits(out), ec);   // (S158) a room's edit as "what to change"
    if (!old_marker.empty()) fs::remove(old_marker, ec);
}

// правки ничего не меняют: наш прежний вывод убрать (под ним - родной файл игрока: вернуть), родной файл игрока не трогать
void drop_unchanged(const fs::path& out, const fs::path& old_marker, bool base_mods) {
    if (fs::exists(out) && (!base_mods || fs::exists(player_base(out)))) drop_output(out, old_marker);
}

// перед записью вывода: родной файл игрока на его месте - в копию (наш прежний вывод не копируется)
bool keep_player_file(const DiscFile& f, const fs::path& out, const fs::path& old_marker, ConvertReport& rep) {
    if (!fs::exists(out) || marker_ours(out, old_marker)) return true;
    std::error_code ec;
    const fs::path pb = player_base(out);
    fs::create_directories(pb.parent_path(), ec);
    fs::copy_file(out, pb, fs::copy_options::overwrite_existing, ec);
    if (!ec) return true;
    rep.errors++;
    rep.lines.push_back(f.name + ": cannot keep a copy of the file in mods, so it is not built over: " + path_u8(pb));
    return false;
}

// основа сборки: свой родной файл игрока в mods (если он не наш прежний вывод; наш лёг поверх родного - копия родного),
// иначе файл с диска
bool load_base(Disc& d, const DiscFile& f, const fs::path& out, const fs::path& old_marker, Bytes& orig, bool& base_mods,
               ConvertReport& rep) {
    orig.clear();
    base_mods = false;
    std::error_code ec;
    const fs::path pb = player_base(out);
    if (fs::exists(out) && !marker_ours(out, old_marker)) {
        read_file(out, orig);
        base_mods = true;
        fs::remove(pb, ec);   // копия прежнего родного файла: игрок положил новый
    } else if (fs::exists(pb)) {
        if (!fs::exists(out)) {
            fs::remove(pb, ec);   // вывод игрок убрал сам - копия больше не основа
        } else if (!read_file(pb, orig)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": cannot read the kept copy of the file in mods: " + path_u8(pb));
            return false;
        } else {
            base_mods = true;
        }
    }
    if (orig.empty() && !d.read_file(f, orig)) { rep.errors++; rep.lines.push_back(f.name + ": cannot read the disc file"); return false; }
    return true;
}

// ---------------------------------------------------------------- the disc of a build, a room's edit as "what to change"
// 16.12.2026 (S158, versions stage 2 - the player: "Teach the studio to work with other versions of the game, so that mods are
// universal for any version"; the plan: a mod remembers the disc it was made on, beside each room the studio writes its edit as
// "what to change" in the installer's transplant format, no file of the game in it). The game's side (stage 3, the main session):
// a room of a package made on another disc carried onto the player's disc (room_transplant.py transplant(B, M, V): B - the base
// block, rebuilt from the room file of the package M by "back"; V - the same room on his disc)
void mark_disc(json& mk, const Disc& d) {
    if (!d.version_id.empty()) mk["disc"] = d.version_id;
}

fs::path built_edits(const fs::path& out) { return out.parent_path() / ".dcme" / u8path(path_u8(out.filename()) + ".edits.json"); }

namespace {

const char* const kEditsMaker = "DC ME Studio S158";   // what an edit holds changes - another (room_edits_fresh writes it anew)

// a piece of a block made of another (room_transplant.py make_delta): 'C' a piece of the base (a - its offset, n - its length),
// 'A' bytes of its own, 'F' a run of one byte (a - the byte, n - how many)
struct DeltaOp {
    char k = 'A';
    uint32_t a = 0, n = 0;
    Bytes own;
};

// every 8 bytes of a block, by their bytes, then by their place: make_delta's look-up of a piece, own_clean's of a window
struct SeedIdx {
    std::vector<std::pair<uint64_t, uint32_t>> v;
    explicit SeedIdx(const Bytes& b) {
        if (b.size() < 8) return;
        v.reserve(b.size() - 7);
        for (size_t i = 0; i + 8 <= b.size(); i++) {
            uint64_t k;
            memcpy(&k, &b[i], 8);
            v.push_back({k, (uint32_t)i});
        }
        std::sort(v.begin(), v.end());
    }
    std::pair<size_t, size_t> of(uint64_t k) const {
        const auto lo = std::lower_bound(v.begin(), v.end(), std::make_pair(k, (uint32_t)0));
        const auto hi = std::upper_bound(lo, v.end(), std::make_pair(k, (uint32_t)0xFFFFFFFFu));
        return {(size_t)(lo - v.begin()), (size_t)(hi - v.begin())};
    }
};

size_t common_at(const Bytes& a, size_t i, const Bytes& b, size_t j) {
    const size_t n = std::min(a.size() - i, b.size() - j);
    size_t m = 0;
    while (m + 8 <= n && !memcmp(&a[i + m], &b[j + m], 8)) m += 8;
    while (m < n && a[i + m] == b[j + m]) m++;
    return m;
}

// target as pieces of base - room_transplant.py make_delta, op for op (SEED 8, FILL_MIN 12, 16 places a seed): the place after the
// last piece first, then a run of one byte, then the seed's places (the first one that gives the longest piece); a piece reaches
// back over the own bytes before it that the base has before it too
std::vector<DeltaOp> make_delta(const Bytes& base, const SeedIdx& idx, const Bytes& target) {
    const size_t SEED = 8, FILL_MIN = 12, CAP = 16;
    std::vector<DeltaOp> ops;
    Bytes add;
    auto flush = [&]() {
        if (add.empty()) return;
        DeltaOp o;
        o.k = 'A';
        o.own.swap(add);
        ops.push_back(std::move(o));
        add.clear();
    };
    const size_t n = target.size(), nb = base.size();
    size_t p = 0, expect = 0;
    while (p < n) {
        size_t q = 0, ln = 0;
        const bool key = p + SEED <= n;
        if (key && expect + SEED <= nb && !memcmp(&base[expect], &target[p], SEED)) {
            q = expect;
            ln = common_at(base, expect, target, p);
        }
        if (ln < SEED && p + FILL_MIN <= n) {
            size_t r = 1;
            while (r < FILL_MIN && target[p + r] == target[p]) r++;
            if (r == FILL_MIN) {
                while (p + r < n && target[p + r] == target[p]) r++;
                flush();
                DeltaOp o;
                o.k = 'F';
                o.a = target[p];
                o.n = (uint32_t)r;
                ops.push_back(std::move(o));
                p += r;
                expect += r;
                continue;
            }
        }
        if (ln < SEED && key) {
            uint64_t k;
            memcpy(&k, &target[p], 8);
            const auto r = idx.of(k);
            for (size_t t = r.first; t < r.second && t < r.first + CAP; t++) {
                const size_t x = idx.v[t].second;
                const size_t m = common_at(base, x, target, p);
                if (m > ln) {
                    q = x;
                    ln = m;
                }
            }
        }
        if (ln >= SEED) {
            size_t back = 0;
            while (back < add.size() && q > back && base[q - back - 1] == add[add.size() - 1 - back]) back++;
            if (back) add.resize(add.size() - back);
            flush();
            if (!ops.empty() && ops.back().k == 'C' && (size_t)ops.back().a + ops.back().n == q - back) {
                ops.back().n += (uint32_t)(ln + back);
            } else {
                DeltaOp o;
                o.k = 'C';
                o.a = (uint32_t)(q - back);
                o.n = (uint32_t)(ln + back);
                ops.push_back(std::move(o));
            }
            p += ln;
            expect = q + ln;
        } else {
            add.push_back(target[p]);
            p++;
            expect++;
        }
    }
    flush();
    return ops;
}

bool apply_delta(const Bytes& base, const std::vector<DeltaOp>& ops, Bytes& out) {
    out.clear();
    for (const DeltaOp& o : ops) {
        if (o.k == 'C') {
            if ((size_t)o.a + o.n > base.size()) return false;
            out.insert(out.end(), base.begin() + o.a, base.begin() + o.a + o.n);
        } else if (o.k == 'F') {
            out.insert(out.end(), (size_t)o.n, (uint8_t)o.a);
        } else {
            out.insert(out.end(), o.own.begin(), o.own.end());
        }
    }
    return true;
}

// no 16 bytes in a row of the edit's own bytes are a piece of the base block - a number among zeros is no piece of anything
// (make_room_edits.py own_is_clean): the description holds no piece of the game
bool own_clean(const std::vector<DeltaOp>& ops, const Bytes& base, const SeedIdx& idx) {
    for (const DeltaOp& o : ops) {
        if (o.k != 'A') continue;
        for (size_t i = 0; i + 16 <= o.own.size(); i++) {
            const uint8_t* w = &o.own[i];
            if (std::count(w, w + 16, (uint8_t)0) > 10) continue;
            uint64_t k;
            memcpy(&k, w, 8);
            const auto r = idx.of(k);
            for (size_t t = r.first; t < r.second; t++) {
                const size_t x = idx.v[t].second;
                if (x + 16 <= base.size() && !memcmp(&base[x], w, 16)) return false;
            }
        }
    }
    return true;
}

std::string hex_of(const uint8_t* p, size_t n) {
    static const char* const k = "0123456789abcdef";
    std::string s(n * 2, '0');
    for (size_t i = 0; i < n; i++) {
        s[2 * i] = k[p[i] >> 4];
        s[2 * i + 1] = k[p[i] & 15];
    }
    return s;
}

json ops_json(const std::vector<DeltaOp>& ops) {   // as make_room_edits.py ops_json: ["C", at, n], ["A", hex], ["F", byte, n]
    json a = json::array();
    for (const DeltaOp& o : ops) {
        json x = json::array();
        x.push_back(std::string(1, o.k));
        if (o.k == 'A') {
            x.push_back(hex_of(o.own.data(), o.own.size()));
        } else {
            x.push_back(o.a);
            x.push_back(o.n);
        }
        a.push_back(std::move(x));
    }
    return a;
}

}  // namespace

bool room_edits_fresh(const fs::path& out, const std::string& key, const std::string& disc) {
    std::error_code ec;
    const fs::path p = built_edits(out);
    if (!fs::is_regular_file(p, ec)) return false;
    json j;
    std::string e;
    if (!load_json(p, j, e) || !j.is_object()) return false;
    try {
        return j.value("pack_key", std::string()) == key && j.value("made_by", std::string()) == kEditsMaker &&
               j.contains("made_on") && j["made_on"].is_object() && j["made_on"].value("disc", std::string()) == disc;
    } catch (...) {
        return false;
    }
}

bool room_edits_write(const fs::path& out, const RoomEdits& e, std::string& err) {
    if (!e.base_file || !e.base_block || !e.block) {
        err = "nothing to describe";
        return false;
    }
    const Bytes& pb = *e.base_block;
    const Bytes& pm = *e.block;
    const SeedIdx ib(pb), im(pm);
    const std::vector<DeltaOp> fwd = make_delta(pb, ib, pm), back = make_delta(pm, im, pb);
    Bytes chk;
    if (!apply_delta(pb, fwd, chk) || chk != pm) {
        err = "its pieces do not give the room block built";
        return false;
    }
    if (!apply_delta(pm, back, chk) || chk != pb) {
        err = "its pieces back do not give the base room block";
        return false;
    }
    json b0 = json::object();
    b0["len"] = pb.size();
    b0["sha1"] = sha1_hex(pb.data(), pb.size());
    b0["file_sha1"] = sha1_hex(e.base_file->data(), e.base_file->size());
    b0["out_len"] = pm.size();
    b0["out_sha1"] = sha1_hex(pm.data(), pm.size());
    b0["out_file_sha1"] = e.out_file_sha1;
    b0["ops"] = 0;
    json bases = json::array(), opsl = json::array();
    bases.push_back(std::move(b0));
    opsl.push_back(ops_json(fwd));
    json j = json::object();
    j["format"] = "dc-room-edits-2";
    j["room"] = e.room;
    j["made_by"] = kEditsMaker;
    j["made_on"] = json{{"disc", e.disc}, {"name", e.disc_name}};
    j["base"] = e.base;
    j["pack_key"] = e.key;
    j["bases"] = std::move(bases);
    j["ops"] = std::move(opsl);
    j["back"] = ops_json(back);
    j["other_blocks"] = e.other_blocks;
    j["ours"] = e.ours;
    j["own_clean"] = own_clean(fwd, pb, ib);
    // the block kept its length and nothing else of the file changed: the runs where they differ and the hash of the block up to
    // the last of them - for a disc nobody knows (room_edits.py "by its start")
    if (pb.size() == pm.size() && pb != pm && e.other_blocks.empty() && !e.ours) {
        json runs = json::array();
        size_t last = 0;
        for (size_t i = 0; i < pb.size();) {
            if (pb[i] == pm[i]) {
                i++;
                continue;
            }
            size_t k = i;
            while (k < pb.size() && pb[k] != pm[k]) k++;
            json r = json::array();
            r.push_back(i);
            r.push_back(hex_of(&pm[i], k - i));
            runs.push_back(std::move(r));
            last = k;
            i = k;
        }
        j["inplace"] = json{{"prefix", last}, {"prefix_sha1", sha1_hex(pb.data(), last)}, {"runs", runs}};
    }
    std::error_code ec;
    const fs::path p = built_edits(out);
    fs::create_directories(p.parent_path(), ec);
    if (!write_text(p, j.dump(1))) {
        err = "cannot write " + path_u8(p);
        return false;
    }
    return true;
}

}  // namespace dc
