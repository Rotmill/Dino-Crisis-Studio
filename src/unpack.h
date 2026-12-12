// HD packs straight from their archives (31.10.2026, player: "WEBP and packs straight from .zip/.rar - yes"): an archive into
// a folder by what Windows has - its tar (bsdtar of Windows 10 1803 and later: zip, tar; rar5 and 7z - in later ones), then
// WinRAR or 7-Zip when they are installed, a zip at last by the studio's own reader. Nothing of ours to carry.
#pragma once
#include <atomic>

#include "core.h"

namespace dc {

bool is_archive(const fs::path& p);   // .zip .rar .7z .tar .tgz .tar.gz .tar.xz .tar.bz2 (texpacks.cpp, S109)

// arc into dir (an empty folder); how - what unpacked it; err - why nothing could; cancel - stops the tool at once
bool unpack_archive(const fs::path& arc, const fs::path& dir, std::string& how, std::string& err,
                    const std::atomic<bool>* cancel = nullptr);

// a new empty folder in %TEMP% for an archive's files (leftovers of a studio closed in the middle - removed after a day)
fs::path unpack_temp_dir();

}  // namespace dc
