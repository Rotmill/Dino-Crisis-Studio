// Образ диска: .bin (сырые сектора 2352) или .iso (2048), .cue — берём первый FILE. ISO9660 — как dc_mods.c игры.
#include "core.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace dc {

// ---------------------------------------------------------------- utils
// 07.12.2026 (S109): C++20 (the game builds the texture pack import with it) - u8string() is std::u8string there
#if defined(__cpp_char8_t)
fs::path u8path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string path_u8(const fs::path& p) {
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}
#else
fs::path u8path(const std::string& s) { return fs::u8path(s); }
std::string path_u8(const fs::path& p) { return p.u8string(); }
#endif

bool read_file(const fs::path& p, Bytes& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    std::streamoff n = f.tellg();
    if (n < 0) return false;
    f.seekg(0);
    out.resize((size_t)n);
    if (n > 0) f.read((char*)out.data(), n);
    return (bool)f || f.eof();
}

// 22.12.2026 (S182, the audit): write_file opened the file itself anew (its old text gone at once) and never looked at the end of
// the write: with the disk full the file was left empty and Save said it was saved
namespace {
// what the stream holds, down to the disk; false - the disk is full or failing (a drive with no such call - true, as before)
bool to_disk(FILE* f) {
#if defined(_WIN32)
    if (_commit(_fileno(f)) == 0) return true;
    const unsigned long e = _doserrno;   // disk full, handle disk full, quota, CRC, I/O device
    return e != 112 && e != 39 && e != 1295 && e != 23 && e != 1117;
#else
    return fsync(fileno(f)) == 0 || (errno != ENOSPC && errno != EIO);
#endif
}

// the bytes into p, opened anew: 1 - all of them there, 0 - it did not open (nothing touched), -1 - it opened and they did not go in
int write_here(const fs::path& p, const void* data, size_t n, bool disk) {
#if defined(_WIN32)
    FILE* f = _wfopen(p.c_str(), L"wb");
#else
    FILE* f = std::fopen(p.c_str(), "wb");
#endif
    if (!f) return 0;
    bool ok = n == 0 || std::fwrite(data, 1, n, f) == n;
    ok = std::fflush(f) == 0 && ok;
    if (ok && disk) ok = to_disk(f);
    ok = std::fclose(f) == 0 && ok;
    return ok ? 1 : -1;
}
}  // namespace

bool write_file(const fs::path& p, const void* data, size_t n, int how) {
    std::error_code ec, e2;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    const bool disk = (how & WF_DISK) != 0;
    const fs::path tmp = fs::path(p).concat(".tmp");
    static const char* const full = std::getenv("DCME_WRITE_FAIL");   // the checks: a file of that name does not fit the disk
    const int t = full && *full && path_u8(p.filename()) == full ? (write_here(tmp, data, n / 2, disk), -1) : write_here(tmp, data, n, disk);
    if (t < 0) {   // the disk: the old file stays
        fs::remove(tmp, e2);
        return false;
    }
    if (t == 0) return (how & WF_WHOLE) ? false : write_here(p, data, n, disk) > 0;   // no new file in that folder: into the file itself
    for (int i = 0; i < 12; i++) {   // another program reading the old one at this moment: again a little later
        fs::rename(tmp, p, ec);
        if (!ec) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    int r = 0;
    if (!(how & WF_WHOLE)) r = write_here(p, data, n, disk);   // held open for longer: into the file itself, as before
    if (r >= 0) fs::remove(tmp, e2);   // -1: the old one is cut - the whole one stays beside it
    return r > 0;
}

bool write_text(const fs::path& p, const std::string& s, int how) { return write_file(p, s.data(), s.size(), how); }

std::string put_aside(const fs::path& p) {
    std::error_code ec;
    if (!fs::exists(p, ec)) return std::string();
    for (int i = 1; i < 100; i++) {
        const fs::path to = fs::path(p).concat(i == 1 ? std::string(".bak") : strfmt(".%d.bak", i));
        if (fs::exists(to, ec)) continue;
        fs::rename(p, to, ec);
        return ec ? std::string() : path_u8(to.filename());
    }
    return std::string();
}

bool put_back(const fs::path& p, const std::string& bak) {
    std::error_code ec;
    if (bak.empty()) return false;
    fs::remove(p, ec);   // what a failed write left there
    fs::rename(p.parent_path() / u8path(bak), p, ec);
    return !ec;
}

bool remove_gone(const fs::path& p) {
    if (p.empty()) return true;
    for (int i = 0; i < 12; i++) {   // another program reading it at this moment: again a little later
        std::error_code ec, e2;
        fs::remove(p, ec);
        if (fs::symlink_status(p, e2).type() == fs::file_type::not_found) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    return false;
}

std::string strfmt(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) return std::string();
    if ((size_t)n < sizeof buf) return std::string(buf, (size_t)n);
    std::string s((size_t)n + 1, '\0');
    va_start(ap, fmt);
    vsnprintf(&s[0], s.size(), fmt, ap);
    va_end(ap);
    s.resize((size_t)n);
    return s;
}

std::string upper(std::string s) {
    for (auto& c : s) c = (char)toupper((unsigned char)c);
    return s;
}

// SHA-1 (для удаления повторов текстур и сэмплов)
namespace {
struct Sha1 {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    uint8_t buf[64];
    uint64_t len = 0;
    size_t bl = 0;
    static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
    void block(const uint8_t* p) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    void add(const uint8_t* p, size_t n) {
        len += n;
        while (n) {
            size_t k = std::min(n, 64 - bl);
            memcpy(buf + bl, p, k);
            bl += k; p += k; n -= k;
            if (bl == 64) { block(buf); bl = 0; }
        }
    }
    std::string hex() {
        uint64_t bits = len * 8;
        uint8_t pad = 0x80;
        add(&pad, 1);
        uint8_t z = 0;
        while (bl != 56) add(&z, 1);
        uint8_t L[8];
        for (int i = 0; i < 8; i++) L[i] = (uint8_t)(bits >> (56 - 8 * i));
        add(L, 8);
        char s[41];
        for (int i = 0; i < 5; i++) snprintf(s + i * 8, 9, "%08x", h[i]);
        return std::string(s, 40);
    }
};
}  // namespace

std::string sha1_hex(const void* data, size_t n) {
    Sha1 s;
    s.add((const uint8_t*)data, n);
    return s.hex();
}

// ---------------------------------------------------------------- категории = подпапки mods и source
// 05.10.2026 (игрок: структура PC-версии — как образец): Movie → movie, Sound\BGM/SE/VOICE → sound\bgm, sound\se,
// sound\voice. Все ME*/MF*/MR*/MS*/MT*/M__* на PS1 — музыкальные банки (у PC это треки Sound\BGM me_XX, mf_XX…),
// STAGE00.XAS — шумы и гул (не речь), STAGE01..06.XAS — речь.
const char* const kModCategories[] = {"characters", "weapons", "items", "rooms", "doors", "screens", "movie",
                                      "sound\\bgm", "sound\\se", "sound\\voice",
                                      "textures", "collision", "other", nullptr};

const char* category_of(const std::string& dir, const std::string& name, bool* stream) {
    *stream = false;
    const char* n = name.c_str();
    if (dir == "/PSX/MOVIE/") { *stream = true; return "movie"; }
    if (dir == "/PSX/DATA_XA/") { *stream = true; return name == "STAGE00.XAS" ? "sound\\se" : "sound\\voice"; }
    // программа игры (таблицы дверей, предметов, тексты) и оверлеи этапов (ростер динозавров) — в other
    if (dir == "/" && upper(name) == "SLUS_009.22") return "other";
    if (dir == "/PSX/BIN/" && n[0] == 'S' && n[1] == 'T' && n[2] >= '1' && n[2] <= '9' && !strcmp(n + 3, ".BIN")) return "other";
    if (dir != "/PSX/DATA/") return nullptr;
    if (n[0] == 'S' && n[1] == 'T' && isxdigit((unsigned char)n[2])) return "rooms";
    if (!strncmp(n, "DOOR", 4) || !strncmp(n, "UP", 2) || !strncmp(n, "DOWN", 4) || !strncmp(n, "WIRE", 4)) return "doors";
    if (!strncmp(n, "CORE", 4) ||
        ((n[0] == 'P' || n[0] == 'H') && isdigit((unsigned char)n[1]) && isdigit((unsigned char)n[2]) && n[3] == '.'))
        return "characters";
    if (!strncmp(n, "ITEM", 4)) return "items";
    if (n[0] == 'M' && n[1] && strchr("EFRST_", n[1]) && (n[2] == '_' || isxdigit((unsigned char)n[2]))) return "sound\\bgm";
    if (!strncmp(n, "DEMO", 4)) return "other";
    return "screens";
}

// ---------------------------------------------------------------- Disc
Disc::~Disc() { close(); }

void Disc::close() {
    std::lock_guard<std::mutex> lk(mu_);
    if (fp_) fclose(fp_);
    fp_ = nullptr;
    files.clear();
    dino_crisis = false;
    exe_name.clear();   // (S157)
    version_id.clear();
    version_name.clear();
    v11 = false;
}

// ---------------------------------------------------------------- 16.12.2026 (S157) the disc's version
// The versions the game's installer knows (Installer\_source\mod\versions\<id>\version.txt), by the boot program's sha1 (the
// installer's sha256 of the same files: r56\s157_all_discs\exe_table.txt). jp and jp_sru share their program: SRU's speech tells
// them apart (its print, as the installer takes it). PT-BR's program boots by a 4 KB stub and its files are not in the ISO
// directory: their places as the installer lists them (disc_lists.inc)
namespace {
struct DiscVer {
    const char* sha1;
    const char* id;
    const char* name;
};
const DiscVer kDiscVers[] = {
    {"1c9c3bcce8ab39373419819b6079bf1eaf4361fc", "usa11", "Dino Crisis (USA) v1.1"},
    {"a831c698c82cc95da6c5c3e4661820096c428d4b", "usa10", "Dino Crisis (USA) v1.0"},
    {"6631587f0c1921c0c77801722e4d8a62ad421cd8", "eu_pal", "Dino Crisis (Europe) PAL, English"},
    {"25fd42934dc9a0ac0bd973e53a914a6c038d6ec3", "it_pal", "Dino Crisis (Italy) PAL"},
    {"6653875cf7d888b6bba120c090d14befe7b31c34", "es_pal", "Dino Crisis (Spain) PAL"},
    {"9d432018d85e43d1a785ff7ba8f71db69d3e43b4", "es_pal2", "Dino Crisis (Spain) PAL"},
    {"d808f58f25b325a4e6ad875daf980c9069bda905", "ru_vit", "Dino Crisis (Russian, VIT / Akella)"},
    {"50c01c6534664eaf4fb6ec7cfbf112d07cfbd152", "fr_pal", "Dino Crisis (France) PAL"},
    {"9253b7864d983c29d1462f11aa66097615efe4ee", "de_pal", "Dino Crisis (Germany) PAL"},
    {"610fee67c86a920b457463ebfc831f48d9535bf5", "jp", "Dino Crisis (Japan)"},
    {"3a3d175db037bd49c94feda8ac1d6cbb3cf02cba", "ru_vit2", "Dino Crisis (Russian, VIT / Akella, v2)"},
    {"a645f63f98a7d9b6b4651e5bbdfb69924db3ba72", "ru_vit3", "Dino Crisis (Russian, ViT v3 / Akella)"},
    {"279a1d9ce28f3203d7b0d22715bb37a3d13ab555", "ru_vector", "Dino Crisis (Russian, Vector)"},
    {"5eb2cb230ef8ea33ebbdc1ae4c998903f4f12884", "ru_goldenleon", "Dino Crisis (Russian, Golden Leon)"},
    {"b577d052f88a3027d68581e295cc1b707f4d6122", "ru_enterity", "Dino Crisis (Russian, Enterity)"},
    {"a3c90277ab667cdb5f0cb132267e20020edc0b58", "ru_rgr", "Dino Crisis (Russian, RGR Studio)"},
    {"8422eaa655b1a159af4772fac9e514132f270308", "ru_paradox", "Dino Crisis (Russian, Paradox)"},
    {"c35ca51ece16b7ea27e6f8680e5fd6c8cbad4c06", "ru_akella", "Dino Crisis (Russian, Akella)"},
    {"56ba7e662a2e96922d6ae8c54e1bd9262463c83f", "pt_br", "Dino Crisis (Brazilian Portuguese, fan translation v1.3)"},
    {"7972bd4480466001c3d2793eac46a4ee72f858c6", "ar", "Dino Crisis (Arabic, abodora)"},
    {"7e384ff5a2daca9a98ec0f8031f70f147be0ce00", "es_pal3", "Dino Crisis (Spain) PAL"},
    {"fb68f8b9a921578f14c6360ec662a877f80a7fcc", "pl", "Dino Crisis (Polish, fan translation 0.9.0-beta.1)"},
    {"1adc3ed42703f017d7375792a180f993dec1846a", "pt_br_dub", "Dino Crisis (Brazilian Portuguese, fan translation v1.3 and fan dub)"},
};
#include "disc_lists.inc"

uint32_t crc32_add(uint32_t crc, const uint8_t* p, size_t n) {   // zlib's crc32(data, crc)
    crc = ~crc;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
}  // namespace

static std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

bool Disc::open(const fs::path& path, std::string& err) {
    close();
    fs::path bin = path;
    std::string ext = upper(path_u8(path.extension()));
    if (ext == ".CUE") {
        std::ifstream f(path);
        if (!f) { err = "cue"; return false; }
        std::string line, name;
        while (std::getline(f, line)) {
            std::string t = trim(line);
            if (upper(t.substr(0, 5)) == "FILE ") {
                size_t q1 = t.find('"'), q2 = t.rfind('"');
                if (q1 != std::string::npos && q2 > q1) name = t.substr(q1 + 1, q2 - q1 - 1);
                else {
                    std::istringstream is(t.substr(5));
                    is >> name;
                }
                break;
            }
        }
        if (name.empty()) { err = "cue: FILE"; return false; }
        bin = path.parent_path() / u8path(name);
    }
    FILE* fp = _wfopen(bin.wstring().c_str(), L"rb");
    if (!fp) { err = "open: " + path_u8(bin); return false; }
    _fseeki64(fp, 0, SEEK_END);
    fsize_ = (uint64_t)_ftelli64(fp);
    _fseeki64(fp, 0, SEEK_SET);
    uint8_t head[16] = {};
    fread(head, 1, 16, fp);
    static const uint8_t sync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    raw2352 = memcmp(head, sync, 12) == 0;
    {
        std::lock_guard<std::mutex> lk(mu_);
        fp_ = fp;
    }
    image_path = bin;
    uint8_t pvd[2048];
    if (!read_user(16, pvd) || memcmp(pvd + 1, "CD001", 5) != 0) {
        err = "iso9660";
        close();
        return false;
    }
    walk(le32(pvd + 156 + 2), le32(pvd + 156 + 10), "/", 0);
    std::sort(files.begin(), files.end(), [](const DiscFile& a, const DiscFile& b) { return a.lba < b.lba; });
    // SYSTEM.CNF → имя EXE
    if (const DiscFile* cnf = find_path("/SYSTEM.CNF")) {
        Bytes b;
        if (read_file(*cnf, b)) {
            std::string s(b.begin(), b.end());
            size_t p = s.find("cdrom:");
            if (p != std::string::npos) {
                size_t a = s.find_first_not_of("\\/", p + 6);
                size_t e = s.find(';', a);
                if (a != std::string::npos) exe_name = s.substr(a, (e == std::string::npos ? s.size() : e) - a);
            }
        }
    }
    // 16.12.2026 (S157): the version by the boot program's sha1
    if (const DiscFile* x = exe_name.empty() ? nullptr : find(upper(exe_name))) {
        Bytes b;
        if (x->size <= (8u << 20) && read_file(*x, b)) {
            const std::string h = sha1_hex(b.data(), b.size());
            for (const DiscVer& v : kDiscVers)
                if (h == v.sha1) {
                    version_id = v.id;
                    version_name = v.name;
                    break;
                }
        }
    }
    // jp_sru: the Japanese program with SRU's Russian speech - the print of STAGE01.XAS as the installer takes it (CRC32 of channel 1's
    // first 8 sectors: lba + 1 + 32 k, the 2048 bytes after each one's 24-byte head)
    if (version_id == "jp" && raw2352)
        if (const DiscFile* s = find_path("/PSX/DATA_XA/STAGE01.XAS")) {
            uint32_t crc = 0;
            uint8_t r[2352];
            bool ok = true;
            for (int k = 0; k < 8 && ok; k++) {
                ok = read_raw(s->lba + 1 + 32u * (uint32_t)k, r);
                if (ok) crc = crc32_add(crc, r + 24, 2048);
            }
            if (ok && crc == 0xA4B95C0DU) {
                version_id = "jp_sru";
                version_name = "Dino Crisis (Japan, Russian voice-over SRU)";
            }
        }
    // PT-BR: its files where the installer's list puts them (none listed by the directory; the image long enough for all of them)
    if ((version_id == "pt_br" || version_id == "pt_br_dub") && !find_path("/PSX/DATA/ST100.DAT")) {
        const DiscListRow* L = version_id == "pt_br" ? kList_pt_br : kList_pt_br_dub;
        const size_t n = version_id == "pt_br" ? sizeof kList_pt_br / sizeof kList_pt_br[0] : sizeof kList_pt_br_dub / sizeof kList_pt_br_dub[0];
        const uint64_t secs = fsize_ / (raw2352 ? 2352u : 2048u);
        bool fits = true;
        for (size_t i = 0; i < n; i++) fits = fits && (uint64_t)L[i].lba + (L[i].size + 2047u) / 2048u <= secs;
        for (size_t i = 0; fits && i < n; i++) {
            const std::string p = "/" + upper(L[i].path);
            if (find_path(p)) continue;
            DiscFile f;
            const size_t sl = p.rfind('/');
            f.dir = p.substr(0, sl + 1);
            f.name = p.substr(sl + 1);
            f.path = p;
            const size_t dot = f.name.rfind('.');
            f.stem = dot == std::string::npos ? f.name : f.name.substr(0, dot);
            f.lba = L[i].lba;
            f.size = L[i].size;
            f.nsec = (L[i].size + 2047u) / 2048u;
            bool st = false;
            const char* c = category_of(f.dir, f.name, &st);
            f.cat = c ? c : "";
            f.stream = st;
            files.push_back(f);
        }
        std::sort(files.begin(), files.end(), [](const DiscFile& a, const DiscFile& b) { return a.lba < b.lba; });
    }
    v11 = version_id == "usa11";
    // (S157) a Dino Crisis disc: its data files, whatever its program's name (the European, Japanese, Arabic ones and Enterity's
    // were "not Dino Crisis" by the name alone); the program in the root a mod's file only on USA v1.1 (its tables, other)
    dino_crisis = find_path("/PSX/DATA/ST100.DAT") && find_path("/PSX/DATA/CORE.DAT");
    if (!v11)
        for (DiscFile& f : files)
            if (f.dir == "/" && f.cat == "other") f.cat.clear();
    return true;
}

bool Disc::read_raw(uint32_t lba, uint8_t out[2352]) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!fp_ || !raw2352) return false;
    uint64_t off = (uint64_t)lba * 2352u;
    if (off + 2352 > fsize_) return false;
    _fseeki64(fp_, (long long)off, SEEK_SET);
    return fread(out, 1, 2352, fp_) == 2352;
}

bool Disc::read_user(uint32_t lba, uint8_t out[2048]) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!fp_) return false;
    uint64_t off = raw2352 ? (uint64_t)lba * 2352u + 24u : (uint64_t)lba * 2048u;
    if (off + 2048 > fsize_) return false;
    _fseeki64(fp_, (long long)off, SEEK_SET);
    return fread(out, 1, 2048, fp_) == 2048;
}

bool Disc::read_file(const DiscFile& f, Bytes& out) {
    out.resize((size_t)f.nsec * 2048u);
    for (uint32_t i = 0; i < f.nsec; i++)
        if (!read_user(f.lba + i, out.data() + (size_t)i * 2048u)) return false;
    out.resize(f.size);
    return true;
}

const DiscFile* Disc::find(const std::string& name) const {
    std::string u = upper(name);
    for (auto& f : files)
        if (f.name == u) return &f;
    return nullptr;
}

const DiscFile* Disc::find_path(const std::string& path) const {
    std::string u = upper(path);
    for (auto& f : files)
        if (f.path == u) return &f;
    return nullptr;
}

void Disc::walk(uint32_t lba, uint32_t size, const std::string& prefix, int depth) {
    if (depth > 6 || size == 0 || size > (1u << 22)) return;
    const uint32_t nsec = (size + 2047u) / 2048u;
    Bytes d((size_t)nsec * 2048u);
    for (uint32_t i = 0; i < nsec; i++)
        if (!read_user(lba + i, d.data() + (size_t)i * 2048u)) return;
    uint32_t off = 0;
    while (off < size) {
        const uint32_t rl = d[off];
        if (rl == 0) { off = (off / 2048u + 1u) * 2048u; continue; }
        if (off + rl > nsec * 2048u || rl < 34) break;
        const uint8_t* r = d.data() + off;
        const uint32_t elba = le32(r + 2), elen = le32(r + 10);
        const uint8_t flags = r[25], nl = r[32];
        off += rl;
        if (nl == 1 && (r[33] == 0 || r[33] == 1)) continue;
        std::string nm;
        for (int i = 0; i < nl && r[33 + i] != ';'; i++) nm += (char)r[33 + i];
        nm = upper(nm);
        if (flags & 0x02) {
            walk(elba, elen, prefix + nm + "/", depth + 1);
        } else {
            DiscFile f;
            f.dir = prefix;
            f.name = nm;
            f.path = prefix + nm;
            size_t dot = nm.rfind('.');
            f.stem = dot == std::string::npos ? nm : nm.substr(0, dot);
            f.lba = elba;
            f.size = elen;
            f.nsec = (elen + 2047u) / 2048u;
            bool st = false;
            const char* c = category_of(prefix, nm, &st);
            f.cat = c ? c : "";
            f.stream = st;
            files.push_back(f);
        }
    }
}

}  // namespace dc
