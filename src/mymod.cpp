// My mod - see mymod.h. A row is what the game (or the build) takes from one place of the mod's folder, by the rules of the
// places it reads (dc_mods.c, convert.cpp, mods_scan.cpp, modcheck.cpp): a room's parts (rooms\<ROOM>\texts.json ...), its camera
// collision (collision\<its name>.obj), its model and scene motions, models of the catalog (characters\regina ...), textures
// tp*.png with other pixels than the game's, screen and item pictures, sounds and movies (a WAV or an MP4 where the game looks),
// the tables and the program's texts (other\...), whole files of the game (<kind>\<NAME>, not the build's own output nor a copy
// of the disc's) and your own files the build goes over (.dcme\<NAME>.base). Files nothing reads are not rows (the mod check says
// what they are).
#include "mymod.h"

#include <algorithm>
#include <chrono>
#include <map>

#include "camcoll.h"
#include "convert.h"
#include "export.h"
#include "faces.h"
#include "gltf.h"
#include "iface_map.h"
#include "library.h"
#include "modcheck.h"
#include "mods_view.h"
#include "packs.h"

namespace dc {

const char* mm_group_name(int g) {
    static const char* const n[MMG_COUNT] = {"Rooms", "Models", "Textures", "Pictures", "Sounds", "Movies", "Tables and texts", "Whole files"};
    return g >= 0 && g < MMG_COUNT ? n[g] : "";
}

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

uint64_t fnv(uint64_t h, const std::string& s) {
    for (unsigned char c : s) { h ^= c; h *= 0x100000001B3ull; }
    h ^= 0xFF;   // the end of a string
    h *= 0x100000001B3ull;
    return h;
}

// the folders the game reads at the top of a mod (modcheck.cpp known_top)
bool known_top(const std::string& t) {
    static const char* const k[] = {"characters", "weapons", "items", "rooms", "doors", "screens", "movie", "videos",
                                    "sound", "sounds", "textures", "collision", "other"};
    for (const char* x : k) if (t == x) return true;
    return false;
}

// names nothing reads (modcheck.cpp junk_name)
bool junk_name(const std::string& name) {
    const std::string n = lower(name);
    if (n == "thumbs.db" || n == "ehthumbs.db" || n == "desktop.ini") return true;
    if (!n.empty() && (n[0] == '.' || n.back() == '~')) return true;
    const size_t dot = n.rfind('.');
    const std::string e = dot == std::string::npos ? std::string() : n.substr(dot);
    static const char* const x[] = {".bak", ".tmp", ".temp", ".part", ".crdownload", ".zip", ".rar", ".7z", ".lnk", ".url"};
    for (const char* s : x) if (e == s) return true;
    return e.size() == 7 && e.compare(0, 6, ".blend") == 0 && isdigit((unsigned char)e[6]);
}

// the V3 folder of a file of the game (mods_scan.cpp old_cat, dc_mods.c old_cat_of)
std::string old_cat(const DiscFile& f) {
    const std::string& n = f.name;
    if (f.dir == "/PSX/MOVIE/") return "videos";
    if (f.dir == "/PSX/DATA_XA/") return "sounds\\speech";
    if (f.dir != "/PSX/DATA/" || n.size() < 3) return std::string();
    if (n[0] == 'M' && (n[1] == 'E' || n[1] == 'F') && isxdigit((unsigned char)n[2])) return "sounds\\effects";
    if (n[0] == 'M' && n[2] == '_') return "sounds\\stage";
    return std::string();
}

bool model_ext(const std::string& e) { return e == ".GLTF" || e == ".GLB" || e == ".FBX" || e == ".OBJ"; }

struct F {
    fs::path p;
    std::string slash;               // from the root with '/'
    std::vector<std::string> parts;  // its folders and its name, as they are
    std::vector<std::string> low;    // the same, lower case
    std::string ext;                 // upper case with the dot
    uint64_t size = 0;
    long long t = 0;
};

// a build's output: its mark (<folder>\.dcme\<NAME>.json, before 06.10 <folder>\<STEM>\.dcme_built.json) has its sha1
bool build_output(const F& f) {
    const fs::path dir = f.p.parent_path();
    const std::string nm = path_u8(f.p.filename());
    std::error_code ec;
    std::string want;
    for (const fs::path& m : {dir / ".dcme" / u8path(nm + ".json"), dir / u8path(path_u8(f.p.stem())) / ".dcme_built.json"}) {
        if (!fs::is_regular_file(m, ec)) continue;
        Bytes b;
        if (!read_file(m, b)) continue;
        const json j = json::parse(b.begin(), b.end(), nullptr, false);
        if (j.is_object() && j.count("output_sha1") && j["output_sha1"].is_string()) { want = j["output_sha1"].get<std::string>(); break; }
    }
    if (want.empty()) return false;
    Bytes cur;
    return read_file(f.p, cur) && sha1_hex(cur.data(), cur.size()) == want;
}

}  // namespace

std::shared_ptr<MmLook> mm_look(Disc& d, const Library& lib, const MmIn& in, std::shared_ptr<const MmCheck>& check,
                                const std::atomic<bool>* cancel, std::atomic<int>* stage) {
    const auto t0 = std::chrono::steady_clock::now();
    auto stopped = [&] { return cancel && cancel->load(); };
    auto look = std::make_shared<MmLook>();
    look->root = in.root;
    const fs::path& root = in.root;
    auto done = [&] {
        look->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return look;
    };
    std::error_code ec;
    if (stage) *stage = 1;
    if (!fs::is_directory(root, ec)) { check = in.check; return done(); }   // nothing saved yet
    // ---- the walk: the folders the game reads, to the depth it reads (sound\se\<group>\<FILE>\NNN.wav)
    std::vector<F> files;
    const bool pack = fs::is_regular_file(root / "mod.json", ec);
    {
        auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (stopped()) return nullptr;
            std::error_code e2;
            const fs::path p = it->path();
            const std::string nm = path_u8(p.filename());
            const int dep = it.depth();
            if (it->is_directory(e2)) {
                // the top: folders the game does not read, the cheat packs (_cheats), packages in mods (their own rows)
                if (dep == 0 && (!known_top(lower(nm)) || (!pack && pack_folder(p)))) it.disable_recursion_pending();
                else if (nm == ".dcme") {}   // the build's marks: your own files under it (.base) are rows
                else if (!nm.empty() && nm[0] == '.') it.disable_recursion_pending();
                else if (dep >= 4) it.disable_recursion_pending();
                continue;
            }
            if (dep == 0 || !it->is_regular_file(e2)) continue;   // the top: mod.json, readme.txt, names.txt... (not the game's)
            if (junk_name(nm) || upper(nm) == "INDEX.TXT") continue;   // the lists the build writes
            F f;
            f.p = p;
            const fs::path r = p.lexically_relative(root);
            for (auto& c : r) {
                f.parts.push_back(path_u8(c));
                f.low.push_back(lower(f.parts.back()));
            }
            f.slash = path_u8(r);
            std::replace(f.slash.begin(), f.slash.end(), '\\', '/');
            f.ext = upper(path_u8(p.extension()));
            f.size = it->file_size(e2);
            f.t = (long long)it->last_write_time(e2).time_since_epoch().count();
            files.push_back(std::move(f));
        }
    }
    std::sort(files.begin(), files.end(), [](const F& a, const F& b) { return lower(a.slash) < lower(b.slash); });
    look->files = (int)files.size();
    // ---- whole files of the game: <kind>\<NAME> of its kind (or its V3 folder), a data file no bigger than its sectors (a room
    // may be bigger), a stream of whole raw sectors (mods_scan.cpp, dc_mods.c mod_open)
    auto whole_of = [&](const F& f) -> const DiscFile* {
        if (f.parts.size() < 2 || f.parts.size() > 3) return nullptr;
        const DiscFile* df = d.find(f.parts.back());
        if (!df || df->cat.empty()) return nullptr;
        std::string folder = f.low[0];
        if (f.parts.size() == 3) folder += "\\" + f.low[1];
        if (folder != lower(df->cat) && folder != lower(old_cat(*df))) return nullptr;
        const uint64_t sz = f.size;
        const bool ok = df->stream ? (sz == (uint64_t)df->nsec * 2352u || sz == (uint64_t)df->nsec * 2336u)
                                   : (sz > 0 && (sz <= (uint64_t)df->nsec * 2048u || df->cat == "rooms"));
        return ok ? df : nullptr;
    };
    // ---- the keys: every file (the rows), and the files the check is for (pictures, whole files)
    uint64_t lkey = fnv(0xCBF29CE484222325ull, path_u8(root)), ckey = lkey;
    bool need = false;
    std::vector<const DiscFile*> whole(files.size(), nullptr);
    for (size_t i = 0; i < files.size(); i++) {
        const F& f = files[i];
        const std::string row = f.slash + strfmt("|%llu|%lld", (unsigned long long)f.size, f.t);
        lkey = fnv(lkey, row);
        whole[i] = whole_of(f);
        const bool pic = f.ext == ".PNG" && f.parts.size() == 3;
        if (pic || whole[i]) {
            ckey = fnv(ckey, row);
            need = true;
        }
    }
    look->key = lkey;
    // ---- the check: a build's (stamped now), the last one (the same files), none needed, or a new one
    std::shared_ptr<const MmCheck> chk;
    if (in.check && in.check->root == root && (in.check->key == 0 || in.check->key == ckey)) {
        if (in.check->key == 0) {
            auto c = std::make_shared<MmCheck>(*in.check);
            c->key = ckey;
            chk = c;
        } else chk = in.check;
    }
    if (in.last && in.last->root == root && in.last->key == lkey && in.last->err.empty() && chk) {   // nothing changed
        look->rows = in.last->rows;
        check = chk;
        return done();
    }
    if (!chk) {
        auto c = std::make_shared<MmCheck>();
        c->root = root;
        c->key = ckey;
        if (need) {
            if (stage) *stage = 2;
            CheckReport rep;
            mod_check(d, lib, root, in.source, rep, cancel);
            if (stopped()) return nullptr;
            c->game = std::move(rep.game_paths);
            c->tex = std::move(rep.tex_paths);
            c->pic = std::move(rep.pic_paths);
            look->checked = true;
        }
        chk = c;
    }
    check = chk;
    if (stage) *stage = 3;
    // ---- what the disc and the catalog say
    auto actor_of = [&](const std::string& id) -> const LibActor* {
        const std::string l = lower(id);
        for (auto& a : lib.actors) if (lower(a.id) == l) return &a;
        return nullptr;
    };
    auto mesh_of = [&](const std::string& cat, const std::string& id) -> const LibMesh* {
        const std::string l = lower(id);
        for (auto& m : lib.meshes) if (m.cat == cat && lower(m.id) == l) return &m;
        return nullptr;
    };
    auto room_of = [&](const std::string& stem) -> const DiscFile* {
        const DiscFile* df = d.find(upper(stem) + ".DAT");
        return df && df->cat == "rooms" ? df : nullptr;
    };
    std::map<std::string, const DiscFile*> by_stem;   // "cat|STEM" (a .DAT, a .XAS, a movie) -> the file
    std::map<std::string, const DiscFile*> se_of;     // "group|STEM" -> the .DAT whose samples sound\se\<group>\<STEM> holds
    for (auto& df : d.files) {
        if (df.cat.empty()) continue;
        const std::string x = upper(path_u8(u8path(df.name).extension()));
        if (df.cat == "movie") by_stem.emplace("movie|" + upper(df.stem), &df);
        else if (x == ".XAS" && (df.cat == "sound\\voice" || df.cat == "sound\\se")) by_stem.emplace(df.cat + "|" + upper(df.stem), &df);
        else if (x == ".DAT" && !df.stream) {
            by_stem.emplace(df.cat + "|" + upper(df.stem), &df);
            se_of.emplace(se_group(df) + "|" + upper(df.stem), &df);
        }
    }
    auto stem_file = [&](const std::string& cat, const std::string& stem) -> const DiscFile* {
        auto it = by_stem.find(cat + "|" + upper(stem));
        return it == by_stem.end() ? nullptr : it->second;
    };
    const DiscFile* exe = d.find("SLUS_009.22");
    // the camera collision's names (camcoll.h cc_names; no library: <ROOM>_C.obj, <ROOM>.obj) -> the room
    std::map<std::string, const DiscFile*> cc_room;
    {
        std::error_code e2;
        if (fs::is_directory(root / "collision", e2))
            for (auto& df : d.files) {
                if (df.cat != "rooms" || upper(path_u8(u8path(df.name).extension())) != ".DAT") continue;
                std::vector<std::string> nm = cc_names(in.manifest, df.stem);
                if (nm.empty() && in.manifest.empty()) nm = {df.stem + "_C.obj", df.stem + ".obj"};
                for (auto& n : nm) cc_room.emplace(lower(n), &df);
            }
    }
    // ---- the rows
    std::vector<MmRow> rows;
    std::map<std::string, size_t> at;   // one row of many files (footsteps, camera collision, a model, scene motions)
    auto row = [&](const std::string& key, bool& fresh) -> MmRow& {
        auto it = at.find(key);
        fresh = it == at.end();
        if (!fresh) return rows[it->second];
        at[key] = rows.size();
        rows.emplace_back();
        return rows.back();
    };
    std::set<std::string> model_dirs;   // the folders whose models are rows (lower case, '/')
    // a folder of models: the models the game takes there (mods_view.h mv_models_in: not an untouched export)
    auto models_row = [&](const F& f, int kind, const DiscFile* df, int a, int b, const std::string& group_dir) {
        const fs::path dir = f.p.parent_path();
        const std::string key = lower(group_dir);
        if (!model_dirs.insert(key).second) return;
        const std::string id = path_u8(dir.filename());
        std::vector<fs::path> v = mv_models_in(dir, id);
        if (kind == MMK_ROOM_MODEL)   // a view of collision.json the export writes (the game and the build read the .json)
            v.erase(std::remove_if(v.begin(), v.end(), [](const fs::path& p) { return lower(path_u8(p.filename())) == "collision.obj"; }), v.end());
        if (v.empty()) return;
        bool fresh = false;
        MmRow& r = row("M|" + key, fresh);
        r.group = kind == MMK_ROOM_MODEL ? MMG_ROOMS : MMG_MODELS;
        r.kind = kind;
        r.f = df;
        r.a = a;
        r.b = b;
        r.id = id;
        r.dir = dir;
        r.files = v;
        std::string fl = path_u8(v[0].filename());
        if (v.size() > 1) fl += strfmt(" and %d more", (int)v.size() - 1);
        if (kind == MMK_ROOM_MODEL) {
            r.path = {df->stem};
            r.label = "Room model";
            r.hint = fl;
        } else {
            r.label = group_dir;
            std::replace(r.label.begin(), r.label.end(), '/', '\\');
            r.hint = fl + (v.size() > 1 ? " (the game takes the first)" : "");
        }
    };
    for (size_t i = 0; i < files.size(); i++) {
        if (stopped()) return nullptr;
        const F& f = files[i];
        const size_t n = f.parts.size();
        const std::string& top = f.low[0];
        const std::string name = f.parts.back(), lname = f.low.back();
        bool fresh = false;
        // ---- your own file the build goes over: <kind>\.dcme\<NAME>.base
        if (n >= 3 && f.low[n - 2] == ".dcme") {
            if (lname.size() <= 5 || lname.compare(lname.size() - 5, 5, ".base") != 0) continue;
            std::string folder;
            for (size_t k = 0; k + 2 < n; k++) folder += (k ? "\\" : "") + f.low[k];
            const std::string nm = name.substr(0, name.size() - 5);
            const DiscFile* df = d.find(nm);
            if (!df || (folder != lower(df->cat) && folder != lower(old_cat(*df)))) continue;
            MmRow& r = row("B|" + f.slash, fresh);
            r.group = MMG_FILES;
            r.kind = MMK_BASE;
            r.f = df;
            r.label = folder + "\\" + df->name;
            r.hint = "your own file: the build goes over it";
            r.build = true;
            r.files = {f.p};
            continue;
        }
        bool inside_dcme = false;
        for (auto& c : f.low) inside_dcme = inside_dcme || c == ".dcme";
        if (inside_dcme) continue;
        // ---- a whole file of the game (not the build's output, not a copy of the disc's)
        if (whole[i]) {
            if (chk->game.count(f.slash) || build_output(f)) continue;
            const DiscFile* df = whole[i];
            MmRow& r = row("W|" + f.slash, fresh);
            r.group = MMG_FILES;
            r.kind = MMK_FILE;
            r.f = df;
            r.label = f.slash;
            std::replace(r.label.begin(), r.label.end(), '/', '\\');
            r.hint = "the game takes it instead of its own";
            r.files = {f.p};
            continue;
        }
        if (n < 2) continue;
        // 22.12.2026 (S187d, the player: "in the studio we change the map's colours, and so it can be put in as a mod"): the colors the
        // game's code paints the map screen with - one row, the names of those changed
        if (n == 4 && lname == "colors.txt" && top == "textures" && f.low[1] == "ui" && f.low[2] == "map") {
            UiColors cols;
            ui_colors_read(f.p, cols);
            std::string names;
            for (const UiColor& c : ui_map_colors())
                if (cols.count(c.id)) names += (names.empty() ? "" : ", ") + std::string(c.name);
            if (names.empty()) continue;
            MmRow& r = row("U|" + f.slash, fresh);
            r.group = MMG_TEXTURES;
            r.kind = MMK_UI_COLORS;
            r.files = {f.p};
            r.label = "Colors";
            r.hint = names;
            r.path = {"Interface: map screen"};
            continue;
        }
        // 15.12.2026 (S140, the audit 15.12 Sh4): the Interface's pictures (textures\ui\map\<id>.png, ui_iface.cpp) - a row each; the
        // game takes them through textures\index.txt after the build (Show: the element on the Interface's page)
        if (n == 4 && f.ext == ".PNG" && top == "textures" && f.low[1] == "ui" && (f.low[2] == "map" || f.low[2] == "icons")) {
            const std::string id = name.substr(0, name.size() - 4);
            const bool icon = f.low[2] == "icons";   // 16.12.2026 (S150): the items' icons (textures\ui\icons\<id>.png)
            const UiTex* ut = icon ? ui_icon_texture(id) : ui_map_texture(id);
            if (!ut) continue;
            MmRow& r = row("U|" + f.slash, fresh);
            r.group = MMG_TEXTURES;
            r.kind = MMK_UI;
            r.id = id;
            r.build = true;
            r.files = {f.p};
            r.label = ut->name;
            r.hint = icon ? "an item icon" : "a picture of the map screen";
            r.path = {icon ? "Interface: item icons" : "Interface: map screen"};
            continue;
        }
        // 25.12.2026 (S191): the contours of an animated face, changed (or not to be read: its Revert takes it away)
        if (n == 3 && top == "characters" && face_of_name(f.p)) {
            std::vector<FaceChange> ch;
            std::string err;
            const LibActor* a = actor_of(f.parts[1]);
            if (!a || (face_file_changes(f.p, ch, err) && ch.empty())) continue;
            MmRow& r = row("F|" + f.slash, fresh);
            r.group = MMG_TEXTURES;
            r.kind = MMK_FACE;
            r.f = a->at.f;
            r.a = a->at.part;
            r.id = face_of_name(f.p)->id;   // (S192) its page of the section Faces: the face, a costume changed
            r.b = ch.empty() ? 0 : ch[0].costume;
            r.build = true;
            r.files = {f.p};
            r.label = "Face contours";
            r.hint = err;
            for (const FaceChange& c : ch) r.hint += (r.hint.empty() ? "" : "; ") + strfmt("costume %d: ", c.costume) + c.parts;
            r.path = {f.parts[0] + "\\" + f.parts[1]};
            continue;
        }
        // ---- textures: tp*.png with other pixels than the game's (the check: a window of the file of its folder)
        if (n == 3 && f.ext == ".PNG" && lname.rfind("tp", 0) == 0) {
            if (!chk->tex.count(f.slash)) continue;
            const LibTex* look = lib.later_look(top, f.parts[1], name);   // (S192) another look of a model: its own file and part
            const DiscFile* owner = look ? look->f : texture_owner(d, lib, top, f.parts[1], name);
            if (!owner) continue;
            MmRow& r = row("T|" + f.slash, fresh);
            r.kind = MMK_TEX;
            r.f = owner;
            r.id = name;
            r.build = true;
            r.files = {f.p};
            r.label = name;
            if (look) r.a = look->part;
            else if (top == "characters") { if (const LibActor* a = lib.actor(f.parts[1])) r.a = a->at.part; }
            else if (top == "weapons" || top == "items" || top == "doors") { if (const LibMesh* m = lib.mesh(f.parts[1])) r.a = 10000 + m->at.part; }
            if ((top == "rooms" || top == "textures") && owner->cat == "rooms") {
                r.group = MMG_ROOMS;
                r.path = {owner->stem, "Textures"};
            } else {
                r.group = MMG_TEXTURES;
                r.path = {f.parts[0] + "\\" + f.parts[1]};
            }
            continue;
        }
        // ---- rooms\<ROOM>\: its parts, its model, its scene motions
        if (top == "rooms" && n >= 3) {
            const DiscFile* rf = room_of(f.parts[1]);
            if (!rf) {   // a still piece of rooms of the catalog (rooms\<id>)
                if (n == 3 && model_ext(f.ext))
                    if (const LibMesh* m = mesh_of("rooms", f.parts[1])) models_row(f, MMK_MODEL, m->at.f, m->at.part, 1, "rooms/" + f.parts[1]);
                continue;
            }
            if (n == 3) {
                static const char* const part_files[] = {"texts.json", "enemies.json", "items.json", "script.txt", "cameras.json",
                                                         "collision.json", "footsteps.json", "triggers.json", "lights.json",
                                                         "polygon_uv.json", "edit_mesh.json"};
                // 09.11.2026 (S32): the lamps - part 11 (8..10 are the old builds' files below). 10.12.2026 (S118): a public
                // studio's edits of the room in Edit Mesh - part 13 (editmesh.h; the game lays them itself, nothing to build)
                static const char* const part_names[] = {"Texts", "Actors", "Items", "Script", "Cameras", "Collision", "Footsteps",
                                                         "", "", "", "", "Lights", "Polygon textures", "Mesh edits"};   // (S37) 12
                int part = -1;
                for (int k = 0; k < 11; k++)
                    if (lname == part_files[k]) part = k == 7 ? 6 : k == 8 ? 11 : k == 9 ? 12 : k == 10 ? 13 : k;
                if (lname == "light.dclm" || lname == "shade.dcao") part = 11;   // 16.12.2026 (S159): the room's light map for the game, with its lights; (S199) its contact shadows
                if (part >= 0) {
                    MmRow& r = row(strfmt("R|%s|%d", upper(rf->stem).c_str(), part), fresh);
                    r.group = MMG_ROOMS;
                    r.kind = MMK_PART;
                    r.f = rf;
                    r.a = part;
                    r.path = {rf->stem};
                    r.label = part_names[part];
                    r.hint += (r.hint.empty() ? "" : ", ") + name;
                    r.build = part != 13;
                    r.files.push_back(f.p);
                    continue;
                }
                static const char* const old_files[] = {"doors.json", "zones.json", "script.json"};
                static const char* const old_names[] = {"Doors", "Zones", "Script"};
                for (int k = 0; k < 3; k++)
                    if (lname == old_files[k]) part = 8 + k;
                if (part >= 0) {
                    MmRow& r = row(strfmt("R|%s|%d", upper(rf->stem).c_str(), part), fresh);
                    r.group = MMG_ROOMS;
                    r.kind = MMK_OLD;
                    r.f = rf;
                    r.a = part;
                    r.path = {rf->stem};
                    r.label = std::string(old_names[part - 8]) + " (a file of older studios)";
                    r.hint = name;
                    r.build = true;
                    r.files = {f.p};
                    continue;
                }
                if (model_ext(f.ext)) models_row(f, MMK_ROOM_MODEL, rf, -1, -1, "rooms/" + f.parts[1]);
                continue;
            }
            if (n == 4 && f.low[2] == "scene" && (f.ext == ".GLTF" || f.ext == ".GLB")) {
                MmRow& r = row("S|" + upper(rf->stem), fresh);
                r.group = MMG_ROOMS;
                r.kind = MMK_SCENE;
                r.f = rf;
                r.path = {rf->stem};
                r.label = "Scene motions";
                r.build = true;
                r.files.push_back(f.p);
                const fs::path bin = f.p.parent_path() / u8path(path_u8(f.p.stem()) + ".bin");
                std::error_code e2;
                if (f.ext == ".GLTF" && fs::is_regular_file(bin, e2)) r.files.push_back(bin);
                int k = 0;
                for (auto& p : r.files) k += upper(path_u8(p.extension())) != ".BIN";
                r.hint = strfmt("%d file%s in scene\\", k, k == 1 ? "" : "s");
            }
            continue;
        }
        // ---- models of the catalog: characters\<id>, weapons\<id>, items\<id>, doors\<id>
        if ((top == "characters" || top == "weapons" || top == "items" || top == "doors") && n == 3 && model_ext(f.ext)) {
            if (top == "characters") {
                if (const LibActor* a = actor_of(f.parts[1])) models_row(f, MMK_MODEL, a->at.f, a->at.part, 0, top + "/" + f.parts[1]);
            } else if (const LibMesh* m = mesh_of(top, f.parts[1]))
                models_row(f, MMK_MODEL, m->at.f, m->at.part, 1, top + "/" + f.parts[1]);
            continue;
        }
        // ---- screen and item pictures with other pixels than the game's
        if ((top == "screens" || top == "items") && n == 3 && f.ext == ".PNG") {
            if (!chk->pic.count(f.slash)) continue;
            const DiscFile* df = d.find(upper(f.parts[1]) + ".DAT");
            if (!df || df->cat != top) continue;
            MmRow& r = row("P|" + f.slash, fresh);
            r.group = MMG_PICTURES;
            r.kind = MMK_PIC;
            r.f = df;
            r.id = path_u8(f.p.stem());
            r.path = {df->name};
            r.label = name;
            r.hint = top == "screens" ? "screen" : "item picture";
            r.build = true;
            r.files = {f.p};
            continue;
        }
        // ---- sounds: a WAV where the game looks for one
        if (top == "sound" && f.ext == ".WAV" && n >= 4) {
            const std::string& kind = f.low[1];
            int a = -1, b = -1, mk = -1;
            const DiscFile* df = nullptr;
            int bank = 0, idx = -1, ch = -1, song = -1;
            char tail = 0;
            auto sample_name = [&](const std::string& s) {
                if (sscanf(s.c_str(), "bank%d_%d.wa%c", &bank, &idx, &tail) == 3) return true;
                bank = 0;
                return sscanf(s.c_str(), "%d.wa%c", &idx, &tail) == 2;
            };
            if (kind == "bgm" && n == 4 && sscanf(lname.c_str(), "song_%d.wa%c", &song, &tail) == 2) {
                df = stem_file("sound\\bgm", f.parts[2]);
                mk = MMK_SONG;
                a = song;
            } else if (kind == "bgm" && n == 5 && f.low[3] == "instruments" && sample_name(lname)) {
                df = stem_file("sound\\bgm", f.parts[2]);
                mk = MMK_SAMPLE;
                a = bank;
                b = idx;
            } else if (kind == "se" && n == 5 && sample_name(lname)) {
                auto it = se_of.find(f.low[2] + "|" + upper(f.parts[3]));
                df = it == se_of.end() ? nullptr : it->second;
                mk = MMK_SAMPLE;
                a = bank;
                b = idx;
            } else if ((kind == "se" || kind == "voice") && n == 4 && sscanf(lname.c_str(), "ch%d.wa%c", &ch, &tail) == 2) {
                df = stem_file("sound\\" + kind, f.parts[2]);
                mk = MMK_XA;
                a = ch;
            }
            if (!df || mk < 0) continue;
            MmRow& r = row("A|" + f.slash, fresh);
            r.group = MMG_SOUNDS;
            r.kind = mk;
            r.f = df;
            r.a = a;
            r.b = b;
            r.path = {df->name};
            r.label = mk == MMK_SONG ? strfmt("Song %d", a)
                    : mk == MMK_XA   ? strfmt("Channel %d", a)
                    : (a > 0 || lname.rfind("bank", 0) == 0) ? strfmt("Bank %d, sound %d", a, b) : strfmt("Sound %d", b);
            r.hint = name;
            r.files = {f.p};
            continue;
        }
        // ---- movies: movie\<NAME>\<NAME>.mp4
        if (top == "movie" && n == 3 && f.ext == ".MP4" && lower(path_u8(f.p.stem())) == f.low[1]) {
            const DiscFile* df = stem_file("movie", f.parts[1]);
            if (!df) continue;
            MmRow& r = row("V|" + f.slash, fresh);
            r.group = MMG_MOVIES;
            r.kind = MMK_MOVIE;
            r.f = df;
            r.label = df->name;
            r.hint = name;
            r.files = {f.p};
            continue;
        }
        // ---- the camera collision of a room: collision\<its name>.obj
        if (top == "collision" && n == 2 && f.ext == ".OBJ") {
            auto it = cc_room.find(lname);
            if (it == cc_room.end()) continue;
            MmRow& r = row("C|" + upper(it->second->stem), fresh);
            r.group = MMG_ROOMS;
            r.kind = MMK_CCOLL;
            r.f = it->second;
            r.path = {it->second->stem};
            r.label = "Camera collision";
            r.hint += (r.hint.empty() ? "collision\\" : ", ") + name;
            r.files.push_back(f.p);
            continue;
        }
        // ---- the tables and the program's texts (other\codes.json, other\SLUS_009\..., other\STn\roster.json)
        if (top == "other" && f.ext == ".JSON" && exe) {
            std::string key;
            const DiscFile* df = exe;
            int kind = MMK_TABLE;
            if (n == 2 && lname == "codes.json") key = "codes";
            else if (n == 3 && f.low[1] == "slus_009") {
                if (lname == "items.json") key = "items";
                else if (lname == "door_scenes.json") key = "door_scenes";
                else if (lname == "texts.json") { key = "texts"; kind = MMK_EXE_TEXTS; }
            } else if (n == 3 && lname == "roster.json" && f.low[1].size() == 3 && f.low[1][0] == 's' && f.low[1][1] == 't' &&
                       f.low[1][2] >= '1' && f.low[1][2] <= '9') {
                df = d.find(upper(f.parts[1]) + ".BIN");
                key = "roster:" + upper(f.parts[1]);
            }
            if (key.empty() || !df) continue;
            MmRow& r = row("X|" + key, fresh);
            r.group = MMG_TABLES;
            r.kind = kind;
            r.f = df;
            r.id = kind == MMK_TABLE ? key : std::string();
            r.label = key == "codes" ? "Keypad codes" : key == "items" ? "Items" : key == "door_scenes" ? "Door scenes"
                    : key == "texts" ? "Program texts" : "Dinosaurs of stage " + key.substr(9);
            r.hint = f.slash;
            std::replace(r.hint.begin(), r.hint.end(), '/', '\\');
            r.build = true;
            r.files = {f.p};
            continue;
        }
    }
    // a whole file of a room (or any file) the build goes over too: its Revert builds the mod again (from the disc's file)
    std::set<const DiscFile*> built;
    for (auto& r : rows) if (r.build && r.kind != MMK_FILE) built.insert(r.f);
    for (auto& r : rows)
        if (r.kind == MMK_FILE && built.count(r.f)) {
            r.build = true;
            r.hint = "your own file: the build goes over it";
        }
    std::stable_sort(rows.begin(), rows.end(), [](const MmRow& x, const MmRow& y) {
        if (x.group != y.group) return x.group < y.group;
        if (x.path != y.path) return x.path < y.path;
        if (x.kind != y.kind) return x.kind < y.kind;
        if (x.a != y.a) return x.a < y.a;
        return lower(x.label) < lower(y.label);
    });
    look->rows = std::move(rows);
    return done();
}

}  // namespace dc
