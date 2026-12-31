// ZIP, the reader (10.10.2026): an HD pack that comes as a zip, when Windows' own tar does not take it (unpack.cpp). No ZIP64, file names in
// UTF-8 or OEM. 22.12.2026 (S187e): the writer went with Build .zip
#pragma once
#include "core.h"

namespace dc {

struct ZipEntry {
    std::string name;      // UTF-8, '/' between folders; a folder ends with '/'
    uint32_t crc = 0, csize = 0, usize = 0, off = 0;
    uint16_t method = 0;   // 0 stored, 8 deflate
};

// the list of a zip (false - not a zip this reader takes)
bool zip_list(const Bytes& z, std::vector<ZipEntry>& out, std::string& err);
// the bytes of one entry, checked by its CRC
bool zip_read(const Bytes& z, const ZipEntry& e, Bytes& out, std::string& err);
// a name safe to put under a folder: no drive, no root, no ".." (zip-slip)
bool zip_name_safe(const std::string& n);

}  // namespace dc
