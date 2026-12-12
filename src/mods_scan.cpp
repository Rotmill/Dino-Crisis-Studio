// 02.11.2026 (STUDIO_REVIEW_1101 item 20, the rest): what the game takes from the layers of mods, looked at in its own thread -
// see mods_scan.h.
#include "mods_scan.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <sstream>

#include "mods_view.h"
#include "packs.h"
#include "synth.h"

namespace dc {

namespace {

const uint64_t kF0 = 0xCBF29CE484222325ull;

uint64_t fnv(uint64_t h, const void* p, size_t n) {
    const uint8_t* b = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001B3ull; }
    return h;
}

// the layers of mods in the game's order (packs.h, dc_mods.c): its own files, then the packages that are on as
// load_order.txt lists them ("-" in front - off), the ones it does not list after them by name. 02.11.2026 (b2 fixes, finding 5):
// the one order of the Mods manager and the game (packs.cpp pack_order: names case aside, a BOM skipped, no gap after "-")
std::vector<std::pair<fs::path, std::string>> game_layers(const fs::path& root) {
    std::vector<std::pair<fs::path, std::string>> out;
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return out;
    out.push_back({root, "mods"});
    for (auto& p : pack_order(root))
        if (p.second) out.push_back({root / u8path(p.first), "mods\\" + p.first});
    return out;
}

// 02.11.2026 (b2 fixes, finding 1): a path from the text of a list (index.txt) without an exception - fs::u8path throws on bytes
// that are not UTF-8 (a list saved as ANSI); false: the line is left out
bool u8path_ok(const std::string& s, fs::path& out) {
    try {
        out = u8path(s);
        return true;
    } catch (...) {
        return false;
    }
}

// 02.11.2026 (b2 fixes, finding 1): the entries of a folder; an error mid-listing (the folder deleted meanwhile) ends the listing
// (the ++ of a range-for throws then)
template <class F>
void each_in(const fs::path& dir, F&& f) {
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) f(*it);
}

using Layers = std::vector<std::pair<fs::path, std::string>>;

std::string bslash(std::string s) {
    std::replace(s.begin(), s.end(), '/', '\\');
    return s;
}

uint64_t file_stamp(const fs::path& p, uintmax_t* size) {
    std::error_code ec;
    const uintmax_t sz = fs::file_size(p, ec);
    if (ec) return 0;
    const auto t = fs::last_write_time(p, ec);
    if (ec) return 0;
    const long long c = (long long)t.time_since_epoch().count();
    uint64_t h = fnv(fnv(kF0, &sz, sizeof sz), &c, sizeof c);
    if (size) *size = sz;
    return h ? h : 1;
}

MvFile mv_file(const fs::path& f, const Layers& g, size_t li, const std::string& rel) {
    MvFile m;
    m.file = f;
    m.rel = g[li].second + "\\" + bslash(rel);
    m.pack = li ? path_u8(g[li].first.filename()) : std::string();
    m.stamp = file_stamp(f, nullptr);
    return m;
}

// a path of the game's view of mods (data\mods_view): the file of the last layer that has it
bool view_find(const Layers& g, const std::string& rel, MvFile& out) {
    std::error_code ec;
    fs::path r;
    if (!u8path_ok(bslash(rel), r)) return false;   // 02.11.2026 (b2 fixes): a name of screens\index.txt that is not UTF-8
    for (size_t li = g.size(); li-- > 0;) {
        const fs::path f = g[li].first / r;
        if (fs::is_regular_file(f, ec)) { out = mv_file(f, g, li, rel); return true; }
    }
    return false;
}

// the subfolders of a folder of the view (every layer's), in the order Windows lists them (by name, case aside)
std::vector<std::string> view_dirs(const Layers& g, const std::string& rel) {
    std::map<std::string, std::string> by;
    std::error_code ec;
    for (auto& l : g)
        each_in(l.first / u8path(bslash(rel)), [&](const fs::directory_entry& e) {
            if (e.is_directory(ec)) {
                const std::string n = path_u8(e.path().filename());
                if (!n.empty() && n[0] != '.') by.emplace(upper(n), n);
            }
        });
    std::vector<std::string> out;
    for (auto& kv : by) out.push_back(kv.second);
    return out;
}

// the names (upper case) of the files with this extension in a folder of the view
std::set<std::string> view_names(const Layers& g, const std::string& rel, const char* ext) {
    std::set<std::string> out;
    std::error_code ec;
    for (auto& l : g)
        each_in(l.first / u8path(bslash(rel)), [&](const fs::directory_entry& e) {
            if (e.is_regular_file(ec) && upper(path_u8(e.path().extension())) == ext) out.insert(upper(path_u8(e.path().filename())));
        });
    return out;
}

// the V3 folder of a file of the game, looked at when the new one has no such file (dc_mods.c old_cat_of)
std::string old_cat(const DiscFile& f) {
    const std::string& n = f.name;
    if (f.dir == "/PSX/MOVIE/") return "videos";
    if (f.dir == "/PSX/DATA_XA/") return "sounds\\speech";
    if (f.dir != "/PSX/DATA/" || n.size() < 3) return std::string();
    if (n[0] == 'M' && (n[1] == 'E' || n[1] == 'F') && isxdigit((unsigned char)n[2])) return "sounds\\effects";
    if (n[0] == 'M' && n[2] == '_') return "sounds\\stage";
    return std::string();
}

}  // namespace

uint64_t mv_screen_key(const uint8_t* px16) {
    uint64_t key = kF0;
    for (int i = 0; i < 320 * 240; i++) {
        const uint16_t c = le16(px16 + i * 2) & 0x7FFF;
        key ^= (uint8_t)c; key *= 0x100000001B3ull;
        key ^= (uint8_t)(c >> 8); key *= 0x100000001B3ull;
    }
    return key;
}

std::pair<uint64_t, uint32_t> mv_sample_key(const uint8_t* body, uint32_t body_size, uint32_t off) {
    uint32_t n = 0;
    for (uint32_t b = off; b + 16 <= body_size; b += 16) {
        n += 16;
        if (body[b + 1] & 1) break;
    }
    return {off < body_size ? fnv(kF0, body + off, n) : kF0, n};
}

// ---------------------------------------------------------------- the thread
void ModScanner::request(Disc* d, const fs::path& mods_root) {
    std::lock_guard<std::mutex> lk(mu_);
    disc_ = d;
    root_ = mods_root;
    want_ = true;
    if (!th_.joinable()) {
        quit_ = false;
        th_ = std::thread([this] { run(); });
    }
    cv_.notify_one();
}

MvScanP ModScanner::take() {
    std::lock_guard<std::mutex> lk(mu_);
    MvScanP r = std::move(done_);
    done_.reset();
    return r;
}

bool ModScanner::busy() const {
    std::lock_guard<std::mutex> lk(mu_);
    return want_ || running_ || done_ != nullptr;
}

void ModScanner::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        quit_ = true;
        want_ = false;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    std::lock_guard<std::mutex> lk(mu_);
    done_.reset();
    running_ = false;
    model_cache_.clear();   // of the old disc (another image may have other files under the same names)
    snd_cache_.clear();
}

void ModScanner::run() {
    std::unique_lock<std::mutex> lk(mu_);
    for (;;) {
        cv_.wait(lk, [&] { return quit_ || want_; });
        if (quit_) return;
        want_ = false;
        running_ = true;
        Disc* d = disc_;
        const fs::path root = root_;
        lk.unlock();
        MvScanP s;
        // 02.11.2026 (b2 fixes, finding 1): an error of the folders ends this look, never the Studio (an exception left on this
        // thread is std::terminate): a look without mods that says why
        try {
            if (d) s = scan(*d, root);
        } catch (const std::exception& e) {
            auto m = std::make_shared<MvScan>();
            m->err = e.what();
            s = m;
        } catch (...) {
            auto m = std::make_shared<MvScan>();
            m->err = "?";
            s = m;
        }
        lk.lock();
        running_ = false;
        if (!quit_ && s) done_ = std::move(s);
    }
}

MvScanP ModScanner::scan(Disc& d, const fs::path& root) {
    const auto t0 = std::chrono::steady_clock::now();
    auto s = std::make_shared<MvScan>();
    const Layers g = game_layers(root);
    // the views' order: the game's backwards - the last package that is on wins, its own files last (dc_mods.c)
    for (auto it = g.rbegin(); it != g.rend(); ++it) { s->layers.push_back(it->first); s->names.push_back(it->second); }
    std::error_code ec;
    std::unordered_map<std::string, uint64_t> stamps;   // a folder looked at once a scan
    auto dir_stamp = [&](const fs::path& dir) {
        const std::string k = upper(path_u8(dir));
        auto it = stamps.find(k);
        if (it != stamps.end()) return it->second;
        const uint64_t st = fs::is_directory(dir, ec) ? mv_dir_stamp(dir) : 0;
        stamps.emplace(k, st);
        return st;
    };
    // the build's lists of every layer (index.txt): actor|group key path [tab node] [tab actor=...]
    for (size_t li = 0; li < s->layers.size(); li++)
        each_in(s->layers[li], [&](const fs::directory_entry& dd) {
            if (!dd.is_directory(ec)) return;
            const std::string nm = upper(path_u8(dd.path().filename()));
            if (nm == "TEXTURES" || nm == "SCREENS") return;   // their own lists (as the game)
            const fs::path ip = dd.path() / "index.txt";
            Bytes b;
            if (!fs::is_regular_file(ip, ec) || !read_file(ip, b)) return;
            std::istringstream in(std::string(b.begin(), b.end()));
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty() || line[0] == '#') continue;
                std::vector<std::string> tab;
                for (size_t a = 0;;) {
                    const size_t t = line.find('\t', a);
                    tab.push_back(line.substr(a, t == std::string::npos ? std::string::npos : t - a));
                    if (t == std::string::npos) break;
                    a = t + 1;
                }
                std::istringstream h(tab[0]);
                std::string kind, key, path;
                h >> kind >> key;
                std::getline(h, path);
                const size_t p0 = path.find_first_not_of(' ');
                path = p0 == std::string::npos ? std::string() : path.substr(p0);
                if ((kind != "actor" && kind != "group") || key.empty() || path.empty()) continue;
                std::string node;
                bool only = false;
                for (size_t t = 1; t < tab.size(); t++) {
                    if (tab[t].rfind("actor=", 0) == 0) only = true;
                    else if (!tab[t].empty()) node = tab[t];
                }
                if (only) continue;   // with some costumes of Regina only (a weapon in her hand): not in these views
                const uint64_t k = strtoull(key.c_str(), nullptr, 16);
                const auto at = std::make_pair(kind == "actor" ? 0 : 1, k);
                if (s->idx.count(at)) continue;   // the first layer keeps it
                fs::path rp;
                if (!u8path_ok(path, rp)) { s->skipped++; continue; }   // 02.11.2026 (b2 fixes): not UTF-8 (the game cannot open it either)
                MvScanIdx x;
                x.layer = (int)li;
                x.rel = path;
                x.node = node;
                const fs::path f = s->layers[li] / rp;
                x.exists = fs::is_regular_file(f, ec);
                x.stamp = x.exists ? dir_stamp(f.parent_path()) : 0;
                s->idx.emplace(at, x);
            }
        });
    // the model folders of every layer (names.txt: <category>/<id>): their stamps, the model the game takes there (read again
    // only when the stamp changed)
    for (size_t li = 0; li < s->layers.size(); li++)
        for (const char* cat : {"characters", "weapons", "items", "doors", "rooms"})
            each_in(s->layers[li] / cat, [&](const fs::directory_entry& e) {
                if (!e.is_directory(ec)) return;
                const std::string id = path_u8(e.path().filename());
                MvScanDir md;
                md.stamp = dir_stamp(e.path());
                if (!md.stamp) return;
                auto& mc = model_cache_[upper(path_u8(e.path()))];
                if (mc.first != md.stamp) mc = {md.stamp, mv_model_in(e.path(), id)};
                md.model = mc.second;
                s->dirs[strfmt("%d|", (int)li) + upper(std::string(cat) + "/" + id)] = md;
            });
    // files of the game replaced as they are (dc_mods.c mod_open): <category>\<NAME> of the view, then the V3 folder; a data file
    // no bigger than its sectors (a room may be bigger: virtual sectors), a stream of whole raw sectors
    {
        static const char* const cats[] = {"rooms", "doors", "characters", "items", "screens", "movie", "sound\\bgm", "sound\\se",
                                           "sound\\voice", "other", "sounds\\effects", "sounds\\stage", "sounds\\speech", "videos"};
        std::map<std::string, std::pair<size_t, fs::path>> have;   // CATEGORY\NAME -> the last layer's file
        for (size_t li = 0; li < g.size(); li++)
            for (const char* cat : cats)
                each_in(g[li].first / u8path(cat), [&](const fs::directory_entry& e) {
                    if (e.is_regular_file(ec)) have[upper(std::string(cat) + "\\" + path_u8(e.path().filename()))] = {li, e.path()};
                });
        for (const DiscFile& f : d.files) {
            if (f.cat.empty()) continue;
            std::string cat = f.cat;
            auto it = have.find(upper(cat + "\\" + f.name));
            if (it == have.end() && !old_cat(f).empty()) { cat = old_cat(f); it = have.find(upper(cat + "\\" + f.name)); }
            if (it == have.end()) continue;
            uintmax_t sz = 0;
            if (!file_stamp(it->second.second, &sz)) continue;
            const bool ok = f.stream ? (sz == (uintmax_t)f.nsec * 2352u || sz == (uintmax_t)f.nsec * 2336u)
                                     : (sz > 0 && (sz <= (uintmax_t)f.nsec * 2048u || f.cat == "rooms"));
            if (ok) s->files[upper(f.name)] = mv_file(it->second.second, g, it->second.first, cat + "\\" + path_u8(it->second.second.filename()));
        }
    }
    // screens from PNG: screens\index.txt of every layer by lines (the key - width, height, key; the last layer's line), the
    // picture - the view's file (gpu_vk_raster.cpp trep_read_lines)
    {
        std::map<std::tuple<int, int, uint64_t>, std::string> lines;
        for (size_t li = 0; li < g.size(); li++) {
            Bytes b;
            if (!read_file(g[li].first / "screens" / "index.txt", b)) continue;
            std::istringstream in(std::string(b.begin(), b.end()));
            std::string line;
            while (std::getline(in, line)) {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
                if (line.empty() || line[0] == '#') continue;
                int w = 0, h = 0, pos = 0;
                unsigned long long key = 0;
                if (sscanf(line.c_str(), "%d %d %llx %n", &w, &h, &key, &pos) < 3 || pos <= 0 || w <= 0 || h <= 0 || w > 1024 || h > 512) continue;
                lines[{w, h, (uint64_t)key}] = line.substr((size_t)pos);
            }
        }
        for (auto& kv : lines) {
            MvFile mf;
            if (view_find(g, "screens\\" + kv.second, mf)) s->screens[kv.first] = mf;
        }
    }
    // sounds from WAV (dc_mods.c audio_init): the folders of effects and music in the game's order; a file of the game with WAV
    // next to its samples is read as the game reads it (its file of mods first); the first WAV of a sample's bytes plays
    {
        static const char* const groups[] = {"sound\\se\\room", "sound\\se\\door", "sound\\se\\weapon", "sound\\se\\common", "sound\\bgm"};
        for (int gi = 0; gi < 5; gi++) {
            const bool bgm = gi == 4;
            for (const std::string& stem : view_dirs(g, groups[gi])) {
                const DiscFile* f = d.find(stem + ".DAT");
                if (!f || f->stream) continue;
                const std::string dir = std::string(groups[gi]) + "\\" + stem;
                const std::string idir = bgm ? dir + "\\instruments" : dir;
                const std::set<std::string> wavs = view_names(g, idir, ".WAV");
                const std::set<std::string> songs = bgm ? view_names(g, dir, ".WAV") : std::set<std::string>();
                if (wavs.empty() && songs.empty()) continue;
                SndOf& so = snd_cache_[upper(f->name)];
                auto rep = s->files.find(upper(f->name));
                const uint64_t st = rep != s->files.end() ? rep->second.stamp : 1;   // 1: the disc's file
                if (so.stamp != st) {   // its banks and songs as content.cpp add_banks numbers them (the game's snd_scan_file too)
                    so = SndOf();
                    so.stamp = st;
                    Bytes raw;
                    if (rep != s->files.end() ? read_file(rep->second.file, raw) : d.read_file(*f, raw)) {
                        const std::vector<DatEntry> ents = parse_container(raw);
                        for (size_t i = 0; i < ents.size(); i++) {
                            const DatEntry& h = ents[i];
                            if (h.type == 5) so.songs.push_back(song_key(&raw[h.offset], h.size));
                            if (h.type != 3) continue;
                            for (size_t k = i + 1; k < ents.size(); k++) {
                                const DatEntry& b = ents[k];
                                if (b.type != 4 || b.dest != h.dest) continue;
                                Vab v;
                                if (parse_vab(&raw[h.offset], h.size, &raw[b.offset], b.size, b.dest, v)) {
                                    for (size_t si = 0; si < v.samples.size(); si++) {
                                        const auto key = mv_sample_key(&raw[b.offset], b.size, v.samples[si].off);
                                        so.smp.emplace_back(so.nbanks, (int)si, key.first, key.second);
                                    }
                                    so.nbanks++;
                                }
                                break;
                            }
                        }
                    }
                }
                for (auto& [bi, si, h, n] : so.smp) {   // bankK_NNN.wav (more than one bank), NNN.wav (export.cpp sample_wav_path)
                    const std::string nm = so.nbanks > 1 ? strfmt("bank%d_%03d.wav", bi, si) : strfmt("%03d.wav", si);
                    if (!wavs.count(upper(nm)) || s->samples.count({h, n})) continue;
                    MvFile mf;
                    if (view_find(g, idir + "\\" + nm, mf)) s->samples[{h, n}] = mf;
                }
                for (size_t q = 0; q < so.songs.size(); q++) {   // song_N.wav: N - the record of the sequence in the file
                    const std::string nm = strfmt("song_%d.wav", (int)q);
                    if (!songs.count(upper(nm)) || s->songs.count(so.songs[q])) continue;
                    MvFile mf;
                    if (view_find(g, dir + "\\" + nm, mf)) s->songs[so.songs[q]] = mf;
                }
            }
        }
        // XA channels: speech (sound\voice\STAGE0N), noises (sound\se\STAGE00) - chNN.wav, the first one found plays
        for (const char* xd : {"sound\\voice", "sound\\se"})
            for (const std::string& stem : view_dirs(g, xd)) {
                const DiscFile* f = d.find(stem + ".XAS");
                if (!f) continue;
                const std::set<std::string> wavs = view_names(g, std::string(xd) + "\\" + stem, ".WAV");
                for (int ch = 0; ch < 32; ch++) {
                    const std::string nm = strfmt("ch%02d.wav", ch);
                    if (!wavs.count(upper(nm)) || s->xa.count({upper(stem), ch})) continue;
                    MvFile mf;
                    if (view_find(g, std::string(xd) + "\\" + stem + "\\" + nm, mf)) s->xa[{upper(stem), ch}] = mf;
                }
            }
        // movies: movie\<NAME>\<NAME>.mp4 instead of the game's (its sound - on the movie's XA channel; dc_mods.c movie_init)
        for (const DiscFile& f : d.files) {
            if (f.cat != "movie") continue;
            MvFile mf;
            if (view_find(g, "movie\\" + f.stem + "\\" + f.stem + ".mp4", mf)) s->movies[upper(f.stem)] = mf;
        }
    }
    s->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return s;
}

}  // namespace dc
