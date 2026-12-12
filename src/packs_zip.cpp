// 07.12.2026 (S109): out of packs.cpp - a package from a zip and into one (zip.h); apart so that the texture pack import
// (texpacks.h) builds without the zip code
#include "packs.h"

#include <cstring>
#include <cwchar>

#include "json_inc.h"
#include "zip.h"

namespace dc {

static bool is_category(const std::string& top) {
    static const char* c[] = {"textures", "screens", "rooms", "doors", "characters", "items", "weapons", "movie", "videos",
                              "sound", "sounds", "other", "collision"};
    for (const char* x : c) if (!_stricmp(top.c_str(), x)) return true;
    return false;
}

bool pack_install_zip(const fs::path& zip, const fs::path& mods, bool replace, std::string& dir_out, bool& exists, std::string& err) {
    exists = false;
    Bytes z;
    if (!read_file(zip, z)) { err = "cannot read " + path_u8(zip); return false; }
    std::vector<ZipEntry> es;
    if (!zip_list(z, es, err)) return false;
    std::vector<const ZipEntry*> files;
    for (auto& e : es) {
        if (e.name.empty() || e.name.back() == '/') continue;
        if (!zip_name_safe(e.name)) { err = "the zip has a bad path: " + e.name; return false; }
        files.push_back(&e);
    }
    if (files.empty()) { err = "the zip is empty"; return false; }
    // where the package is: mod.json at the root, or one folder with everything (its name - the package's)
    std::string root, dir;
    bool has_json = false;
    for (auto* e : files) if (!_stricmp(e->name.c_str(), "mod.json")) has_json = true;
    if (!has_json) {
        std::string top;
        bool one = true;
        for (auto* e : files) {
            const size_t s = e->name.find('/');
            const std::string t = s == std::string::npos ? std::string() : e->name.substr(0, s);
            if (t.empty() || (!top.empty() && _stricmp(t.c_str(), top.c_str()) != 0)) { one = false; break; }
            top = t;
        }
        if (one && !top.empty() && !is_category(top)) { root = top + "/"; dir = top; }
    }
    std::string stem = path_u8(zip.stem());
    if (dir.empty()) dir = stem;
    std::string json_name;
    for (auto* e : files)
        if (!_stricmp(e->name.c_str(), (root + "mod.json").c_str())) {
            Bytes b;
            if (zip_read(z, *e, b, err)) {
                try { json_name = json::parse(b.begin(), b.end()).value("name", ""); } catch (...) {}
            }
        }
    {   // the folder name: as in the zip, without characters Windows does not take
        std::wstring w = u8path(dir).wstring(), o;
        for (wchar_t c : w) o += (c < 32 || wcschr(L"<>:\"/\\|?*", c)) ? L'_' : c;
        while (!o.empty() && (o.back() == L' ' || o.back() == L'.')) o.pop_back();
        if (o.empty()) o = L"Mod";
        if (is_category(path_u8(fs::path(o)))) o += L" mod";
        dir = path_u8(fs::path(o));
    }
    std::error_code ec;
    const fs::path target = mods / u8path(dir);
    if (fs::exists(target, ec)) {
        if (!replace) { exists = true; dir_out = dir; err = "a package named " + dir + " is there already"; return false; }
        fs::remove_all(target, ec);
        if (ec) { err = "cannot remove the old " + path_u8(target) + ": " + ec.message(); return false; }
    }
    int n = 0;
    bool wrote_json = false;
    for (auto* e : files) {
        if (e->name.size() <= root.size() || _strnicmp(e->name.c_str(), root.c_str(), root.size()) != 0) continue;
        const std::string rel = e->name.substr(root.size());
        Bytes b;
        if (!zip_read(z, *e, b, err)) return false;
        const fs::path out = target / u8path(rel);
        fs::create_directories(out.parent_path(), ec);
        if (!write_file(out, b.data(), b.size())) { err = "cannot write " + path_u8(out); return false; }
        if (!_stricmp(rel.c_str(), "mod.json")) wrote_json = true;
        n++;
    }
    if (!n) { err = "nothing in the zip for the game"; return false; }
    if (!wrote_json) {
        ModPack p;
        p.dir = dir;
        p.name = json_name.empty() ? dir : json_name;
        if (!pack_save_info(mods, p, err)) return false;
    }
    dir_out = dir;
    return true;
}

bool pack_build_zip(const fs::path& mods, const std::string& dir, const fs::path& zip, std::string& err, int* nfiles,
                    const std::set<std::string>* skip) {
    return zip_write_dir(mods / u8path(dir), zip, dir, err, nfiles, skip);
}

}  // namespace dc
