// 07.12.2026 (S109): out of hd_import.cpp - a pack that is an archive is unpacked into %TEMP% (unpack.h) and taken as a folder.
// The texture pack import inside the game (texpacks.h) takes folders only and builds without this file
#include "hd_import.h"

#include <chrono>

#include "unpack.h"

namespace dc {

void hd_import(Disc& d, const Library& lib, const fs::path& pack, const fs::path& mods, bool replace, HdReport& rep, ExportLog* log,
               const fs::path& keep_in, HdIndexShare* share) {
    std::error_code ec;
    if (!fs::is_regular_file(pack, ec) || !is_archive(pack)) {
        hd_import_dir(d, lib, pack, path_u8(pack), mods, replace, rep, log, keep_in, nullptr, share);
        return;
    }
    // an archive (unpack.h): into a folder of %TEMP%, imported from there, the folder removed
    const std::string name = path_u8(pack.filename());
    if (log) {
        std::lock_guard<std::mutex> lk(log->mu);
        log->current = "unpacking " + name;
    }
    const auto t0 = std::chrono::steady_clock::now();
    const fs::path tmp = unpack_temp_dir();
    std::string how, err;
    if (!unpack_archive(pack, tmp, how, err, log ? &log->cancel : nullptr)) {
        fs::remove_all(tmp, ec);
        if (log && log->cancel) return;
        rep.lines.push_back(name + ": " + err);
        rep.errors++;
        return;
    }
    // one folder with everything - the pack is in it (a DuckStation pack: textures\SLUS-00922 with replacements\ and config.yaml)
    fs::path root = tmp;
    for (int depth = 0; depth < 8; depth++) {
        fs::path only;
        int n = 0;
        for (auto it = fs::directory_iterator(root, ec); !ec && it != fs::directory_iterator() && n < 2; it.increment(ec), n++)
            only = it->path();
        if (n != 1 || !fs::is_directory(only, ec)) break;
        root = only;
    }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    hd_import_dir(d, lib, root, name, mods, replace, rep, log, keep_in, nullptr, share);
    rep.lines.insert(rep.lines.begin(), strfmt("%s: unpacked by %s in %.0f s", name.c_str(), how.c_str(), secs));
    fs::remove_all(tmp, ec);
}

}  // namespace dc
