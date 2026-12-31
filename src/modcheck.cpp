// Mod check - see modcheck.h. The rules are the game's and Convert all's: a texture is taken by its window in the file its
// folder is named after (convert.cpp convert_textures), a model by the folder of its catalog name (names.txt, dc_meshrep.cpp),
// an untouched export by its fingerprint (export.cpp export_fps), a whole game file by its name in the folder of its kind.
// Everything is compared with the game itself (the disc, the decoded pictures), never with source: a file edited in source
// and copied over is the same as source, but not the game's.
#include "modcheck.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <sstream>

#include "content.h"
#include "convert.h"
#include "faces.h"
#include "gltf_read.h"
#include "library.h"
#include "packs.h"
#include "script_edit.h"

#include "../deps/stb/stb_image.h"

namespace dc {

std::string human_bytes(uint64_t b) {
    if (b >= (1ull << 30)) return strfmt("%.1f GB", b / 1073741824.0);
    if (b >= (1ull << 20)) return strfmt("%.1f MB", b / 1048576.0);
    if (b >= 1024) return strfmt("%.0f KB", b / 1024.0);
    return strfmt("%u bytes", (unsigned)b);
}

std::string CheckReport::summary() const {
    std::string s = strfmt("Check: %d files (%s), errors %d", files, human_bytes(bytes).c_str(), errors);
    if (game) s += strfmt(", the game's own files %d (%s)", game, human_bytes(game_bytes).c_str());
    if (junk) s += strfmt(", junk %d (%s)", junk, human_bytes(junk_bytes).c_str());
    if (notes) s += strfmt(", notes %d", notes);
    return s;
}

std::vector<std::string> CheckReport::lines(size_t per_group) const {
    std::vector<std::string> out;
    out.push_back(summary());
    static const char* const head[] = {"note", "junk", "game", "error"};
    for (int lv = 3; lv >= 0; lv--) {   // errors first, then the game's own files, junk, notes; groups in the order found
        std::vector<std::string> order;
        std::map<std::string, std::vector<const CheckItem*>> by;
        for (auto& it : items)
            if (it.level == lv) {
                if (!by.count(it.group)) order.push_back(it.group);
                by[it.group].push_back(&it);
            }
        for (auto& g : order) {
            const auto& v = by[g];
            if (v.size() == 1 && v[0]->path.empty()) { out.push_back(std::string(head[lv]) + ": " + g + ": " + v[0]->detail); continue; }
            uint64_t b = 0;
            for (auto* it : v) b += it->bytes;
            std::string h = strfmt("%s: %s: %d", head[lv], g.c_str(), (int)v.size());
            if (lv == 1 || lv == 2) h += " (" + human_bytes(b) + ")";
            out.push_back(h);
            const size_t n = std::min(v.size(), lv == 3 ? (size_t)200 : per_group);
            for (size_t i = 0; i < n; i++) out.push_back("    " + v[i]->path + (v[i]->detail.empty() ? "" : ": " + v[i]->detail));
            if (n < v.size()) out.push_back(strfmt("    ... and %d more", (int)(v.size() - n)));
        }
    }
    return out;
}

namespace {

const char* const kErrGltf = "glTF that does not load";
const char* const kErrPic = "a model's picture is missing (the game reads it from next to the model)";
const char* const kErrPng = "PNG that does not open";
const char* const kErrJson = "JSON that does not parse";
const char* const kErrFace = "face contours the game cannot use";
const char* const kErrWav = "not a WAV file";
const char* const kErrMp4 = "not an MP4 file";
const char* const kErrList = "a list names a file that is not there";
const char* const kGameDisc = "copies of the game's files from the disc";
const char* const kGameExport = "untouched exports (the game skips them)";
const char* const kGameTex = "the game's own textures, not changed";
const char* const kGamePic = "the game's own pictures (screens, items), not changed";
const char* const kJunk = "files nothing reads";
const char* const kNoteTop = "files at the top of the folder: the game reads only its folders (textures, rooms, characters...)";
const char* const kNoteFolder = "folders the game does not read";
const char* const kNoteHere = "files the game does not read there";
const char* const kNoteNoFile = "folders named after no file of the disc: not used";
const char* const kNoteOwner = "textures in a folder with no game file of models: not used";
const char* const kNoteWin = "textures with a window the file does not have: not used";
const char* const kNoteList = "changed textures not in textures\\index.txt: Rebuild mod lists them";
const char* const kNoteTwice = "two pictures for one texture: one of them is used";
const char* const kNoteModel = "models the game has no place for (no such name in the catalog)";
const char* const kNoteMany = "several models in one folder and none named after it: none is taken";
const char* const kNoteScreen = "screen files the game does not read (it takes image.png, image_2.png...)";
const char* const kNoteMod = "mod.json";
const char* const kNoteLimit = "limits";
const char* const kNoteScript = "script.txt of a newer Studio: update the Studio before building (format line)";

std::string lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

bool known_top(const std::string& t) {
    static const char* const k[] = {"characters", "weapons", "items", "rooms", "doors", "screens", "movie", "videos",
                                    "sound", "sounds", "textures", "collision", "other"};
    for (const char* x : k) if (t == x) return true;
    return false;
}
bool model_top(const std::string& t) { return t == "characters" || t == "weapons" || t == "items" || t == "doors" || t == "rooms"; }
bool tex_top(const std::string& t) { return t == "textures" || model_top(t); }
bool model_ext(const std::string& e) { return e == ".GLTF" || e == ".GLB" || e == ".FBX" || e == ".OBJ"; }

bool junk_name(const std::string& name) {
    const std::string n = lower(name);
    if (n == "thumbs.db" || n == "ehthumbs.db" || n == "desktop.ini") return true;
    if (!n.empty() && (n[0] == '.' || n.back() == '~')) return true;   // .DS_Store, ._name (macOS), .gitignore, name~
    const size_t dot = n.rfind('.');
    const std::string e = dot == std::string::npos ? std::string() : n.substr(dot);
    static const char* const x[] = {".bak", ".tmp", ".temp", ".part", ".crdownload", ".zip", ".rar", ".7z", ".lnk", ".url"};
    for (const char* s : x) if (e == s) return true;
    return e.size() == 7 && e.compare(0, 6, ".blend") == 0 && isdigit((unsigned char)e[6]);   // Blender's backups .blend1...
}

std::string uri_dec(const std::string& s) {
    std::string u;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) { u += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
        else u += s[i];
    }
    return u;
}

// as export.cpp files_fnv: FNV-1a 64 of <name><ext> one after another (a missing one is skipped)
uint64_t files_fnv(const fs::path& dir, const std::string& name, std::initializer_list<const char*> exts) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (const char* ext : exts) {
        Bytes b;
        if (!read_file(dir / u8path(name + ext), b)) continue;
        for (uint8_t c : b) { h ^= c; h *= 0x100000001B3ull; }
    }
    return h;
}

struct File {
    fs::path p;
    std::string rel, slash;        // from the root, with '\' and with '/'
    std::string top, folder;       // the first folder (lower case), the second (as is); empty above them
    std::string name, stem, ext;   // ext: upper case with the dot
    uint64_t size = 0;
    int depth = 0;                 // 0 - at the top of the root, 1 - in a top folder, 2 - in <top>\<folder>
    bool done = false;             // the game's own file or junk (a zip goes without it)
    bool seen = false;             // a rule looked at it: no plain format check after
};

struct Checker {
    Disc& d;
    const Library& lib;
    fs::path root, source;
    CheckReport& rep;
    const std::atomic<bool>* cancel;
    std::vector<File> files;
    bool pack = false;
    // disc files by size: 0 - as read, 1 - raw sectors 2352, 2 - sectors without sync and header (2336)
    struct Cand { const DiscFile* f; int layout; };
    std::multimap<uint64_t, Cand> by_size;
    std::map<std::pair<const DiscFile*, int>, std::string> disc_sha;
    std::set<std::string> refs;          // pictures changed models use (lower case, from the root with '\')
    std::set<std::string> all_refs;      // folders with a changed FBX or OBJ: every picture there counts as used
    std::set<std::string> listed;        // pictures in textures\index.txt (lower case, from the root with '\')
    bool have_list = false;

    Checker(Disc& d_, const Library& l, CheckReport& r) : d(d_), lib(l), rep(r), cancel(nullptr) {}
    bool stopped() const { return cancel && cancel->load(); }

    void add(int level, const char* group, File& f, const std::string& detail = std::string()) {
        rep.items.push_back({level, group, f.rel, detail, f.size});
        if (level == 3) rep.errors++;
        else if (level == 2) { rep.game++; rep.game_bytes += f.size; rep.game_paths.insert(f.slash); f.done = true; }
        else if (level == 1) { rep.junk++; rep.junk_bytes += f.size; rep.junk_paths.insert(f.slash); f.done = true; }
        else rep.notes++;
        f.seen = true;
    }
    void note(const char* group, const std::string& path, const std::string& detail, uint64_t bytes = 0) {
        rep.items.push_back({0, group, path, detail, bytes});
        rep.notes++;
    }
    std::string rel_of(const fs::path& p) const { return path_u8(p.lexically_relative(root)); }

    // a dot folder (.git, .vs...): nothing in it is the game's
    void junk_folder(const fs::path& dir) {
        std::error_code ec;
        int n = 0;
        uint64_t b = 0;
        for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            n++;
            b += it->file_size(e2);
        }
        if (!n) return;
        std::string rel = rel_of(dir), slash = rel;
        std::replace(slash.begin(), slash.end(), '\\', '/');
        rep.items.push_back({1, kJunk, rel + "\\", strfmt("%d files", n), b});
        rep.junk++;
        rep.junk_bytes += b;
        rep.junk_paths.insert(slash + "/");
        rep.files += n;
        rep.bytes += b;
    }

    void walk() {
        std::error_code ec;
        pack = fs::is_regular_file(root / "mod.json", ec);
        auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (stopped()) return;
            std::error_code e2;
            const fs::path p = it->path();
            const std::string nm = path_u8(p.filename());
            if (it->is_directory(e2)) {
                if (nm == ".dcme") it.disable_recursion_pending();   // Convert all's marks of what it built: they go with the mod
                // 02.11.2026 (cr_engineer): the cheat packs - the game reads them for its cheats, the studio makes them again from
                // the disc (cheatpacks.cpp): not the mod's files
                else if (!pack && it.depth() == 0 && nm == "_cheats") it.disable_recursion_pending();
                else if (!nm.empty() && nm[0] == '.') { junk_folder(p); it.disable_recursion_pending(); }
                else if (!pack && it.depth() == 0 && pack_folder(p)) it.disable_recursion_pending();   // a package
                continue;
            }
            if (!it->is_regular_file(e2)) continue;
            File f;
            f.p = p;
            f.depth = it.depth();
            f.name = nm;
            f.stem = path_u8(p.stem());
            f.ext = upper(path_u8(p.extension()));
            f.size = it->file_size(e2);
            if (f.depth == 0) {
                const std::string u = upper(nm);
                // 02.11.2026 (4.2.16): the Studio's names of flags; (S198) a readme and a picture are no matter in a folder with no mod.json either
                if (u == "PREVIEW.PNG" || u == "README.TXT" || u == "FLAGS.JSON" || (pack ? u == "MOD.JSON" : u == "NAMES.TXT" || u == "LOAD_ORDER.TXT")) {
                    if (u == "MOD.JSON") check_mod_json(p);
                    continue;
                }
            }
            const fs::path r = p.lexically_relative(root);
            f.rel = path_u8(r);
            f.slash = f.rel;
            std::replace(f.slash.begin(), f.slash.end(), '\\', '/');
            auto c = r.begin();
            if (f.depth >= 1 && c != r.end()) {
                f.top = lower(path_u8(*c));
                if (f.depth >= 2 && ++c != r.end()) f.folder = path_u8(*c);
            }
            rep.files++;
            rep.bytes += f.size;
            files.push_back(std::move(f));
        }
    }

    void check_mod_json(const fs::path& p) {
        Bytes b;
        read_file(p, b);
        try {
            if (!json::parse(b.begin(), b.end()).is_object()) throw 0;
        } catch (...) {
            note(kNoteMod, "mod.json", "does not parse: the studio shows the folder name instead of the mod's");
        }
    }

    // ---- copies of disc files: by size, then by sha1
    void disc_index() {
        for (auto& f : d.files) {
            if (f.stream) {
                if (!d.raw2352) continue;
                by_size.insert({(uint64_t)f.nsec * 2352u, {&f, 1}});
                by_size.insert({(uint64_t)f.nsec * 2336u, {&f, 2}});
            } else if (f.size >= 16) by_size.insert({(uint64_t)f.size, {&f, 0}});
        }
    }
    const std::string& disc_hash(const Cand& c) {
        const auto k = std::make_pair(c.f, c.layout);
        auto it = disc_sha.find(k);
        if (it != disc_sha.end()) return it->second;
        Bytes b;
        bool ok = true;
        if (c.layout == 0) ok = d.read_file(*c.f, b);
        else {
            const size_t ss = c.layout == 1 ? 2352u : 2336u;
            b.resize((size_t)c.f->nsec * ss);
            uint8_t raw[2352];
            for (uint32_t i = 0; i < c.f->nsec && ok; i++) {
                ok = d.read_raw(c.f->lba + i, raw);
                memcpy(&b[(size_t)i * ss], raw + (2352 - ss), ss);
            }
        }
        return disc_sha[k] = ok ? sha1_hex(b.data(), b.size()) : std::string("-");
    }
    void disc_copies() {
        disc_index();
        for (auto& f : files) {
            if (stopped()) return;
            if (f.done || f.size > (768ull << 20)) continue;
            auto r = by_size.equal_range(f.size);
            if (r.first == r.second) continue;
            Bytes b;
            if (!read_file(f.p, b)) continue;
            const std::string h = sha1_hex(b.data(), b.size());
            for (auto it = r.first; it != r.second; ++it)
                if (disc_hash(it->second) == h) { add(2, kGameDisc, f, it->second.f->name); break; }
        }
    }

    // ---- where the game does not look: the top of the folder, folders it does not know, stray files in its folders
    void places() {
        std::map<std::string, std::pair<int, uint64_t>> outside;   // a folder the game does not read -> files, bytes
        std::map<std::string, std::string> shown;
        for (auto& f : files) {
            if (f.done) continue;
            if (f.depth == 0) { add(0, kNoteTop, f); continue; }
            if (!known_top(f.top)) {
                auto& o = outside[f.top];
                o.first++;
                o.second += f.size;
                shown[f.top] = path_u8(*fs::path(f.rel).begin());
                f.seen = true;
                continue;
            }
            if (f.depth == 1) {   // straight in its folder: a whole game file under its name, a list, a movie, a sound
                if (f.top == "movie" || f.top == "videos" || f.top == "sound" || f.top == "sounds" || f.top == "collision") continue;
                const DiscFile* df = d.find(f.name);
                if (upper(f.name) == "INDEX.TXT" || (df && df->cat == f.top)) continue;
                if (f.top == "other" && upper(f.name) == "CODES.JSON") continue;   // 09.11.2026 (S24): the keypad codes the build reads
                add(0, kNoteHere, f);
            }
        }
        for (auto& kv : outside) note(kNoteFolder, shown[kv.first] + "\\", strfmt("%d files", kv.second.first), kv.second.second);
    }

    // ---- lists Convert all writes: each line names a file that must be there
    void lists() {
        std::error_code ec;
        auto read_lines = [&](const fs::path& p, std::vector<std::string>& out) {
            Bytes b;
            if (!read_file(p, b)) return false;
            std::string t(b.begin(), b.end()), l;
            std::istringstream ss(t);
            while (std::getline(ss, l)) {
                while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
                if (!l.empty() && l[0] != '#') out.push_back(l);
            }
            return true;
        };
        auto file_of = [&](const std::string& rel) -> File* {
            for (auto& f : files) if (f.rel == rel) return &f;
            return nullptr;
        };
        auto bad = [&](const std::string& list_rel, const std::string& path) {
            File* lf = file_of(list_rel);
            rep.items.push_back({3, kErrList, list_rel, path, 0});
            rep.errors++;
            if (lf) lf->seen = true;
        };
        // textures: page, palette x y, window, key, then the picture from mods\textures
        std::vector<std::string> ls;
        if (read_lines(root / "textures" / "index.txt", ls)) {
            have_list = true;
            for (auto& l : ls) {
                std::istringstream ss(l);
                std::string tok;
                int n = 0;
                while (n < 8 && ss >> tok) {
                    n++;
                    if (tok == "face" && n == 1) {   // (S191) face <id> <costume> <file>
                        ss >> tok >> tok;
                        n = 8;
                    }
                }
                std::string rest;
                std::getline(ss, rest);
                while (!rest.empty() && (rest[0] == ' ' || rest[0] == '\t')) rest.erase(0, 1);
                if (n < 8 || rest.empty()) continue;
                const fs::path pic = (root / "textures" / u8path(rest)).lexically_normal();
                if (!fs::exists(pic, ec)) { bad("textures\\index.txt", rest); continue; }
                listed.insert(lower(rel_of(pic)));
            }
        }
        // meshes: actor|group, key, the glTF from mods [tab node...]
        for (const char* c : {"characters", "weapons", "items", "doors", "rooms"}) {
            ls.clear();
            if (!read_lines(root / c / "index.txt", ls)) continue;
            for (auto& l : ls) {
                std::istringstream ss(l);
                std::string kind, key, rest;
                if (!(ss >> kind >> key)) continue;
                std::getline(ss, rest);
                while (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
                rest = rest.substr(0, rest.find('\t'));
                if (rest.empty()) continue;
                if (!fs::exists(root / u8path(rest), ec)) bad(std::string(c) + "\\index.txt", rest);
            }
        }
        // screens: width height key, the picture from mods\screens
        ls.clear();
        if (read_lines(root / "screens" / "index.txt", ls))
            for (auto& l : ls) {
                std::istringstream ss(l);
                std::string w, h, key, rest;
                if (!(ss >> w >> h >> key)) continue;
                std::getline(ss, rest);
                while (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
                if (!rest.empty() && !fs::exists(root / "screens" / u8path(rest), ec)) bad("screens\\index.txt", rest);
            }
    }

    // ---- models: an untouched export (the game skips it), a glTF that does not load, a picture missing, a folder with no place
    json info_of(const fs::path& dir, const std::string& drel, const std::string& stem) {
        const fs::path in_src = source.empty() ? fs::path() : source / u8path(drel) / u8path(stem + ".json");
        for (const fs::path& p : {dir / u8path(stem + ".json"), in_src}) {
            Bytes b;
            if (p.empty() || !read_file(p, b)) continue;
            try {
                json j = json::parse(b.begin(), b.end());
                if (j.is_object() && (j.count("export_fnv") || j.count("export_fnv_obj") || j.count("export_fnv_fbx"))) return j;
            } catch (...) {
            }
        }
        return json::object();
    }
    static bool fnv_is(const json& info, const char* field, uint64_t h) {
        if (!info.count(field) || !info[field].is_string()) return false;
        return info[field].get<std::string>() == strfmt("%016llx", (unsigned long long)h);
    }
    void models() {
        std::map<std::string, std::vector<File*>> by_dir;   // folder (lower case) -> its files
        for (auto& f : files)
            if (!f.done && f.depth >= 2 && model_top(f.top)) by_dir[lower(path_u8(fs::path(f.rel).parent_path()))].push_back(&f);
        for (auto& kv : by_dir) {
            if (stopped()) return;
            std::vector<File*>& fl = kv.second;
            bool any = false;
            for (File* f : fl) {
                // a room's collision.obj is a view the export writes (export.cpp): the game and Convert all read collision.json
                if (!f->done && f->top == "rooms" && f->ext == ".OBJ" && lower(f->stem) == "collision")
                    add(1, kJunk, *f, "a view of collision.json, the collision is that file");
                any |= model_ext(f->ext) && !f->done;
            }
            if (!any) continue;
            const fs::path dir = fl[0]->p.parent_path();
            const std::string drel = path_u8(fs::path(fl[0]->rel).parent_path());
            const std::string folder = fl[0]->folder;
            std::set<std::string> changed, untouched;   // stems (lower case)
            int ngltf = 0;
            bool named = false;
            auto companion = [&](const std::string& stem, const char* ext) {
                for (File* g : fl)
                    if (!g->done && g->ext == ext && lower(g->stem) == lower(stem)) add(2, kGameExport, *g);
            };
            for (File* f : fl) {
                if (!model_ext(f->ext) || f->done) continue;
                const std::string st = lower(f->stem);
                const json info = info_of(dir, drel, f->stem);
                if (f->ext == ".GLTF" || f->ext == ".GLB") {
                    ngltf++;
                    named |= st == lower(folder);
                    if (f->ext == ".GLTF" && fnv_is(info, "export_fnv", files_fnv(dir, f->stem, {".gltf", ".bin"}))) {
                        add(2, kGameExport, *f);
                        companion(f->stem, ".BIN");
                        untouched.insert(st);
                        continue;
                    }
                    changed.insert(st);
                    f->seen = true;
                    GDoc doc;
                    std::string err;
                    if (!doc.load(f->p, err)) { add(3, kErrGltf, *f, err); continue; }
                    if (doc.j.count("images") && doc.j["images"].is_array())
                        for (auto& im : doc.j["images"]) {
                            const std::string uri = im.value("uri", "");
                            if (uri.empty() || uri.rfind("data:", 0) == 0) continue;
                            const fs::path pic = (dir / u8path(uri_dec(uri))).lexically_normal();
                            std::error_code ec;
                            if (!fs::exists(pic, ec)) { add(3, kErrPic, *f, uri); continue; }
                            refs.insert(lower(rel_of(pic)));
                        }
                } else if (f->ext == ".OBJ") {
                    if (fnv_is(info, "export_fnv_obj", files_fnv(dir, f->stem, {".obj", ".mtl"}))) {
                        add(2, kGameExport, *f);
                        companion(f->stem, ".MTL");
                        untouched.insert(st);
                        continue;
                    }
                    changed.insert(st);
                    all_refs.insert(kv.first);
                    f->seen = true;
                } else {   // FBX
                    if (fnv_is(info, "export_fnv_fbx", files_fnv(dir, f->stem, {".fbx"}))) {
                        add(2, kGameExport, *f);
                        untouched.insert(st);
                        continue;
                    }
                    changed.insert(st);
                    all_refs.insert(kv.first);
                    f->seen = true;
                }
            }
            // <name>.json of an export with nothing changed under that name: goes with it
            for (File* f : fl)
                if (!f->done && f->ext == ".JSON" && untouched.count(lower(f->stem)) && !changed.count(lower(f->stem))) add(2, kGameExport, *f);
            if (changed.empty() || fl[0]->depth != 2) continue;   // deeper (rooms\ST100\scene) - animations of the room
            // the folder must be a model of the game: catalog names (characters\regina, weapons\handgun...), rooms by file;
            // the game opens the folder by its path, so the case of the name does not matter
            const std::string& top = fl[0]->top;
            const std::string lf = lower(folder);
            bool place = false;
            if (top == "characters") {
                for (auto& a : lib.actors) place |= lower(a.id) == lf;
            } else {
                for (auto& m : lib.meshes) place |= m.cat == top && lower(m.id) == lf;
                if (!place && top == "rooms") {
                    const DiscFile* df = d.find(upper(folder) + ".DAT");
                    place = df && df->cat == "rooms";
                }
            }
            if (!place) { note(kNoteModel, drel + "\\", "no model named " + folder); continue; }
            if (ngltf > 1 && !named) note(kNoteMany, drel + "\\", strfmt("%d glTF files, none is %s.gltf", ngltf, folder.c_str()));
        }
    }

    // ---- 25.12.2026 (S191): the contours of the animated faces (faces.h): as the game's - an export; not to be read - why
    void faces() {
        for (auto& f : files) {
            if (f.done || f.depth != 2 || f.top != "characters" || !face_of_name(f.p)) continue;
            std::vector<FaceChange> ch;
            std::string err;
            if (!face_file_changes(f.p, ch, err)) add(3, kErrFace, f, err);
            else if (ch.empty()) add(2, kGameExport, f);
            else f.seen = true;
        }
    }

    // ---- textures tp*.png: the window in the file the folder is named after; the game's pixels - the game's own texture
    void textures() {
        struct Pic { File* f; const DiscFile* owner; unsigned tp; int cx, cy, u0, u1, v0, v1; };
        std::vector<Pic> pics;
        for (auto& f : files) {
            if (f.done || f.seen || f.depth != 2 || f.ext != ".PNG" || !tex_top(f.top)) continue;
            Pic p{&f, nullptr, 0, 0, 0, 0, 0, 0, 0};
            char tail = 0;
            if (sscanf(f.name.c_str(), "tp%x_cx%d_cy%d_u%d-%d_v%d-%d.pn%c", &p.tp, &p.cx, &p.cy, &p.u0, &p.u1, &p.v0, &p.v1, &tail) != 8)
                continue;
            p.owner = texture_owner(d, lib, f.top, f.folder, f.name);
            if (!p.owner || !texture_owner_file(*p.owner)) { add(0, kNoteOwner, f); continue; }
            pics.push_back(p);
        }
        std::stable_sort(pics.begin(), pics.end(), [](const Pic& a, const Pic& b) { return a.owner < b.owner; });
        std::map<std::string, std::string> by_hash;   // the game's pixels -> the changed picture listed for them
        std::vector<std::pair<File*, std::string>> unlisted;
        for (size_t i = 0; i < pics.size();) {
            if (stopped()) return;
            const DiscFile* owner = pics[i].owner;
            size_t j = i;
            while (j < pics.size() && pics[j].owner == owner) j++;
            std::vector<TexCrop> crops;   // the owner's windows, one file at a time (pixels of a room are megabytes)
            {
                FileContent c;
                if (analyze(d, *owner, c)) {
                    for (auto& m : c.meshes) for (auto& x : crops_for_mesh(c.vram, m.tris)) crops.push_back(std::move(x));
                    for (auto& a : c.actors) for (auto& x : crops_for_model(c.vram, a.model)) crops.push_back(std::move(x));
                }
            }
            for (; i < j; i++) {
                const Pic& p = pics[i];
                File& f = *p.f;
                const TexCrop* hit = nullptr;
                for (auto& c : crops)
                    if (c.tpage == p.tp && clut_x(c.clut) == p.cx && clut_y(c.clut) == p.cy && c.u0 == p.u0 && c.u1 == p.u1 &&
                        c.v0 == p.v0 && c.v1 == p.v1) { hit = &c; break; }
                if (!hit) { add(0, kNoteWin, f, owner->name); continue; }
                const std::string pr = path_u8(fs::path(f.rel).parent_path());
                if (png_same_as_crop(f.p, *hit)) {
                    if (refs.count(lower(f.rel)) || all_refs.count(lower(pr))) { rep.kept++; f.seen = true; }
                    else add(2, kGameTex, f);
                    continue;
                }
                f.seen = true;
                int w = 0, h = 0, n = 0;
                if (!stbi_info(path_u8(f.p).c_str(), &w, &h, &n)) { add(3, kErrPng, f); continue; }
                rep.tex_paths.insert(f.slash);   // 09.11.2026 (S24): My mod lists it
                rep.hd++;
                rep.hd_vram += (uint64_t)w * (uint64_t)h * 4u;
                if (listed.count(lower(f.rel))) by_hash[hit->hash] = f.rel;
                else unlisted.push_back({&f, hit->hash});
            }
        }
        for (auto& u : unlisted) {
            auto it = have_list ? by_hash.find(u.second) : by_hash.end();
            if (it != by_hash.end()) add(0, kNoteTwice, *u.first, "used: " + it->second);
            else add(0, kNoteList, *u.first);
        }
    }

    // ---- screens (image.png, image_N.png; vram_X_Y.png - export only) and item pictures (item_NNN.png): the game's pixels
    void pictures() {
        std::map<std::string, std::vector<File*>> by_folder;   // "screens\TITLE" -> PNG there
        for (auto& f : files)
            if (!f.done && !f.seen && f.depth == 2 && f.ext == ".PNG" && (f.top == "screens" || f.top == "items"))
                by_folder[f.top + "\\" + f.folder].push_back(&f);
        for (auto& kv : by_folder) {
            if (stopped()) return;
            File& f0 = *kv.second[0];
            const DiscFile* df = d.find(upper(f0.folder) + ".DAT");
            if (!df || df->cat != f0.top) {
                if (f0.top == "screens") {   // items\<model> folders are the models' (textures, the model check)
                    uint64_t b = 0;
                    for (File* f : kv.second) { b += f->size; f->seen = true; }
                    note(kNoteNoFile, kv.first + "\\", strfmt("%d pictures", (int)kv.second.size()), b);
                }
                continue;
            }
            FileContent c;
            if (!analyze(d, *df, c)) continue;
            for (File* f : kv.second) {
                const std::string st = lower(f->stem);
                const ImagePart* im = nullptr;
                for (auto& x : c.images) if (lower(x.name) == st) { im = &x; break; }
                if (im) {
                    if (png_same_pixels(f->p, im->w, im->h, im->rgba)) add(2, kGamePic, *f);
                    else rep.pic_paths.insert(f->slash);   // 09.11.2026 (S24): My mod lists it
                    continue;   // changed: the format check below
                }
                if (f0.top != "screens") continue;
                int ux = 0, uy = 0;
                char tail = 0;
                if (sscanf(st.c_str(), "vram_%d_%d.pn%c", &ux, &uy, &tail) == 3) {
                    bool same = false;
                    for (auto& u : c.uploads)
                        if (u.type != 2 && u.x == ux && u.y == uy) {
                            std::vector<uint32_t> px;
                            c.vram.decode_raw15(u.x, u.y, u.w, u.h, px);
                            same = png_same_pixels(f->p, u.w, u.h, px);
                            break;
                        }
                    if (same) { add(2, kGamePic, *f); continue; }
                }
                add(0, kNoteScreen, *f);
            }
        }
    }

    // ---- what is left: does it open as what it is named
    void formats() {
        for (auto& f : files) {
            if (stopped()) return;
            if (f.done || f.seen || f.depth == 0 || !known_top(f.top)) continue;
            if (f.ext == ".PNG") {
                int w = 0, h = 0, n = 0;
                if (!stbi_info(path_u8(f.p).c_str(), &w, &h, &n)) add(3, kErrPng, f);
            } else if (f.ext == ".JSON") {
                Bytes b;
                read_file(f.p, b);
                try {
                    (void)json::parse(b.begin(), b.end());
                } catch (const std::exception& e) {
                    std::string w = e.what();
                    if (w.size() > 120) w.resize(120);
                    add(3, kErrJson, f, w);
                }
            } else if (f.ext == ".WAV" || f.ext == ".MP4") {
                uint8_t h[12] = {};
                FILE* fp = _wfopen(f.p.wstring().c_str(), L"rb");
                const size_t got = fp ? fread(h, 1, 12, fp) : 0;
                if (fp) fclose(fp);
                if (f.ext == ".WAV" && (got < 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))) add(3, kErrWav, f);
                if (f.ext == ".MP4" && (got < 8 || memcmp(h + 4, "ftyp", 4))) add(3, kErrMp4, f);
            } else if (f.ext == ".TXT" && f.top == "rooms" && lower(path_u8(f.p.filename())) == "script.txt") {
                // 01.11.2026 (STUDIO_REVIEW_1101 4.1): its format line (script_text_format)
                Bytes b;
                read_file(f.p, b);
                const int fmt = script_text_format(std::string(b.begin(), b.end()));
                if (fmt > kScriptTextFormat) add(0, kNoteScript, f, strfmt("format %d, this Studio reads up to %d", fmt, kScriptTextFormat));
            }
        }
    }

    // 01.11.2026: since v1.07 the game swaps mod textures in and out (LRU, a video memory budget); the line agreed with the game
    void limits() {
        if (rep.hd <= 57 && rep.hd_vram < (256ull << 20)) return;
        note(kNoteLimit, "", strfmt("%d changed textures, about %s of video memory when all are loaded. Mod textures: up to 512 "
                                    "visible at once (Intel GPUs: 57); others are swapped in as needed",
                                    rep.hd, human_bytes(rep.hd_vram).c_str()));
    }
};

}  // namespace

void mod_check(Disc& d, const Library& lib, const fs::path& root, const fs::path& source, CheckReport& rep,
               const std::atomic<bool>* cancel) {
    rep = CheckReport();
    rep.root = root;
    Checker c(d, lib, rep);
    c.root = root;
    c.source = source;
    c.cancel = cancel;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return;
    c.walk();
    for (auto& f : c.files) if (junk_name(f.name)) c.add(1, kJunk, f);
    c.disc_copies();
    c.places();
    c.lists();
    c.models();
    c.faces();
    c.textures();
    c.pictures();
    c.formats();
    c.limits();
}

}  // namespace dc
