// 02.11.2026 (STUDIO_REVIEW_1101 item 20, the rest; player 01.11: "the editor window should show the applied mods: if I
// replaced a model, the editor shows the replaced model; textures too, and so on"). What the game takes from the layers of
// mods (dc_mods.c: its own files, then the packages that are on; a file of the same path - from the last layer; the lists
// merged by lines), looked at in its own thread (no folder is read on the UI thread; finding #7 of the item 20 review):
// - the build's model lists (index.txt) and the model folders (ui_mods.cpp);
// - files of the game replaced as they are (mod_open: <category>\<NAME>, the old V3 folder next; no bigger than its place);
// - screens from PNG (screens\index.txt: "width height key picture", gpu_vk_raster.cpp);
// - sounds from WAV (audio_init: a sample by its ADPCM bytes, a song by song_key, an XA channel by its file and number) and the
//   sound of a movie from its MP4 (movie_init).
#pragma once
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <unordered_map>

#include "core.h"

namespace dc {

// a file of mods the game takes: rel - its path as shown ("mods\<pack>\screens\TITLE\image.png"), pack - "" for the own files of
// mods, else the package's folder; stamp - size and time (another value: read it again)
struct MvFile { fs::path file; std::string rel, pack; uint64_t stamp = 0; };
struct MvScanIdx { int layer = 0; std::string rel, node; bool exists = false; uint64_t stamp = 0; };   // an index.txt line
struct MvScanDir { uint64_t stamp = 0; fs::path model; };   // a model folder: its stamp (mv_dir_stamp), the model the game takes

struct MvScan {
    std::vector<fs::path> layers;            // the views' order: the last package that is on first, the own files of mods last
    std::vector<std::string> names;          // "mods", "mods\<pack>"
    std::map<std::pair<int, uint64_t>, MvScanIdx> idx;          // (0 actor / 1 group, key): the first layer of the views' order keeps it
    std::unordered_map<std::string, MvScanDir> dirs;             // "<layer>|<CATEGORY>/<FOLDER>" (upper case) -> its model
    std::map<std::string, MvFile> files;                         // the disc file's NAME -> the file the game reads instead
    std::map<std::tuple<int, int, uint64_t>, MvFile> screens;    // (width, height, key of the game's pixels) -> the picture
    std::map<std::pair<uint64_t, uint32_t>, MvFile> samples;     // (FNV-1a 64 of the ADPCM bytes, their count) -> WAV
    std::map<uint64_t, MvFile> songs;                            // song_key -> WAV
    std::map<std::pair<std::string, int>, MvFile> xa;            // (STEM, channel) -> WAV
    std::map<std::string, MvFile> movies;                        // STEM -> MP4
    double ms = 0;                                               // how long it took
    // 02.11.2026 (b2 fixes, finding 1): why the look ended early (a folder gone mid-listing, a name that is not UTF-8): the views
    // show no mods then, the corner's tooltip says it; "" - a whole look
    std::string err;
    int skipped = 0;                                             // lines of index.txt lists with a path that is not UTF-8 (left out)
};
using MvScanP = std::shared_ptr<const MvScan>;

// the key of a screen picture as the game finds it (FNV-1a 64 of the 320x240 pixels without bit 15: convert_screen, the raster)
uint64_t mv_screen_key(const uint8_t* px16);
// the ADPCM bytes of a sample from its start to the block that ends it (dc_mods.c snd_scan_file)
std::pair<uint64_t, uint32_t> mv_sample_key(const uint8_t* body, uint32_t body_size, uint32_t off);

// the scanning thread: one scan at a time; the UI thread takes the finished one and swaps it in
class ModScanner {
public:
    ~ModScanner() { stop(); }
    void request(Disc* d, const fs::path& mods_root);
    MvScanP take();                          // the finished scan once (null - none new)
    bool busy() const;                       // asked and not taken yet
    void stop();                             // before the disc closes (its files are read here)
private:
    void run();
    MvScanP scan(Disc& d, const fs::path& root);
    std::thread th_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    bool quit_ = false, want_ = false, running_ = false;
    Disc* disc_ = nullptr;
    fs::path root_;
    MvScanP done_;
    // the thread's own: a model folder's model by its stamp, the samples and songs of a file of the game by what it reads
    struct SndOf { uint64_t stamp = 0; int nbanks = 0; std::vector<std::tuple<int, int, uint64_t, uint32_t>> smp; std::vector<uint64_t> songs; };
    std::unordered_map<std::string, std::pair<uint64_t, fs::path>> model_cache_;
    std::map<std::string, SndOf> snd_cache_;
};

}  // namespace dc
