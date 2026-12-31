// Dino Crisis ME Studio — командная строка:
//   list     <образ>                       файлы диска по папкам mods и что в них нашлось
//   export   <образ> <папка> [ИМЯ ...]     создать <папка>\source и выгрузить: всё, или названные файлы (ST100),
//                                          вещи каталога (regina, raptor, handgun, in_hand_H20), library — весь каталог
//   convert  <образ> <папка mods>          «Сконвертировать всё» (JSON → родные файлы)
//   selftest <образ>                       проверки: LZSS туда-обратно, коллизия байт в байт, тексты туда-обратно
//   textsout <образ> <папка> <csv>         31.10.2026: все тексты (комнаты, программа) с правками папки (mods или пакет) в CSV
//   textsin  <образ> <папка> <csv>         таблица CSV -> texts.json комнат и программы в папке
//   hdimport <образ> <пак> <папка> [replace]  31.10.2026: HD-пак текстур (имена студии, DuckStation, любые) -> папка mods;
//                                          пак - папка или архив (zip, rar, 7z)
//   hdtiles  <образ> <ФАЙЛ> <json>         плитки загрузок файла (XXH3), его окна и палитры - для проверок hdimport
//   check    <образ> <папка> [source]      31.10.2026: проверка мода (mods или пакет): ошибки, файлы самой игры, лишнее, пределы
//   uimap    <образ> <out.png> [ключ=значение ...]  21.11.2026: экран карты инвентаря, как его рисует игра (раздел Interface)
//   states   <образ> [ИМЯ]                 01.11.2026: состояния комнат (фаза и флаги): что показывает каждое
//   cheats   <game folder> [key=value ...]  01.11.2026 (item 21): the player's cheats (dc_cheats.cfg): every key; or set them
//   cheatpacks <game folder> [<image>]     02.11.2026: the cheat packages from the disc (mods\_cheats\play_as: the heroes)
//   merge    <image> <mods> [plan|drop]    08.11.2026 (review item 24): the rooms two or more packages change, merged by records
//                                          into mods\_merged (plan - only what goes together, drop - the merged package away)
//   texpacks <image> <mods>                07.12.2026 (S108): the HD texture packs put into <mods>\Third-Party Texture Packs (S111;
//                                          Texture Packs till S110, moved there first) - archives, folders - go into that
//                                          package, then it is built - the game runs it before it reads mods
#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <algorithm>
#include <cmath>
#include <functional>
#include <sstream>
#include <thread>

#include "cheatpacks.h"
#include "cheats.h"
#include "convert.h"
#include "hd_import.h"
#include "library.h"
#include "lights.h"
#include "modcheck.h"
#include "anim_packs.h"
#include "motions.h"
#include "placement.h"
#include "mp4.h"
#include "script.h"
#include "script_edit.h"
#include "pieces.h"
#include "roombake.h"
#include "roomtwin.h"
#include "smooth.h"      // 09.12.2026 (S113): smooth, smoothbake
#include "packs.h"
#include "pack_merge.h"
#include "room_states.h"
#include "room_vm.h"
#include "rides.h"   // 25.12.2026 (S193)
#include "scenario.h"
#include "scn_ops.h"
#include "scn_scenes.h"
#include "species.h"
#include "texts_csv.h"
#include "twosided.h"
#include "faces.h"       // 25.12.2026 (S191): faces
#include "iface_map.h"   // 21.11.2026: uimap
#include "texpacks.h"    // 07.12.2026 (S108, S109): texpacks
#include "workers.h"     // 08.12.2026 (S110): DCME_TP_THREADS, DCME_TP_MEMORY_MB, DCME_TP_PROGRESS
#include <cstdio>
#include <cstdlib>
#include <memory>

using namespace dc;

// 10.10.2026: mod packages without the window (checks): packs <mods> | packnew <mods> <name> | packorder <mods> <dir,-dir,...>
static int pack_cmd(int argc, char** argv) {
    const std::string cmd = argv[1];
    const fs::path mods = u8path(argv[2]);
    std::string err, dir;
    if (cmd == "packs") {
        PackSet ps;
        if (!ps.scan(mods)) { std::cerr << "no folder " << argv[2] << "\n"; return 1; }
        std::cout << "own files " << ps.own_files << "\n";
        for (auto& p : ps.packs) {
            std::cout << (p.on ? "[x] " : "[ ] ") << p.dir << " | " << p.name << " | " << p.version << " | files " << p.files << "\n";
            for (auto& s : p.wins) std::cout << "     wins  " << s << "\n";
            for (auto& s : p.loses) std::cout << "     loses " << s << "\n";
        }
        return 0;
    }
    if (cmd == "packnew" && argc > 3) {
        if (!pack_create(mods, argv[3], dir, err)) { std::cerr << err << "\n"; return 1; }
        std::cout << "new " << dir << "\n";
        return 0;
    }
    if (cmd == "packorder" && argc > 3) {
        PackSet ps;
        ps.scan(mods);
        std::vector<ModPack> o;
        std::string list = argv[3];
        size_t a = 0;
        while (a <= list.size()) {
            size_t b = list.find(',', a);
            if (b == std::string::npos) b = list.size();
            std::string d = list.substr(a, b - a);
            a = b + 1;
            if (d.empty()) continue;
            const bool off = d[0] == '-';
            if (off) d = d.substr(1);
            const int i = ps.find(d);
            if (i < 0) { std::cerr << "no package " << d << "\n"; return 1; }
            ModPack p = ps.packs[(size_t)i];
            p.on = !off;
            o.push_back(p);
        }
        ps.packs = o;
        if (!ps.save_order(err)) { std::cerr << err << "\n"; return 1; }
        std::cout << "order saved\n";
        return 0;
    }
    std::cerr << "usage: packs <mods> | packnew <mods> <name> | packorder <mods> <dir,-dir,...>\n";
    return 2;
}

// 01.11.2026 (item 21): the player's cheats without the window (no image). cheats <game folder>: every key, its value, default
// and range; cheats <game folder> key=value ...: set (into the range; on / off, a list's choice by its name, 35 or 35%; S131: x1.5), written
// as the window writes it, the changes printed. A key that is not one: nothing written, the keys close to it.
static int cheats_cmd(int argc, char** argv) {
    const fs::path game = cheats_game_dir(u8path(argv[2]));
    if (game.empty()) { std::cerr << "no DinoCrisisME.exe in " << argv[2] << "\n"; return 1; }
    CheatsFile c;
    cheats_open(c, game);
    auto range = [](int i) {
        const CheatDef& d = g_cheat_defs[i];
        if (d.type == CHEAT_TOGGLE) return std::string("off, on");
        if (d.type == CHEAT_LIST) {
            std::string s, also;
            // 06.12.2026 (S107): the value each choice writes (Fire speed: the factor itself); a value no choice writes and
            // still in the range (Fire speed's 1 of an older file) after them
            for (int k = 0; d.choices_en[k]; k++)
                s += strfmt("%s%s %s", k ? ", " : "", cheats_num(cheats_choice_value(i, k)).c_str(), d.choices_en[k]);
            for (float x = d.lo; x <= d.hi; x += 1.0f)
                if (cheats_choice_value(i, cheats_choice(i, x)) != x)
                    also += strfmt("%s%s %s", also.empty() ? "; also " : ", ", cheats_num(x).c_str(), cheats_value_text(i, x, false).c_str());
            return s + also;
        }
        if (d.pct < 0)   // 14.12.2026 (S131): a multiplier - the file's numbers and as the window shows them
            return cheats_num(d.lo) + "-" + cheats_num(d.hi) + " = x" + cheats_num(d.lo * -d.pct) + "-x" + cheats_num(d.hi * -d.pct);
        const float k = d.pct > 0 ? d.pct : 1.0f;
        return cheats_num(d.lo * k) + "-" + cheats_num(d.hi * k) + (d.pct > 0 ? "%" : "");
    };
    std::vector<std::pair<int, float>> sets;   // all of them read first: one wrong - nothing written
    for (int a = 3; a < argc; a++) {
        const std::string s = argv[a];
        const size_t eq = s.find('=');
        if (eq == std::string::npos) { std::cerr << "not key=value: " << s << "\n"; return 2; }
        const std::string key = s.substr(0, eq), val = s.substr(eq + 1);
        const int i = cheats_find(key);
        if (i < 0) {
            std::cerr << "unknown key " << key;
            const std::vector<std::string> close = cheats_close(key);
            for (size_t k = 0; k < close.size(); k++) std::cerr << (k ? ", " : "; close: ") << close[k];
            std::cerr << (close.empty() ? "; \"cheats <game folder>\" lists them" : "") << "\n";
            return 1;
        }
        float v = 0;
        if (!cheats_parse(i, val, v)) { std::cerr << "bad value for " << g_cheat_defs[i].key << ": " << val << " (" << range(i) << ")\n"; return 1; }
        sets.push_back({i, v});
    }
    if (sets.empty()) {
        int ncaps = 0;
        for (bool b : c.caps) ncaps += b ? 1 : 0;
        std::cout << "game  " << path_u8(c.game) << "\nfile  " << path_u8(c.path) << (c.exists ? "" : " (not there yet: every key at its default)") << "\n"
                  << (c.have_caps ? strfmt("caps  %d of %d keys (dc_cheats_caps.cfg)", ncaps, CHEAT_COUNT)
                                  : std::string("caps  none: the game has not reported cheats yet (start it once; older versions ignore them)"))
                  << "\n";
        if (c.version > 1) std::cout << "the file is of a newer game version (" << c.version << "): not written by the studio\n";
        std::cout << strfmt("  %-24s %-8s %-8s %s\n", "key", "value", "default", "means (range)");
        // 01.11.2026 (item 21 review): in the window's order (g_cheat_order); a finer row indented, the hidden one "unused", a set
        // value another one overrides "no effect"
        for (int n = 0; n < CHEAT_COUNT; n++) {
            const int i = g_cheat_order[n];
            const CheatDef& d = g_cheat_defs[i];
            const int ov = cheats_changed(c, i) ? cheats_overrider(c, i) : -1;
            std::cout << strfmt("%c %-24s %-8s %-8s %s (%s)%s%s%s%s%s%s\n", cheats_changed(c, i) ? '*' : ' ',
                                ((d.flags & CHEAT_MORE) ? std::string("  ") + d.key : std::string(d.key)).c_str(), cheats_num(c.v[i]).c_str(),
                                cheats_num(d.def).c_str(), cheats_value_text(i, c.v[i], false).c_str(), range(i).c_str(),
                                (d.flags & CHEAT_EXPERIMENTAL) ? " experimental" : "", (d.flags & CHEAT_NEXT_ROOM) ? " next-room" : "",
                                (d.flags & CHEAT_HIDDEN) ? " unused" : "", (d.flags & CHEAT_EDGE) ? " end-of-row" : "",   // (S131) no row of its own
                                c.have_caps && !c.caps[i] ? " NOT IN THIS GAME VERSION YET" : "",
                                ov >= 0 ? strfmt(" no effect while %s=%s", g_cheat_defs[ov].key, cheats_num(c.v[ov]).c_str()).c_str() : "");
        }
        int nset = 0;   // 14.12.2026 (S131): the keys marked "*" (cheats_on_count counts the window's rows: an end of a row is its row)
        for (int i = 0; i < CHEAT_COUNT; i++) nset += i != CHEAT_ON && !(g_cheat_defs[i].flags & CHEAT_HIDDEN) && cheats_changed(c, i) ? 1 : 0;
        std::cout << nset << " not at default" << (c.v[CHEAT_ON] < 0.5f ? ", cheat.on is off" : "") << "\n";
        return 0;
    }
    int changed = 0;
    for (const auto& s : sets) {
        const int i = s.first;
        const float was = c.v[i], v = cheats_clamp(i, s.second, false);
        std::string line = std::string(g_cheat_defs[i].key) + " " + cheats_num(was) + " -> " + cheats_num(v) + " (" + cheats_value_text(i, v, false);
        if (std::fabs(v - s.second) > 1e-4f) line += "; " + cheats_num(s.second) + " is not in " + range(i);
        if (c.have_caps && !c.caps[i]) line += "; not in this game version yet";
        if (g_cheat_defs[i].flags & CHEAT_HIDDEN) line += "; unused by the game";
        std::cout << line << ")" << (v == was ? " unchanged" : "") << "\n";
        if (v != was) {
            changed++;
            c.dirty[i] = true;   // 01.11.2026 (item 21 review): only the keys changed here go over the file's values
        }
        c.v[i] = v;
    }
    if (!changed) { std::cout << "nothing changed, not written\n"; return 0; }
    std::string err;
    if (!cheats_save(c, err)) { std::cerr << err << "\n"; return 1; }
    std::cout << "written " << path_u8(c.path) << "\n";
    return 0;
}

// 02.11.2026 (CHEATS_SPEC.md 02.11 evening): the cheat packages the game reads (<game>\mods\_cheats\) from the player's disc,
// as the Cheats window builds them. The image: the argument, else the one the studio opened last (cheatpacks_last_image). A line
// per hero and a summary; exit 0 - made, 1 - an error (a disc of another version too), 2 - usage
static int cheatpacks_cmd(int argc, char** argv) {
    fs::path game = cheats_game_dir(u8path(argv[2]));
    if (game.empty()) { std::cerr << "no DinoCrisisME.exe in " << argv[2] << "\n"; return 1; }
    std::error_code ec;
    const fs::path abs = fs::absolute(game, ec);   // the report says where the packs went
    if (!ec) game = abs;
    std::string img = argc > 3 ? std::string(argv[3]) : cheatpacks_last_image();
    if (img.empty()) { std::cerr << "no disc image known to the studio: pass it - cheatpacks <game folder> <image.cue>\n"; return 2; }
    Disc d;
    std::string err;
    if (!d.open(u8path(img), err)) { std::cerr << "cannot open image " << img << ": " << err << "\n"; return 1; }
    std::cout << "image " << path_u8(d.image_path) << "\ngame  " << path_u8(game) << "\n";
    const auto t0 = std::chrono::steady_clock::now();
    CheatPacksReport rep;
    const bool ok = cheatpacks_build(d, nullptr, game, rep);
    for (const std::string& l : rep.lines) std::cout << l << "\n";
    const double secs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() / 1000.0;
    if (!rep.refused)
        std::cout << strfmt("play_as: %d heroes, %d not used, %d errors, %.1f s -> %s\n", rep.heroes, rep.skipped, rep.errors, secs,
                            path_u8(rep.dir / "play_as").c_str());
    return ok ? 0 : 1;
}

static int usage() {
    std::cerr << "usage: list <image> | roomsig <image> <ST10D> [export.json] | piececopies <image> <ROOM> <its mods folder> [the DAT the game reads] | export <image> <folder> [NAME...] | convert <image> <mods> | selftest <image> | "
                 "textsout <image> <mods> <csv> | textsin <image> <mods> <csv> | hdimport <image> <pack folder or archive> <mods> [replace] | "
                 "hdtiles <image> <FILE> <json> | check <image> <folder> [source] | "
                 "cheats <game folder> [key=value ...] | cheatpacks <game folder> [<image>] | merge <image> <mods> [plan|drop] | "
                 "texpacks <image> <mods> | "
                 "roomvm <image> <ROOM> [sub] [ticks] [out.json] [flag=B/b,..] [rec=N] [slot=N] [ext=N] [raise=B/b@T,..] [answers=0] [gone=0] [story=1] [model=1] [by=N] [mash=0] [figs=0] [path=N] | roomvm <image> all [ticks] [list] [answers=0] [gone=0] [figs=1] [mash=0] | "
                 "roomvm <image> <ROOM>|all parts | "
                 "stepsounds <image> <out folder> | uimap <image> <out.png> [floor= seen= here= target= doors= mark= facing= frame= inventory= scale= mods= hits=] | "
                 "bodyrule <image> <bake folder> [ROOM|all] (the disc's script; a mod's script.txt is not read) | "
                 "smooth <image> [mods=<folder>] | smoothbake <image> <RoomBake folder> [mods=<folder>] [dry] | tixprobe <image> <dir> | "
                 "twin <image> <ROOM> <ROOM after> [lights.json] [out.json]\n";
    return 2;
}

// 07.12.2026 (S108, the player: "he installed the game, he puts the archive into the folder, and it all works" - "Yes, through the
// installer"): texpacks <image> <mods> - the HD texture packs put into <mods>\Texture Packs (an archive: zip, rar, 7z, tar; or a
// folder of pictures) go into that package as the game's textures, the same as a pack dropped on the studio's window (made when
// missing, on; a newer pack over an older one; the pictures lying in mods itself stay), then it is built (textures\index.txt: the
// game shows them). A pack taken goes into Texture Packs\.packs\ (a dot: neither the game nor the studio reads it); one that gives
// nothing (an archive that cannot be unpacked, no texture of the game in it) stays where it is and is listed in .packs\skip.txt -
// not tried again till it changes (the file away: all of them again). Nothing new: the image is not even opened (the game may
// run it at every start). Every line on stdout, the last one "texture packs: ..."; exit 0 - done or nothing new, 1 - a pack not
// taken or an error, 2 - usage
// 07.12.2026 (S109): the steps are texpacks.cpp's (the game builds them in: dcme_texpacks.h); here archives too (hd_import
// unpacks them). The same lines, exit codes, .packs and skip.txt
// 08.12.2026 (S110): DCME_TP_PROGRESS=1 - the progress the game's window gets (dcme_texpacks2) on stderr, a line a call:
// "progress <seconds> stage <stage> <done>/<total> <name>" - for the checks; stdout and the exit codes are as they were
// 08.12.2026 (S111, the player: "rename texture packs - it is unclear here, something like third-party texture packs"): the
// folder is <mods>\Third-Party Texture Packs (packs.h kTexPacks); <mods>\Texture Packs of a game till S110 moved there first,
// whole, with its line of load_order.txt and its name in mod.json (tex_packs_move_old)
// 08.12.2026 (S112): stage 0 of the progress - done of total files of the disc read (the textures' catalog, then the index the
// pictures are placed by: one for all the packs of the run, archives' too)
static int texpacks_cmd(int argc, char** argv) {
    if (argc < 4) return usage();
    std::unique_ptr<Progress> pr;
    const char* pe = std::getenv("DCME_TP_PROGRESS");
    if (pe && *pe == '1') {
        const auto t0 = std::chrono::steady_clock::now();
        pr.reset(new Progress([t0](int stage, int done, int total, const std::string& name) {
            std::fprintf(stderr, "progress %.3f stage %d %d/%d %s\n",
                         std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), stage, done, total, name.c_str());
            std::fflush(stderr);
        }));
    }
    return texpacks_run(u8path(argv[2]), u8path(argv[3]), [](const std::string& l) { std::cout << l << std::endl; },
                        [](Disc& d, const Library& lib, const fs::path& arc, const fs::path& into, const fs::path& keep_in, HdReport& rep,
                           HdIndexShare* share) {
                            hd_import(d, lib, arc, into, true, rep, nullptr, keep_in, share);
                        }, pr.get());
}

// 09.12.2026 (S113, the player: "все это не должно быть локальным. Это общие изменения, которые ты применяешь ко всей игре. И по
// необходимости передаешь это в студии, чтобы оно запеклось там на все эти комнаты, где надо"): the bake key "smooth" (smooth.h),
// one rule for every room of the disc (/PSX/DATA/ST*.DAT with a room mesh). The room's DAT - the one the game reads (mods=: the
// folder and its packages that are on, the later wins), else the disc's.
// smooth <image> [mods=<folder>] - the rule's objects, a line each (the lines of the reference smooth_ref.py report), then the total.
// 14.12.2026 (S139): and the objects with their normals only (round by the shape, smooth.h) - a line each, the totals split.
// smoothbake <image> <RoomBake> [mods=<folder>] [dry] - the key into every bake of <RoomBake>\display, the Studio's and the
// auto-bakes (their made_by, made and the rest as they were): written where it changed (none - taken away), a line each; dry -
// nothing written. Exit 0 - done, 1 - a bake not read or not written
static int smooth_cmd(Disc& d, int argc, char** argv) {
    const bool bake = std::string(argv[1]) == "smoothbake";
    if (bake && argc < 4) return usage();
    fs::path mods;
    bool dry = false;
    for (int a = bake ? 4 : 3; a < argc; a++) {
        const std::string s = argv[a];
        if (s.compare(0, 5, "mods=") == 0) mods = u8path(s.substr(5));
        else if (bake && s == "dry") dry = true;
        else return usage();
    }
    std::vector<const DiscFile*> rooms;
    for (const DiscFile& f : d.files) {
        std::string up = f.path;
        for (char& ch : up) ch = (char)toupper((unsigned char)ch);
        if (!f.stream && up.size() > 16 && up.compare(0, 12, "/PSX/DATA/ST") == 0 && up.compare(up.size() - 4, 4, ".DAT") == 0) rooms.push_back(&f);
    }
    std::sort(rooms.begin(), rooms.end(), [](const DiscFile* a, const DiscFile* b) { return a->path < b->path; });
    std::map<std::string, std::vector<SmoothRec>> res;   // "ST113" -> its records
    int nobj = 0, npoly = 0, nroom = 0, nmesh = 0, nrgb = 0, prgb = 0;   // S139: nrgb, prgb - the smoothed ones (their colours too)
    for (const DiscFile* f : rooms) {
        std::vector<SmoothRec> r;
        std::vector<SmoothObj> objs;
        std::string from, err;
        if (!smooth_room_read(d, *f, mods, r, &objs, &from, &err)) continue;   // no room mesh (the reference skips them too)
        nmesh++;
        std::string st = f->stem;
        for (char& ch : st) ch = (char)toupper((unsigned char)ch);
        for (const SmoothObj& o : objs) {
            std::cout << smooth_line(st, o) << "\n";
            nobj++;
            npoly += o.n;
            if (o.rgb) {
                nrgb++;
                prgb += o.n;
            }
        }
        if (!r.empty()) {
            nroom++;
            res[st] = std::move(r);
        }
    }
    std::cout << strfmt("objects with normals: %d, polygons: %d, rooms: %d; of them smoothed (their colours too): %d objects, %d polygons\n",
                        nobj, npoly, nroom, nrgb, prgb);
    std::cout << strfmt("rooms with a mesh: %d of %d files ST*.DAT; their DATs from %s\n", nmesh, (int)rooms.size(),
                        mods.empty() ? "the disc" : ("the game's view of " + path_u8(mods) + ", else the disc").c_str());
    if (!bake) return 0;
    const fs::path dir = u8path(argv[3]) / "display";
    std::error_code ec;
    std::vector<fs::path> bakes;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = path_u8(it->path().filename());
        if (it->is_regular_file(ec) && n.size() == 10 && n.compare(0, 2, "ST") == 0 && n.compare(5, 5, ".json") == 0) bakes.push_back(it->path());
    }
    std::sort(bakes.begin(), bakes.end());
    int nb = 0, nput = 0, nout = 0, nerr = 0, nwith = 0;
    std::set<std::string> baked;
    for (const fs::path& p : bakes) {
        const std::string st = path_u8(p.filename()).substr(0, 5);
        json j;
        std::string err;
        if (!bake_read(p, j, err)) {
            std::cout << st << ": not read - " << err << "\n";
            nerr++;
            continue;
        }
        nb++;
        baked.insert(st);
        const auto it = res.find(st);
        static const std::vector<SmoothRec> none;
        const std::vector<SmoothRec>& r = it == res.end() ? none : it->second;
        nwith += !r.empty();
        const bool had = j.contains("smooth");
        if (!smooth_put(j, r)) continue;
        if (!dry && !bake_write(p, j, err)) {
            std::cout << st << ": not written - " << err << "\n";
            nerr++;
            continue;
        }
        (r.empty() ? nout : nput)++;
        std::cout << st << (dry ? ": would be " : ": ") << (r.empty() ? "smooth taken away" : strfmt("smooth %s, %d polygons", had ? "changed" : "put",
                                                                                                     (int)r.size())) << " (" << path_u8(p) << ")\n";
    }
    for (const auto& kv : res)
        if (!baked.count(kv.first)) std::cout << kv.first << ": smoothed, no bake of it in " << path_u8(dir) << " - none written (the game takes the key from a bake)\n";
    std::cout << strfmt("bakes: %d read, %d with smooth by the rule, %d %s, %d %s; errors %d\n", nb, nwith, nput, dry ? "would be put or changed" : "put or changed",
                        nout, dry ? "would lose it" : "lost it", nerr);
    return nerr ? 1 : 0;
}

// 15.12.2026 (S146, the audit 15.12 O2): textures\index.txt as the studio keeps it (convert_tex.h tex_index_update) against Rebuild
// mod's (convert_textures + convert_ui_textures, run on a copy of the folder): tixprobe <image> <dir> - <dir>\mods made anew. Made
// there: a changed texture of a character, one with the game's own pixels, a name with no such window, changed textures of a
// room, an Interface picture; each step compared to the byte, the times of a cold and a warm run, nothing written when nothing
// changed, written again when a picture it lists changes in place, stopped when asked, gone with the pictures, a new cache (the
// studio started again) over Rebuild's own index. <dir>\tix_probe.txt
static int tix_probe_cmd(Disc& d, int argc, char** argv) {
    if (argc < 4) return usage();
    const fs::path dir = u8path(argv[3]), mods = dir / "mods", rb = dir / "mods_rebuild", idx = mods / "textures" / "index.txt";
    std::error_code ec;
    fs::remove_all(mods, ec);
    fs::remove_all(rb, ec);
    fs::create_directories(mods, ec);
    std::string log;
    int fails = 0;
    auto say = [&](const std::string& s) {
        log += s + "\n";
        std::cout << s << "\n";
    };
    auto check = [&](bool ok, const std::string& what) {
        say(std::string(ok ? "OK   " : "FAIL ") + what);
        fails += ok ? 0 : 1;
    };
    auto text = [](const fs::path& p) {
        Bytes b;
        return read_file(p, b) ? std::string(b.begin(), b.end()) : std::string("<none>");
    };
    auto ms = [](std::chrono::steady_clock::time_point t) {
        return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t).count();
    };
    auto mtime = [](const fs::path& p) {
        std::error_code e;
        return fs::exists(p, e) ? (long long)fs::last_write_time(p, e).time_since_epoch().count() : -1LL;
    };
    Library lib;
    auto t0 = std::chrono::steady_clock::now();
    lib.build(d);
    say(strfmt("catalog: %lld ms", ms(t0)));
    TexIndexCache tc;
    std::string said;
    int r = 0;
    auto tix = [&](const char* what) {
        const auto t = std::chrono::steady_clock::now();
        r = tex_index_update(d, lib, mods, tc, said, nullptr, face_index_tail(mods));
        const long long took = ms(t);
        size_t np = 0, nb = 0;
        for (auto& kv : tc.places)
            for (auto& pl : kv.second) {
                np++;
                nb += pl.hash.size() + pl.line.size() + 2 * sizeof(std::string);
            }
        say(strfmt("tix, %s: %d in %lld ms (%s); files read %d, places %d (about %d KB)", what, r, took, said.c_str(), (int)tc.places.size(),
                   (int)np, (int)(nb / 1024)));
    };
    auto rebuild = [&]() {   // Rebuild mod's text: the folder copied, its index away, convert_textures and convert_ui_textures there
        fs::remove_all(rb, ec);
        fs::copy(mods, rb, fs::copy_options::recursive, ec);
        fs::remove(rb / "textures" / "index.txt", ec);
        ConvertReport rep;
        const auto t = std::chrono::steady_clock::now();
        convert_textures(d, lib, rb, rep, nullptr);
        convert_ui_textures(d, rb, rep, nullptr);
        convert_faces(rb, rep);
        say(strfmt("  Rebuild mod's textures: %lld ms", ms(t)));
        return text(rb / "textures" / "index.txt");
    };
    auto same = [&](const char* when) {
        const std::string a = text(idx), b = rebuild();
        int n = 0;
        for (char c : a) n += c == '\n' ? 1 : 0;
        check(a == b, strfmt("%s: the same text as Rebuild mod writes (%s)", when, a == "<none>" ? "no index" : strfmt("%d bytes, %d lines", (int)a.size(), n).c_str()));
        if (a != b) {
            write_text(dir / (std::string("tix_") + when + ".txt"), a);
            write_text(dir / (std::string("rebuild_") + when + ".txt"), b);
        }
    };
    auto changed = [&](const fs::path& p, const TexCrop& c, uint32_t x) {   // twice its size, its colors turned
        const int w = c.w() * 2, h = c.h() * 2;
        std::vector<uint32_t> px((size_t)w * h);
        for (int y = 0; y < h; y++)
            for (int k = 0; k < w; k++) px[(size_t)y * w + k] = 0xFF000000u | ((c.rgba[(size_t)(y / 2) * c.w() + k / 2] ^ x) & 0xFFFFFFu);
        return write_png(p, w, h, px.data());
    };
    // a character's textures: the first one of the catalog with 2 windows or more
    std::string who;
    std::vector<TexCrop> cc;
    int nact = 0;
    for (const LibActor& a : lib.actors) {
        if (!a.at.f) continue;
        FileContent fc;
        if (!analyze(d, *a.at.f, fc) || a.at.part < 0 || a.at.part >= (int)fc.actors.size()) continue;
        nact++;
        cc = crops_for_model(fc.vram, fc.actors[(size_t)a.at.part].model);
        if (cc.size() >= 2) {
            who = a.id;
            break;
        }
    }
    check(!who.empty(), strfmt("a character with 2 windows or more: %s (%d of %d looked at)", who.c_str(), nact, (int)lib.actors.size()));
    // a room's: ST102's first meshes
    std::vector<TexCrop> rc;
    if (const DiscFile* room = d.find("ST102.DAT")) {
        FileContent fc;
        if (analyze(d, *room, fc))
            for (auto& m : fc.meshes) {
                std::vector<TexCrop> v = crops_for_mesh(fc.vram, m.tris);
                rc.insert(rc.end(), v.begin(), v.end());
                if (rc.size() >= 3) break;
            }
    }
    check(rc.size() >= 3, strfmt("ST102: %d windows", (int)rc.size()));
    const UiTex* ut = ui_map_texture("frame_tab_map");
    check(ut != nullptr, "the Interface picture frame_tab_map");
    if (who.empty() || rc.size() < 3 || !ut) {
        write_text(dir / "tix_probe.txt", log);
        return 1;
    }
    const fs::path cd = mods / "characters" / u8path(who), rd = mods / "rooms" / "ST102", ud = ui_map_dir(mods);
    for (const fs::path& p : {cd, rd, ud}) fs::create_directories(p, ec);
    check(changed(cd / u8path(cc[0].file_name()), cc[0], 0xFFFFFF), "a changed texture of " + who + ": " + cc[0].file_name());
    check(write_png(cd / u8path(cc[1].file_name()), cc[1].w(), cc[1].h(), cc[1].rgba.data()), "one with the game's own pixels: " + cc[1].file_name());
    const uint32_t four[4] = {0xFF0000FFu, 0xFF00FF00u, 0xFFFF0000u, 0xFFFFFFFFu};
    check(write_png(cd / "tp0000_cx0_cy0_u0-1_v0-1.png", 2, 2, four), "a name with no such window");
    check(changed(rd / u8path(rc[0].file_name()), rc[0], 0x00FF00), "a changed texture of ST102: " + rc[0].file_name());
    {
        std::vector<uint32_t> px((size_t)ut->w * 2 * ut->h * 2);
        for (size_t i = 0; i < px.size(); i++) px[i] = 0xFF2080E0u ^ (uint32_t)(i & 0xFF);
        check(write_png(ud / "frame_tab_map.png", ut->w * 2, ut->h * 2, px.data()), "an Interface picture: frame_tab_map");
    }
    tix("cold");
    check(r == 1, "the first run writes it");
    same("cold");
    const long long m1 = mtime(idx);
    tix("warm, nothing changed");
    check(r == 0 && mtime(idx) == m1, "nothing changed: not written");
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const std::string t1 = text(idx);
    changed(cd / u8path(cc[0].file_name()), cc[0], 0x0000FF);   // the same name and size, other pixels
    tix("one picture changed in place");
    check(r == 1 && text(idx) == t1 && mtime(idx) != m1, "the same text, written again (the running game reads the picture again)");
    changed(rd / u8path(rc[1].file_name()), rc[1], 0x808080);
    tix("a picture added");
    check(r == 1, "written");
    same("added");
    {
        changed(rd / u8path(rc[2].file_name()), rc[2], 0xFF00FF);
        std::atomic<bool> stop{true};
        const std::string before = text(idx);
        r = tex_index_update(d, lib, mods, tc, said, &stop);
        check(r == -1 && said.empty() && text(idx) == before, "asked to stop: stopped, nothing written");
        tix("after the stop");
        check(r == 1, "the next run writes it");
        same("after_stop");
    }
    {   // 25.12.2026 (S191): the contours of a face: as they are - no line; changed - listed; changed again - written again
        int reg = -1;
        for (size_t i = 0; i < lib.actors.size(); i++)
            if (lib.actors[i].id == "regina") reg = (int)i;
        const fs::path fd = mods / "characters" / "regina", ff = fd / "face_regina.json";
        fs::create_directories(fd, ec);
        check(export_faces(d, lib, reg, fd) == 1 && fs::exists(ff, ec), "Regina's face contours written with their picture");
        fs::remove(fd / "face_regina.png", ec);
        const std::string before = text(idx);
        tix("a face file as it is");
        check(r == 0 && text(idx) == before, "the game's own contours: not listed");
        auto move = [&](double by) {
            Bytes b;
            read_file(ff, b);
            json j = json::parse(b.begin(), b.end());
            j["costumes"]["0"]["mouth"][0]["p"][0][0] = j["costumes"]["0"]["mouth"][0]["p"][0][0].get<double>() + by;
            write_text(ff, j.dump(1));
        };
        move(2);
        tix("a point of the mouth moved");
        check(r == 1 && text(idx) == before + "face regina 0 ../characters/regina/face_regina.json\n", "listed at the end");
        same("face");
        const std::string t2 = text(idx);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        move(1);
        tix("the point moved again");
        check(r == 1 && text(idx) == t2, "the same text, written again (the running game reads the contours again)");
        tix("nothing new after it");
        check(r == 0, "nothing new: not written");
        move(-3);
        tix("the point back in its place");
        check(r == 1 && text(idx) == before, "the game's own again: the line gone");
        fs::remove_all(fd, ec);
    }
    fs::remove_all(cd, ec);
    tix("the character's pictures away");
    check(r == 1, "written");
    same("char_away");
    fs::remove_all(rd, ec);
    fs::remove_all(mods / "textures" / "ui", ec);
    tix("all away");
    check(r == 1 && !fs::exists(idx, ec), "no changed pictures: no index");
    same("all_away");
    tix("nothing there");
    check(r == 0, "nothing there: nothing done");
    // the studio started again: a new cache over the index Rebuild mod wrote - as it is, not written
    fs::create_directories(rd, ec);
    changed(rd / u8path(rc[0].file_name()), rc[0], 0x00FF00);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    {
        ConvertReport rep;
        convert_textures(d, lib, mods, rep, nullptr);
        convert_ui_textures(d, mods, rep, nullptr);
    }
    const long long m2 = mtime(idx);
    tc = TexIndexCache();
    tix("a new cache over Rebuild's index");
    check(r == 0 && mtime(idx) == m2, "the studio started again: Rebuild's index as it is, not written");
    say(strfmt("RESULT %s: %d FAIL", fails ? "FAIL" : "OK", fails));
    write_text(dir / "tix_probe.txt", log);
    return fails ? 1 : 0;
}

static int main_u8(int argc, char** argv) {
    if (argc < 3) return usage();
    {   // 08.12.2026 (S110): the HD import's threads and memory for the checks (workers.h; none - this machine's)
        const char* t = std::getenv("DCME_TP_THREADS");
        const char* m = std::getenv("DCME_TP_MEMORY_MB");
        work_limits(t ? std::atoi(t) : 0, m ? (int64_t)std::atoll(m) << 20 : 0);
    }
    std::string cmd = argv[1];
    if (cmd.compare(0, 4, "pack") == 0 && cmd != "packsize") return pack_cmd(argc, argv);   // 10.10: mod packages (no image)
    if (cmd == "cheats") return cheats_cmd(argc, argv);   // 01.11.2026 (item 21): the player's cheats (no image)
    if (cmd == "cheatpacks") return cheatpacks_cmd(argc, argv);   // 02.11.2026: the cheat packages (the image optional)
    if (cmd == "texpacks") return texpacks_cmd(argc, argv);       // 07.12.2026 (S108): nothing new - no image opened
    Disc d;
    std::string err;
    if (!d.open(u8path(argv[2]), err)) { std::cerr << "cannot open image: " << err << "\n"; return 1; }
    load_exe(d);
    ui_map_open(d);   // (S191) the map screen's tables, its pictures' windows on this disc
    std::cout << "image: " << path_u8(d.image_path) << " (" << (d.raw2352 ? "raw 2352" : "2048") << "), files " << d.files.size()
              << ", exe " << d.exe_name << ", Dino Crisis: " << (d.dino_crisis ? "yes" : "NO") << ", version "
              << (d.version_id.empty() ? std::string("unknown") : d.version_id + " (" + d.version_name + ")")
              << (d.v11 ? "" : ", the program's tables (doors, items, texts): none (USA v1.1 only)") << "\n";
    auto t0 = std::chrono::steady_clock::now();
    if (cmd == "uimap") return ui_map_cli(d, argc, argv);   // 21.11.2026: the map screen as the game draws it (iface_map.cpp)
    if (cmd == "faces") return faces_cli(d, argc, argv);   // 25.12.2026 (S191): the animated faces, their contours of a mod (faces.h)
    if (cmd == "tixprobe") return tix_probe_cmd(d, argc, argv);   // 15.12.2026 (S146): textures\index.txt as the studio keeps it
    if (cmd == "smooth" || cmd == "smoothbake") return smooth_cmd(d, argc, argv);   // 09.12.2026 (S113): the bake key "smooth"
    if (cmd == "library") {   // каталог без повторов: модели, меши, наборы движений
        Library lib;
        lib.build(d);
        int nplaces = 0;
        for (auto& m : lib.motions) nplaces += 1 + (int)m.also.size();
        std::cout << "characters " << lib.actors.size() << ", meshes " << lib.meshes.size() << ", motion sets " << lib.sets.size()
                  << ", motions " << lib.motions.size() << " (of " << nplaces << " in all files)\n";
        // персонажи: модели, свои движения, текстуры (каждое — у одного владельца)
        std::map<std::string, int> towners;
        for (auto& kv : lib.tex_owner) towners[kv.second]++;
        int nmot = 0, nscene = 0;
        for (auto& c : lib.chars) {
            nmot += (int)c.motions.size();
            int ntex = 0;
            for (int ai : c.actors) ntex += towners[strfmt("a%d", ai)];
            std::cout << strfmt("char %-16s %-14s motions %4d textures %3d models:", c.id.c_str(), c.kind.c_str(), (int)c.motions.size(), ntex);
            for (int ai : c.actors)
                std::cout << " " << lib.actors[ai].id << (lib.actors[ai].var_en.empty() ? "" : "[" + lib.actors[ai].var_en + "]") << "(" << lib.actors[ai].tex.size() << "t)";
            std::cout << "\n";
        }
        for (auto& kv : lib.scene_motions) { nscene += (int)kv.second.size(); std::cout << "scene " << kv.first->stem << ": " << kv.second.size() << "\n"; }
        std::cout << strfmt("motions owned %d + scene %d of %d\n", nmot, nscene, (int)lib.motions.size());
        {   // без владельца: по числу костей и файлам
            std::set<int> owned;
            for (auto& c : lib.chars) owned.insert(c.motions.begin(), c.motions.end());
            for (auto& kv : lib.scene_motions) owned.insert(kv.second.begin(), kv.second.end());
            std::map<int, std::map<std::string, int>> un;
            for (size_t m = 0; m < lib.motions.size(); m++)
                if (!owned.count((int)m)) un[lib.motions[m].nbones][lib.motions[m].at.f->stem]++;
            for (auto& kv : un) {
                std::cout << "unowned bones " << kv.first << ":";
                for (auto& f : kv.second) std::cout << " " << f.first << "(" << f.second << ")";
                std::cout << "\n";
            }
        }
        int twins = 0;
        for (auto& r : lib.rooms) if (r.twin) { twins++; std::cout << "room twin " << r.f->stem << " = " << r.twin->stem << "\n"; }
        std::cout << "room twins " << twins << ", textures " << lib.tex_owner.size() << "\n";
        // 08.11.2026 (review item 25): the still pieces of the rooms (what a room's script puts at a place), each once
        std::cout << "pieces " << lib.pieces.size() << "\n";
        for (auto& p : lib.pieces)
            std::cout << strfmt("piece %s %08X slot %2d tris %4d ot %d/%d rooms %d size %d x %d x %d\n", p.f->stem.c_str(), p.group, p.slot, p.nt,
                                p.ot_mode, p.ot_slot, p.rooms, p.hi[0] - p.lo[0], p.hi[1] - p.lo[1], p.hi[2] - p.lo[2]);
        for (auto& a : lib.actors) std::cout << "  " << a.id << ": motions " << a.motions.size() << "\n";
        for (auto& a : lib.actors) {
            std::cout << strfmt("actor %-20s %-14s key %016llx bones %2d verts %4d prims %4d in %s (+%d)  sets:", a.id.c_str(), a.kind.c_str(),
                                (unsigned long long)a.key, a.nbones, a.nverts, a.nprims, a.at.f->name.c_str(), (int)a.also.size());
            for (int si : a.sets) std::cout << " " << lib.sets[si].id << "(" << lib.sets[si].count << ")";
            std::cout << "\n";
        }
        for (auto& m : lib.meshes) {
            std::cout << strfmt("mesh  %-28s %-8s %-8s groups %d tris %4d in %s @%05X (+%d)%s keys", m.id.c_str(), m.cat.c_str(), m.kind.c_str(),
                                (int)m.keys.size(), m.ntris, m.at.f->name.c_str(), m.at.hdr, (int)m.also.size(), m.lit ? " lit" : "");
            for (uint64_t k : m.keys) std::cout << strfmt(" %016llx", (unsigned long long)k);
            for (auto& pl : m.also) std::cout << " " << pl.f->stem;
            std::cout << "\n";
        }
        int nsfx = 0, nins = 0, total_sfx = 0;
        for (auto& x : lib.samples) { (x.bgm ? nins : nsfx)++; total_sfx += 1 + (int)x.also.size(); }
        std::cout << strfmt("samples: effects %d, instruments %d (of %d in all files), songs %d\n", nsfx, nins, total_sfx, (int)lib.songs.size());
        for (auto& s : lib.sets)
            std::cout << strfmt("set   %-10s bones %2d motions %3d (+%d)\n", s.id.c_str(), s.nbones, s.count, (int)s.also.size());
    } else if (cmd == "skin") {   // проверка скина моделей: кости, общие вершины, длина рёбер в позе покоя по правилам
        Library lib;
        lib.build(d);
        for (auto& la : lib.actors) {
            FileContent c;
            if (!analyze(d, *la.at.f, c) || la.at.part < 0 || la.at.part >= (int)c.actors.size()) continue;
            const Model& md = c.actors[la.at.part].model;
            const int nb = (int)md.bones.size();
            int back = 0;
            for (int i = 0; i < nb; i++) if (md.bones[i].parent >= i) back++;
            std::vector<std::set<int>> users(md.verts.size());
            for (auto& p : md.prims) for (int k = 0; k < 3; k++) if (p.vi[k] < md.verts.size()) users[p.vi[k]].insert(p.bone);
            int shared = 0, beyond = 0;
            for (auto& u : users) shared += u.size() > 1;
            for (auto& p : md.prims) for (int k = 0; k < 3; k++) beyond += p.vi[k] >= md.verts.size();
            std::vector<BoneXf> rest;
            rest_bones(md, rest);
            auto pos = [&](int vi, int b, float o[3]) { for (int k = 0; k < 3; k++) o[k] = md.verts[vi][k] + rest[b].t[k]; };
            // 4-е полуслово вершины в файле
            std::vector<int> w4(md.verts.size(), -1);
            {
                const Bytes& blk = c.blocks[c.actors[la.at.part].block].data;
                for (int i = 0; i < md.nv_disk && md.vert_off + i * 8 + 8 <= blk.size(); i++) w4[i] = s16(&blk[md.vert_off + i * 8 + 6]);
            }
            int w_eq_max = 0, w_valid = 0;
            for (int i = 0; i < md.nv_disk; i++) { w_valid += w4[i] >= 0 && w4[i] < nb; w_eq_max += w4[i] == md.vbone[i]; }
            // кость по диапазонам: байт +7 записи кости — число троек вершин (func_80073F10: node+66, RTPT по 3 подряд)
            std::vector<int> rb(md.verts.size(), -1);
            int sum = 0;
            for (int b = 0; b < nb; b++)
                for (int k = 0; k < md.bones[b].flags * 3; k++, sum++)
                    if (sum < (int)rb.size()) rb[sum] = b;
            int r_eq_w = 0, r_eq_max = 0, used = 0, used_eq = 0;
            for (int i = 0; i < md.nv_disk; i++) {
                r_eq_w += rb[i] == w4[i];
                r_eq_max += rb[i] == md.vbone[i];
                if (!users[i].empty()) { used++; used_eq += rb[i] == md.vbone[i]; }
            }
            std::cout << strfmt("%s w4: valid %d of %d, equal to vertex-bone %d; ranges: sum %d (verts %d), =w4 %d, =vertex-bone %d, used %d (=vb %d)\n",
                                la.id.c_str(), w_valid, md.nv_disk, w_eq_max, sum, md.nv_disk, r_eq_w, r_eq_max, used, used_eq);
            for (int i = 0; i < md.nv_disk; i++)
                if (!users[i].empty() && rb[i] != md.vbone[i]) {
                    std::string u;
                    for (int b : users[i]) u += strfmt(" %d", b);
                    std::cout << strfmt("     v%d range-bone %d vertex-bone %d w4 %d users%s\n", i, rb[i], md.vbone[i], w4[i], u.c_str());
                }
            auto stats = [&](int rule) {   // 0 — кость вершины (старшая), 1 — кость примитива, 2 — младшая, 3 — w4
                std::vector<float> e;
                for (auto& p : md.prims) {
                    float q[3][3];
                    for (int k = 0; k < 3; k++) {
                        int vi = p.vi[k] < md.verts.size() ? p.vi[k] : 0;
                        int b = rule == 0 ? md.vbone[vi] : rule == 1 ? p.bone : rule == 2 ? *users[vi].begin()
                              : rule == 3 ? (w4[vi] >= 0 && w4[vi] < nb ? w4[vi] : md.vbone[vi]) : (rb[vi] >= 0 ? rb[vi] : md.vbone[vi]);
                        pos(vi, b, q[k]);
                    }
                    float mx = 0;
                    for (int k = 0; k < 3; k++) {
                        float dx = q[k][0] - q[(k + 1) % 3][0], dy = q[k][1] - q[(k + 1) % 3][1], dz = q[k][2] - q[(k + 1) % 3][2];
                        mx = std::max(mx, sqrtf(dx * dx + dy * dy + dz * dz));
                    }
                    e.push_back(mx);
                }
                std::sort(e.begin(), e.end());
                float med = e.empty() ? 0 : e[e.size() / 2];
                int big = 0;
                for (float x : e) big += x > med * 4 && x > 60;
                return strfmt("med %4.0f p99 %5.0f max %5.0f big %3d", med, e.empty() ? 0.f : e[e.size() * 99 / 100], e.empty() ? 0.f : e.back(), big);
            };
            std::cout << strfmt("%-18s bones %2d back %d verts %4d shared %3d beyond %d\n   vertex-bone: %s\n   prim-bone:   %s\n   min-bone:    %s\n   w4-bone:     %s\n   range-bone:  %s\n",
                                la.id.c_str(), nb, back, (int)md.verts.size(), shared, beyond, stats(0).c_str(), stats(1).c_str(), stats(2).c_str(),
                                stats(3).c_str(), stats(4).c_str());
            if (argc > 3 && la.id == argv[3])
                for (int i = 0; i < (int)md.verts.size(); i++) {
                    std::string u;
                    for (int b : users[i]) u += strfmt(" %d", b);
                    std::cout << strfmt("   v%3d %6d %6d %6d w4 %5d users%s\n", i, md.verts[i][0], md.verts[i][1], md.verts[i][2], w4[i], u.c_str());
                }
            if (argc > 3 && la.id == argv[3])
                for (int i = 0; i < nb; i++)
                    std::cout << strfmt("   bone %2d parent %2d off %6d %6d %6d flags %02x nt %3d nq %3d\n", i, md.bones[i].parent, md.bones[i].ox,
                                        md.bones[i].oy, md.bones[i].oz, md.bones[i].flags, md.bones[i].nt, md.bones[i].nq);
        }
    } else if (cmd == "spawnmot") {   // чьи движения: таблицы движений в командах появления (20/59/5B) → модель
        Library lib;
        lib.build(d);
        std::map<uint64_t, std::string> idk;
        for (auto& a : lib.actors) idk[a.key] = a.id;
        std::map<int, std::set<std::string>> ref;   // движение каталога → кто его играет по таблицам
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room) continue;
            std::map<uint32_t, std::pair<int, int>> hdr2m;
            for (size_t si = 0; si < c.motion_sets.size(); si++) {
                auto& ms = c.motion_sets[si];
                if (ms.block < 0 || ms.ext) continue;
                for (size_t mi = 0; mi < ms.motions.size(); mi++) hdr2m[c.blocks[ms.block].dest + ms.motions[mi].hdr] = {(int)si, (int)mi};
            }
            std::map<uint32_t, int> mdl2a;
            for (size_t ai = 0; ai < c.actors.size(); ai++)
                if (c.actors[ai].block >= 0) mdl2a[c.blocks[c.actors[ai].block].dest + c.actors[ai].model.hdr] = (int)ai;
            auto rd32 = [&](uint32_t addr, uint32_t& v) {
                for (auto& b : c.blocks)
                    if (addr >= b.dest && addr + 4 <= b.dest + b.data.size()) { v = le32(&b.data[addr - b.dest]); return true; }
                return false;
            };
            json en = room_enemies_json(c);
            std::set<std::pair<int, int>> seen_local;
            for (auto& e : en["enemies"]) {
                const uint32_t model = (uint32_t)std::stoul(e.value("model", std::string("0")), nullptr, 16);
                const uint32_t mot = (uint32_t)std::stoul(e.value("motions", std::string("0")), nullptr, 16);
                std::string who = "?";
                auto ai = mdl2a.find(model);
                if (ai != mdl2a.end()) {
                    const ActorPart& a = c.actors[ai->second];
                    uint64_t k = actor_key_blk(c.blocks[a.block].data, c.blocks[a.block].dest, a.model.hdr);
                    who = idk.count(k) ? idk[k] : strfmt("key%016llx", (unsigned long long)k);
                }
                int n = 0, matched = 0;
                uint32_t first = 0;
                for (int i = 0; i < 300; i++) {
                    uint32_t v = 0;
                    if (!rd32(mot + i * 4, v) || v < 0x80000000u || v >= 0x80200000u) break;
                    if (i == 0) first = v;
                    if (mot + i * 4 >= first && first) break;
                    n++;
                    auto it = hdr2m.find(v);
                    if (it != hdr2m.end()) {
                        matched++;
                        seen_local.insert(it->second);
                        const int m = lib.motion_at(&f, it->second.first, it->second.second);
                        if (m >= 0) ref[m].insert(who);
                    }
                }
                std::cout << strfmt("%-6s op %s kind %2d %-16s model %08X table %08X n %3d matched %3d\n", f.stem.c_str(), e.value("op", "").c_str(),
                                    e.value("kind", 0), who.c_str(), model, mot, n, matched);
            }
            // наборы файла: сколько движений не попало ни в одну таблицу
            for (size_t si = 0; si < c.motion_sets.size(); si++) {
                auto& ms = c.motion_sets[si];
                if (ms.block < 0 || ms.ext) continue;
                int un = 0;
                for (size_t mi = 0; mi < ms.motions.size(); mi++) un += !seen_local.count({(int)si, (int)mi});
                std::cout << strfmt("%-6s   set %zu bones %2d motions %3zu not in tables %3d\n", f.stem.c_str(), si, ms.nbones, ms.motions.size(), un);
            }
        }
        // итог по движениям каталога: сколько с одним владельцем, с несколькими, без таблицы
        int one = 0, many = 0, none = 0;
        std::map<std::string, int> combos;
        for (size_t m = 0; m < lib.motions.size(); m++) {
            auto it = ref.find((int)m);
            if (it == ref.end()) { none++; continue; }
            if (it->second.size() == 1) one++;
            else {
                many++;
                std::string k;
                for (auto& s : it->second) k += s + " ";
                combos[k]++;
            }
        }
        std::cout << strfmt("motions: one owner %d, several %d, no table %d\n", one, many, none);
        for (auto& kv : combos) std::cout << "  shared by " << kv.first << ": " << kv.second << "\n";
    } else if (cmd == "stackat" && argc > 5) {   // 08.11.2026 (S22f): stackat <image> <ROOM> <x> <z> - every polygon of the room's body over that spot
        Library lib;
        lib.build(d);
        const float px = (float)atof(argv[4]), pz = (float)atof(argv[5]);
        for (auto& r : lib.rooms) {
            if (r.f->stem != argv[3]) continue;
            FileContent c;
            if (!analyze(d, *r.f, c)) continue;
            for (size_t mi = 0; mi < c.meshes.size(); mi++) {
                auto& m = c.meshes[mi];
                if (m.kind != "room") continue;
                for (size_t ti = 0; ti < m.tris.size(); ti++) {
                    const MTri& t = m.tris[ti];
                    auto e = [&](int a, int b) { return (t.v[b].x - t.v[a].x) * (pz - t.v[a].z) - (t.v[b].z - t.v[a].z) * (px - t.v[a].x); };
                    const float d0 = e(0, 1), d1 = e(1, 2), d2 = e(2, 0);
                    if (!((d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0))) continue;
                    // the texels it shows: how many 0x0000, STP=1, STP=0 and their mean colour (5 bits each)
                    const int tpx = (t.tpage & 15) * 64, tpy = ((t.tpage >> 4) & 1) * 256, dm = (t.tpage >> 7) & 3;
                    const int u0 = std::min({t.v[0].u, t.v[1].u, t.v[2].u}), u1 = std::max({t.v[0].u, t.v[1].u, t.v[2].u});
                    const int v0 = std::min({t.v[0].v, t.v[1].v, t.v[2].v}), v1 = std::max({t.v[0].v, t.v[1].v, t.v[2].v});
                    int nz = 0, ns = 0, no = 0;
                    double sr = 0, sg = 0, sb = 0;
                    for (int v = v0; v <= v1; v++)
                        for (int u = u0; u <= u1; u++) {
                            uint16_t w;
                            if (dm == 0) w = c.vram.at(clut_x(t.clut) + ((c.vram.at(tpx + (u >> 2), tpy + v) >> ((u & 3) * 4)) & 15), clut_y(t.clut));
                            else if (dm == 1) w = c.vram.at(clut_x(t.clut) + ((c.vram.at(tpx + (u >> 1), tpy + v) >> ((u & 1) * 8)) & 255), clut_y(t.clut));
                            else w = c.vram.at(tpx + u, tpy + v);
                            if (w == 0) { nz++; continue; }
                            (w & 0x8000 ? ns : no)++;
                            sr += w & 31; sg += (w >> 5) & 31; sb += (w >> 10) & 31;
                        }
                    const int nn = std::max(1, ns + no);
                    const float y = (t.v[0].y + t.v[1].y + t.v[2].y) / 3.0f;
                    std::cout << strfmt("mesh %d tri %d y%.0f code %02X%s mode %d rgb %06X %06X %06X tp %04X clut %04X uv %d-%d,%d-%d texels 0:%d stp:%d "
                                        "solid:%d mean5 %.1f %.1f %.1f\n", (int)mi, (int)ti, y, t.code, (t.code & 2) ? " SEMI" : "", (t.tpage >> 5) & 3,
                                        t.rgb[0], t.rgb[1], t.rgb[2], t.tpage, t.clut, u0, u1, v0, v1, nz, ns, no, sr / nn, sg / nn, sb / nn);
                }
            }
        }
    } else if (cmd == "lightstat") {   // 09.11.2026 (S36): every room's light table - its ambient, the two directional lights, the lamps
        Library lib;
        lib.build(d);
        int rooms = 0, amb0 = 0, d_on[2] = {0, 0}, d_vec[2] = {0, 0}, d_none[2] = {0, 0}, both = 0, lon = 0, loff = 0, hid[2] = {0, 0};
        for (auto& r : lib.rooms) {
            FileContent c;
            if (!analyze(d, *r.f, c)) continue;
            RoomLights g;
            if (!lights_parse(c.room.lights, g)) { std::cout << r.f->stem << " no table\n"; continue; }
            rooms++;
            const uint8_t* s = g.sec.data();
            amb0 += !s[8] && !s[9] && !s[10];
            std::string line = strfmt("%s set1 %d set2 %d amb %3d %3d %3d", r.f->stem.c_str(), g.n1, g.n2, s[8], s[9], s[10]);
            for (int dd = 0; dd < 2; dd++) {
                const bool on = (s[6] >> dd) & 1;
                int v[3];
                bool vec = false;
                for (int k = 0; k < 3; k++) { v[k] = s16(&s[12 + 6 * dd + 2 * k]); vec = vec || v[k] != 0; }
                (on ? d_on : vec ? d_vec : d_none)[dd]++;
                line += strfmt(" | dir%d %s %6d %6d %6d col %3d %3d %3d", dd + 1, on ? "ON " : vec ? "off" : "-  ", v[0], v[1], v[2], s[24 + 6 * dd],
                               s[25 + 6 * dd], s[26 + 6 * dd]);
            }
            both += (s[6] & 3) == 3;
            int on_n = 0, off_n = 0;
            for (int i = 0; i < g.n1 + g.n2; i++) (s[36 + 20 * i + 3] ? on_n : off_n)++;
            lon += on_n;
            loff += off_n;
            hid[0] += (s[6] & 1) && g.n1;
            hid[1] += (s[6] & 2) && g.n2;
            std::cout << line << strfmt(" | lamps on %d off %d\n", on_n, off_n);
        }
        std::cout << strfmt("rooms %d: ambient black %d; dir1 on %d, off with a vector %d, none %d; dir2 on %d, off with a vector %d, none %d; "
                            "both on %d; lamps on %d, off %d; set 1 lamps with dir1 on: %d rooms, set 2 with dir2 on: %d rooms\n",
                            rooms, amb0, d_on[0], d_vec[0], d_none[0], d_on[1], d_vec[1], d_none[1], both, lon, loff, hid[0], hid[1]);
    } else if (cmd == "untex") {   // 09.11.2026 (S36): the rooms' polygons with no texture (the GPU code's bit 2 clear), a quad once
        Library lib;
        lib.build(d);
        int all = 0, with = 0;
        std::map<int, int> codes;
        for (auto& r : lib.rooms) {
            FileContent c;
            if (!analyze(d, *r.f, c)) continue;
            int n = 0, tot = 0;
            std::string ex;
            for (auto& m : c.meshes) {
                if (m.kind != "room") continue;
                for (auto& t : m.tris) {
                    if (t.part == 2) continue;
                    tot++;
                    if (t.code & 4) continue;
                    n++;
                    codes[t.code]++;
                    if (ex.size() < 400)
                        ex += strfmt(" [%02X %s rec %X g%d rgb %06X uv %d,%d tp %04X cl %04X]", t.code, t.part ? "quad" : "tri", t.rec, t.group, t.rgb[0],
                                     t.v[0].u, t.v[0].v, t.tpage, t.clut);
                }
            }
            if (!n) continue;
            with++;
            all += n;
            std::cout << strfmt("%s %d of %d polygons%s\n", r.f->stem.c_str(), n, tot, ex.c_str());
        }
        std::string cs;
        for (auto& kv : codes) cs += strfmt(" %02X:%d", kv.first, kv.second);
        std::cout << strfmt("rooms with polygons without a texture: %d, polygons %d; codes%s\n", with, all, cs.c_str());
    } else if (cmd == "polyflags") {   // 12.11.2026 (S47): the room meshes' polygon records - the top bytes of their colours after the
        // first (the PS1 draws none: triangle +35 +39, quad +43 +47 +51; S47 meant Opaque for bit 0 of the second colour's, +35 / +43): not
        // 0? They are (84388 of 193635 records, that bit in 34642), so Opaque stays in polygon_uv.json
        Library lib;
        lib.build(d);
        int rooms = 0;
        long long recs = 0, nz = 0, flag = 0;
        std::map<int, long long> vals;
        for (auto& r : lib.rooms) {
            FileContent c;
            if (!analyze(d, *r.f, c)) continue;
            rooms++;
            int n = 0;
            std::string ex;
            for (auto& m : c.meshes) {
                if (m.kind != "room" || m.block < 0 || m.block >= (int)c.blocks.size()) continue;
                const Bytes& blk = c.blocks[(size_t)m.block].data;
                for (auto& t : m.tris) {
                    if (t.part == 2) continue;
                    const bool quad = t.part != 0;
                    const uint32_t first = t.rec + (quad ? 43u : 35u), cnt = quad ? 3u : 2u;
                    if ((uint64_t)first + 4u * (cnt - 1) >= blk.size()) continue;
                    recs++;
                    bool any = false;
                    for (uint32_t k = 0; k < cnt; k++)
                        if (const uint8_t b = blk[first + 4 * k]) {
                            vals[b]++;
                            any = true;
                        }
                    flag += blk[first] & 1;
                    if (!any) continue;
                    n++;
                    if (ex.size() < 300)
                        ex += strfmt(" [%s rec %X: %02X %02X %02X]", quad ? "quad" : "tri", t.rec, blk[first], blk[first + 4], quad ? blk[first + 8] : 0);
                }
            }
            nz += n;
            if (n) std::cout << strfmt("%s %d records with a top byte not 0%s\n", r.f->stem.c_str(), n, ex.c_str());
        }
        std::string vs;
        for (auto& kv : vals) vs += strfmt(" %02X:%lld", kv.first, kv.second);
        std::cout << strfmt("rooms %d, polygon records %lld: with a colour's top byte not 0 - %lld, with bit 0 of the second colour's top byte - %lld; "
                            "values%s\n",
                            rooms, recs, nz, flag, vs.c_str());
    } else if (cmd == "twosided") {   // 09.11.2026 (S36): the game's two-sided rule (twosided.h) over the rooms' bodies [STxxx ...]
        Library lib;
        lib.build(d);
        FileContent core;
        const DiscFile* cf = d.find("CORE.DAT");
        const bool core_ok = cf && analyze(d, *cf, core);
        std::set<std::string> only;
        for (int i = 3; i < argc; i++) only.insert(upper(argv[i]));
        long long sum[6] = {0, 0, 0, 0, 0, 0}, all = 0;
        double ms_all = 0, ms_max = 0;
        std::cout << strfmt("the list: %d windows\n", two_sided_list_size());
        for (auto& r : lib.rooms) {
            const std::string stem = r.f->stem;
            if (!only.empty() && !only.count(stem.substr(0, 5))) continue;
            FileContent c;
            if (!analyze(d, *r.f, c) || c.vram.px.size() < (size_t)1024 * 512) continue;
            Vram v = c.vram;   // with CORE's over it, as the studio's view (room_vram)
            if (core_ok && core.vram.px.size() >= (size_t)1024 * 512)
                for (const Upload& u : core.uploads)
                    for (int y = std::max(0, u.y); y < u.y + u.h && y < 512; y++)
                        for (int x = std::max(0, u.x); x < u.x + u.w && x < 1024; x++) v.px[(size_t)y * 1024 + x] = core.vram.px[(size_t)y * 1024 + x];
            std::vector<MTri> tris;
            for (auto& m : c.meshes)
                if (m.kind == "room") tris.insert(tris.end(), m.tris.begin(), m.tris.end());
            TsCache tc;
            const auto t0 = std::chrono::steady_clock::now();
            const std::vector<uint8_t> why = two_sided_rule(tris, v, two_sided_room_code(stem), &tc);
            const auto t1 = std::chrono::steady_clock::now();
            const std::vector<uint8_t> again = two_sided_rule(tris, v, two_sided_room_code(stem), &tc);   // as a drag: the windows read
            const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
            const double ms2 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
            if (again != why) std::cout << stem << ": the cached call differs\n";
            int n[6] = {0, 0, 0, 0, 0, 0};
            for (uint8_t w : why) {
                for (int b = 0; b < 5; b++)
                    if (w & (1 << b)) n[b]++;
                if (two_sided_back(w)) n[5]++;
            }
            for (int b = 0; b < 6; b++) sum[b] += n[b];
            all += (long long)tris.size();
            ms_all += ms;
            ms_max = std::max(ms_max, ms);
            std::cout << strfmt("%s: %d triangles, backs drawn %d (semi %d, alpha %d, hazard %d, list %d; pairs %d), %.1f ms, again %.1f ms\n", stem.c_str(),
                                (int)tris.size(), n[5], n[0], n[1], n[2], n[3], n[4], ms, ms2);
        }
        std::cout << strfmt("all: %lld triangles, backs drawn %lld (semi %lld, alpha %lld, hazard %lld, list %lld; pairs %lld), %.0f ms, a room at most %.1f ms\n",
                            all, sum[5], sum[0], sum[1], sum[2], sum[3], sum[4], ms_all, ms_max);
    } else if (cmd == "roomdyn") {   // 13.11.2026 (S49): roomdyn <image> [ROOM...] [--script <script.txt>] - the groups the story
        // changes (roombake.h RoomDyn); --script: that text of the script (a mod's rooms\STxxx\script.txt) in place of the disc's,
        // read as Display reads the edited one (one room named); (S102) --flags B/b,B/b: the flags set for the game's room model
        // (the lines "no shot shows" and "assembled" of a named room; else every flag clear)
        Library lib;
        lib.build(d);
        std::set<std::string> want;
        std::string text_path, flag_txt;
        std::map<int, bool> flags_on;
        for (int i = 3; i < argc; i++) {
            if (!strcmp(argv[i], "--script") && i + 1 < argc) text_path = argv[++i];
            else if (!strcmp(argv[i], "--flags") && i + 1 < argc) {
                flag_txt = argv[++i];
                for (size_t p = 0; p < flag_txt.size();) {
                    size_t e = flag_txt.find(',', p);
                    if (e == std::string::npos) e = flag_txt.size();
                    const std::string f = flag_txt.substr(p, e - p);
                    const size_t sl = f.find('/');
                    if (sl == std::string::npos) { std::cerr << "--flags: bank/bit, not " << f << "\n"; return 1; }
                    flags_on[atoi(f.substr(0, sl).c_str()) * 1000 + atoi(f.substr(sl + 1).c_str())] = true;
                    p = e + 1;
                }
            } else want.insert(argv[i]);
        }
        if (!text_path.empty() && want.size() != 1) { std::cerr << "--script: name one room\n"; return 1; }
        for (auto& r : lib.rooms) {
            if (!want.empty() && !want.count(r.f->stem)) continue;
            FileContent c;
            if (!analyze(d, *r.f, c) || !c.is_room || c.room_block < 0) continue;
            Bytes sec;
            std::vector<int> cams;
            if (!room_dyn_inputs(c.blocks[c.room_block].data, c.room, sec, cams)) { std::cout << r.f->stem << ": no script\n"; continue; }
            if (!text_path.empty()) {
                Bytes tb;
                ScriptImage im;
                std::vector<ScriptAtom> atoms;
                std::string e;
                if (!read_file(u8path(text_path), tb)) { std::cerr << "cannot read " << text_path << "\n"; return 1; }
                int kept = 0;
                if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e) || !script_from_text(im, std::string(tb.begin(), tb.end()), atoms, e) ||
                    (kept = script_keep_pieces(atoms), !script_assemble(im, atoms, sec, e))) {
                    std::cerr << text_path << ": " << e << "\n";
                    return 1;
                }
                std::cout << "script " << text_path << "\n";
                if (kept) std::cout << strfmt("  %d DESTROY of its own pieces' slots made empty, as in the game\n", kept);
            }
            const RoomDyn y = room_dyn(sec, cams, c.room.stage);
            if (!y.ok) { std::cout << r.f->stem << ": " << y.err << "\n"; continue; }
            std::cout << strfmt("%s: %d routines (%d init, %d shot, %d event), %d start states from %d flag tests\n", r.f->stem.c_str(), y.subs,
                                y.n_init, y.n_shot, y.n_event, y.states, y.flag_tests);
            std::cout << "  NARROW (runtime): " << room_dyn_narrow(y) << "\n";
            if (argc > 3) {   // rooms named: the script's size and the shot routines too
                std::string t;
                for (int s : y.shots) t += " " + std::to_string(s);
                std::cout << strfmt("  script %u bytes at %X, cameras %d; shots:", (unsigned)sec.size(), c.room.script_off, (int)cams.size()) << t << "\n";
            }
            for (const auto& [g, w] : y.why) std::cout << "  " << hex_up(g, 6) << " " << w << "\n";
            for (const auto& [sl, gs] : y.moved)   // (S200) what the script moves or turns while she is in the room: slot, group, routines
                for (const auto& [g, who] : gs) {
                    std::string t;
                    for (int w : who) t += " " + std::to_string(w);
                    std::cout << "  moves: slot " << sl << " " << hex_up(g, 6) << " by" << t << "\n";
                }
            for (const auto& [sl, gs] : room_start_goes(c, y))   // (S203) what the room's start puts up on some of its ways only
                for (uint32_t g : gs) {
                    int on = 0;
                    for (const auto& w : y.start_ways) {
                        bool here = false;
                        for (size_t k = 0; k < w.size(); k++) here = here || (w[k] == 1 && y.start[k].slot == sl && y.start[k].gp == g);
                        on += here;
                    }
                    std::cout << strfmt("  goes: slot %d %s there on %d of the start's %d ways, nothing in its place\n", sl, hex_up(g, 6).c_str(), on, (int)y.start_ways.size());
                }
            for (const auto& [sl, gs] : y.never) {
                std::string t;
                for (uint32_t g : gs) t += " " + hex_up(g, 6) + (room_dyn_never(y, g) ? "" : "(seen in another slot)");
                std::cout << "  never: slot " << sl << ":" << t << "\n";
            }
            if (argc > 3) {   // rooms named: the slots' own letters too (a piece of the Pieces list is a slot)
                std::string t;
                for (const auto& [sl, w] : y.slot_why) t += strfmt(" %d:%s", sl, w.c_str());
                std::cout << "  slots:" << t << "\n";
                // 03.12.2026 (S102): the game's room model from the script at the flags (--flags; else every flag clear;
                // roombake.h room_shot_seen): the groups some camera's shot leaves in a slot and none leaves shown, slot:group (the
                // game's "no camera shows (the story's)"; with no camera's routine - none), the assembled set, the flags read
                const RoomShotSeen z = room_shot_seen(sec, cams, flags_on);
                const std::string at = flag_txt.empty() ? "flags clear" : "flags " + flag_txt;
                std::string u, a, q;
                for (const auto& [sl, g] : z.slot_any)
                    if (z.routines && g >= 0x100000u && !z.shown.count(g)) u += strfmt(" %d:%s", sl, hex_up(g, 6).c_str());
                for (uint32_t g : z.made) a += " " + hex_up(g, 6);
                for (const auto& [key, v] : z.asked) q += strfmt(" %d/%d%s", key / 1000, key % 1000, v ? "=1" : "");
                std::cout << "  no shot shows (" << at << "):" << (u.empty() ? std::string(" none") : u) << "\n";
                std::cout << "  assembled (" << at << "):" << (a.empty() ? std::string(" none") : a) << "\n";
                std::cout << "  flags read:" << (q.empty() ? std::string(" none") : q) << "\n";
            }
        }
    } else if (cmd == "semicheck") {   // 08.11.2026 (S22f): the semi-transparent polygons of the rooms' bodies - code, mode, texture
        Library lib;
        lib.build(d);
        for (auto& r : lib.rooms) {
            FileContent c;
            if (!analyze(d, *r.f, c)) continue;
            std::map<std::string, int> n;
            std::string big;
            for (auto& m : c.meshes) {
                if (m.kind != "room") continue;
                for (auto& t : m.tris) {
                    if (!(t.code & 2)) continue;
                    const int mode = (t.tpage >> 5) & 3;
                    n[strfmt("%02X/m%d", t.code, mode)]++;
                    const float ax = t.v[1].x - t.v[0].x, ay = t.v[1].y - t.v[0].y, az = t.v[1].z - t.v[0].z;
                    const float bx = t.v[2].x - t.v[0].x, by = t.v[2].y - t.v[0].y, bz = t.v[2].z - t.v[0].z;
                    const float cx = ay * bz - az * by, cy = az * bx - ax * bz, cz = ax * by - ay * bx;
                    const float area = 0.5f * sqrtf(cx * cx + cy * cy + cz * cz) / 1e6f;   // m2
                    if (area >= 0.5f && big.size() < 600)
                        big += strfmt("  [%02X m%d %.1fm2 y%d up%.2f rgb %06X %06X %06X uv %d,%d tp %04X]", t.code, mode, area, (int)t.v[0].y,
                                      fabsf(cy) / std::max(1.0f, sqrtf(cx * cx + cy * cy + cz * cz)), t.rgb[0], t.rgb[1], t.rgb[2], t.v[0].u, t.v[0].v, t.tpage);
                }
            }
            if (n.empty()) continue;
            std::string s;
            for (auto& kv : n) s += strfmt(" %s:%d", kv.first.c_str(), kv.second);
            // the texels of each semi triangle facing up (0x0000 / STP=1 / STP=0) and a solid floor under its middle (up to 300 mm)
            auto texel = [&](uint16_t tp, uint16_t clut, int u, int v) -> uint16_t {
                const int tpx = (tp & 15) * 64, tpy = ((tp >> 4) & 1) * 256, dm = (tp >> 7) & 3;
                if (dm == 0) return c.vram.at(clut_x(clut) + ((c.vram.at(tpx + (u >> 2), tpy + v) >> ((u & 3) * 4)) & 15), clut_y(clut));
                if (dm == 1) return c.vram.at(clut_x(clut) + ((c.vram.at(tpx + (u >> 1), tpy + v) >> ((u & 1) * 8)) & 255), clut_y(clut));
                return c.vram.at(tpx + u, tpy + v);
            };
            auto in_xz = [](const MTri& t, float x, float z) {
                auto e = [&](int a, int b) { return (t.v[b].x - t.v[a].x) * (z - t.v[a].z) - (t.v[b].z - t.v[a].z) * (x - t.v[a].x); };
                const float d0 = e(0, 1), d1 = e(1, 2), d2 = e(2, 0);
                return (d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0);
            };
            int up_n = 0, floor_n = 0;
            long long tz = 0, ts = 0, to = 0;
            std::string nofloor;
            for (auto& m : c.meshes) {
                if (m.kind != "room") continue;
                for (auto& t : m.tris) {
                    if (!(t.code & 2)) continue;
                    const float ax = t.v[1].x - t.v[0].x, ay = t.v[1].y - t.v[0].y, az = t.v[1].z - t.v[0].z;
                    const float bx = t.v[2].x - t.v[0].x, by = t.v[2].y - t.v[0].y, bz = t.v[2].z - t.v[0].z;
                    const float cx = ay * bz - az * by, cy = az * bx - ax * bz, cz = ax * by - ay * bx;
                    const float len = std::max(1.0f, sqrtf(cx * cx + cy * cy + cz * cz));
                    if (fabsf(cy) / len < 0.9f || 0.5f * len / 1e6f < 0.2f) continue;
                    up_n++;
                    int z0 = 0, s1 = 0, o0 = 0;
                    const int u0 = std::min({t.v[0].u, t.v[1].u, t.v[2].u}), u1 = std::max({t.v[0].u, t.v[1].u, t.v[2].u});
                    const int v0 = std::min({t.v[0].v, t.v[1].v, t.v[2].v}), v1 = std::max({t.v[0].v, t.v[1].v, t.v[2].v});
                    const float du1 = (float)t.v[1].u - t.v[0].u, dv1 = (float)t.v[1].v - t.v[0].v;
                    const float du2 = (float)t.v[2].u - t.v[0].u, dv2 = (float)t.v[2].v - t.v[0].v, den = du1 * dv2 - du2 * dv1;
                    for (int v = v0; v <= v1; v++)
                        for (int u = u0; u <= u1; u++) {
                            if (fabsf(den) > 1e-3f) {
                                const float pu = u + 0.5f - t.v[0].u, pv = v + 0.5f - t.v[0].v;
                                const float l1 = (pu * dv2 - du2 * pv) / den, l2 = (du1 * pv - pu * dv1) / den;
                                if (l1 < -0.01f || l2 < -0.01f || l1 + l2 > 1.01f) continue;
                            }
                            const uint16_t w = texel(t.tpage, t.clut, u, v);
                            if (w == 0) z0++; else if (w & 0x8000) s1++; else o0++;
                        }
                    tz += z0; ts += s1; to += o0;
                    const float mx = (t.v[0].x + t.v[1].x + t.v[2].x) / 3.0f, my = (t.v[0].y + t.v[1].y + t.v[2].y) / 3.0f;
                    const float mz = (t.v[0].z + t.v[1].z + t.v[2].z) / 3.0f;
                    bool fl = false;
                    for (auto& m2 : c.meshes) {
                        if (m2.kind != "room" || fl) continue;
                        for (auto& q : m2.tris) {
                            if (q.code & 2) continue;
                            const float qy = (q.v[0].y + q.v[1].y + q.v[2].y) / 3.0f;
                            if (qy < my - 5 || qy > my + 300 || !in_xz(q, mx, mz)) continue;
                            fl = true;
                            break;
                        }
                    }
                    floor_n += fl;
                    if (argc > 3 && r.f->stem == argv[3])   // one room named: each triangle facing up, where it is
                        std::cout << strfmt("  tri x%.0f z%.0f y%.0f m%d %s rgb %06X %06X %06X tp %04X clut %04X texels 0:%d stp:%d solid:%d floor %d\n", mx,
                                            mz, my, (t.tpage >> 5) & 3, 0.5f * len / 1e6f >= 0.5f ? "big" : "", t.rgb[0], t.rgb[1], t.rgb[2],
                                            t.tpage, t.clut, z0, s1, o0, (int)fl);
                    if (!fl && nofloor.size() < 500)
                        nofloor += strfmt("  [m%d %.1fm2 y%d rgb %06X tp %04X texels 0:%d stp:%d solid:%d]", (t.tpage >> 5) & 3, 0.5f * len / 1e6f,
                                          (int)my, t.rgb[0], t.tpage, z0, s1, o0);
                }
            }
            if (up_n)
                s += strfmt("\n  facing up %d, solid floor under %d; texels 0x0000 %lld, STP=1 %lld, STP=0 %lld%s%s", up_n, floor_n, tz, ts, to,
                            nofloor.empty() ? "" : "\n  no floor under:", nofloor.c_str());
            std::cout << "rooms/" << r.f->stem << s << "\n" << big << (big.empty() ? "" : "\n");
        }
    } else if (cmd == "meshcheck") {   // вытянутые треугольники неподвижных мешей и тел комнат: ребро ≫ медианы
        Library lib;
        lib.build(d);
        auto check = [&](const std::string& name, const std::vector<MTri>& tris) {
            std::vector<float> e;
            for (auto& t : tris) {
                float mx = 0;
                for (int k = 0; k < 3; k++) {
                    const MVert &a = t.v[k], &b = t.v[(k + 1) % 3];
                    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
                    mx = std::max(mx, sqrtf(dx * dx + dy * dy + dz * dz));
                }
                e.push_back(mx);
            }
            if (e.empty()) return;
            std::vector<float> s = e;
            std::sort(s.begin(), s.end());
            const float med = s[s.size() / 2];
            int big = 0;
            for (float x : e) big += x > med * 8 && x > 400;
            std::cout << strfmt("%-30s tris %5d med %6.0f p99 %6.0f max %6.0f big %d\n", name.c_str(), (int)e.size(), med, s[s.size() * 99 / 100], s.back(), big);
        };
        for (auto& m : lib.meshes) {
            FileContent c;
            if (!analyze(d, *m.at.f, c) || m.at.part < 0 || m.at.part >= (int)c.meshes.size()) continue;
            check(m.cat + "/" + m.id, c.meshes[m.at.part].tris);
        }
        for (auto& r : lib.rooms) {
            FileContent c;
            if (!analyze(d, *r.f, c)) continue;
            for (auto& m : c.meshes) if (m.kind == "room") check("rooms/" + r.f->stem, m.tris);
        }
    } else if (cmd == "list") {
        for (auto& f : d.files) {
            if (f.cat.empty()) continue;
            FileContent c;
            analyze(d, f, c);
            std::cout << strfmt("%-16s %-14s %9u  %s\n", f.name.c_str(), f.cat.c_str(), f.size, c.summary.c_str());
        }
    } else if (cmd == "export") {
        if (argc < 4) return usage();
        fs::path root = u8path(argv[3]) / "source";
        ExportLog log;
        ExportOptions o;
        // 08.10.2026: format=gltf|fbx|obj among the names - the format of meshes and models
        for (int i = 4; i < argc; i++) {
            const std::string a = argv[i];
            if (a.rfind("format=", 0) == 0 && !model_format_parse(a.substr(7), o.model_format)) {
                std::cerr << "unknown format: " << a.substr(7) << " (gltf, fbx, obj)\n";
                return 2;
            }
        }
        Exporter ex(d, root, o, &log);
        Library lib;
        lib.build(d);
        std::vector<const DiscFile*> todo;
        std::vector<int> actors, meshes;
        std::vector<const DiscFile*> scenes;
        bool want_lib = argc == 4;
        for (int i = 4; i < argc; i++) {
            const std::string a = argv[i];
            if (a.rfind("format=", 0) == 0 || a.rfind("anim=", 0) == 0 || a.rfind("motion=", 0) == 0) continue;
            if (a == "library") { want_lib = true; continue; }
            if (a.rfind("scene:", 0) == 0) {                   // 06.10.2026: движения сцен комнаты
                for (auto& f : d.files) if (f.cat == "rooms" && f.stem == upper(a.substr(6))) scenes.push_back(&f);
                continue;
            }
            bool hit = false;
            for (size_t k = 0; k < lib.actors.size(); k++) if (lib.actors[k].id == a) { actors.push_back((int)k); hit = true; }
            for (size_t k = 0; k < lib.meshes.size(); k++) if (lib.meshes[k].id == a) { meshes.push_back((int)k); hit = true; }
            for (auto& f : d.files)
                if (!f.cat.empty() && (upper(a) == f.stem || upper(a) == f.name)) { todo.push_back(&f); hit = true; }
            if (!hit) std::cerr << "no such file or catalog name: " << a << "\n";
        }
        if (argc == 4) for (auto& f : d.files) if (!f.cat.empty()) todo.push_back(&f);
        ex.export_files(todo);
        int nlib = 0;
        // 08.10.2026: anim=<pack> (anim_packs.h keys; anim=? lists them) or motion=<NAME> for the listed models
        std::string anim, motion;
        for (int i = 4; i < argc; i++) {
            const std::string a = argv[i];
            if (a.rfind("anim=", 0) == 0) anim = a.substr(5);
            if (a.rfind("motion=", 0) == 0) motion = a.substr(7);
        }
        for (int k : actors) {
            if (anim.empty() && motion.empty()) { nlib += ex.export_actor(lib, k); continue; }
            if (anim == "?") {
                for (const AnimPack& p : anim_packs(lib, k))
                    std::cout << lib.actors[k].id << "  " << (p.depth ? "    " : "") << p.key << "  " << p.en << "  ("
                              << p.motions.size() << ")\n";
                continue;
            }
            std::vector<int> mots;
            std::string suffix;
            int tgt = k;
            if (!motion.empty()) {
                for (size_t m = 0; m < lib.motions.size(); m++) if (lib.motions[m].name == motion) mots.push_back((int)m);
                if (mots.empty()) { std::cerr << "no such motion: " << motion << "\n"; continue; }
                if (!motion_fits(lib, mots[0], k)) {          // not a common one: with the model it is made for
                    tgt = motion_model(lib, mots[0]);
                    if (tgt < 0) { std::cerr << motion << ": no model it is made for\n"; continue; }
                    std::cout << motion << " is not a motion of " << lib.actors[k].id << "'s build: with " << lib.actors[tgt].id << "\n";
                }
                suffix = "_" + motion;
                if (actor_is_dino(lib.actors[tgt])) {         // dinosaurs: no animation or all of it
                    mots = anim_pack_motions(lib, tgt, "all");
                    suffix.clear();
                    std::cout << lib.actors[tgt].id << ": a dinosaur goes with all its animation\n";
                }
            } else {
                const auto packs = anim_packs(lib, k);
                const std::string eff = find_pack(packs, anim) ? anim : (anim == "none" ? "none" : "all");
                mots = anim_pack_motions(lib, k, eff);
                if (eff == "none") suffix = "_mesh";
                else if (eff != "all") { suffix = "_" + eff; std::replace(suffix.begin(), suffix.end(), ':', '_'); }
                std::cout << lib.actors[k].id << ": pack " << eff << ", " << mots.size() << " motions\n";
            }
            nlib += ex.export_actor(lib, tgt, &mots, suffix);
        }
        for (int k : meshes) nlib += ex.export_mesh(lib, k);
        for (const DiscFile* f : scenes) nlib += ex.export_scene_motions(lib, f);
        if (want_lib) { ex.export_library(lib); nlib += (int)(lib.actors.size() + lib.meshes.size()); }
        for (auto& l : log.lines) std::cout << l << "\n";
        std::cout << "exported " << todo.size() << " files, " << nlib << " catalog models, errors " << log.errors << "\n";
    } else if (cmd == "pieces") {
        // pieces <image> [ROOM|all]: CREATE commands with their own place / turn (placed pieces) per room
        const std::string want = argc > 3 ? upper(argv[3]) : std::string("ALL");
        int rooms = 0, total = 0, placed = 0, in_mesh = 0, twice = 0;
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream || (want != "ALL" && f.stem != want)) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room || c.room_block < 0) continue;
            ScriptImage im;
            std::string err;
            if (!script_decompose(c.blocks[c.room_block].data, c.room, im, err)) { std::cout << f.stem << ": " << err << "\n"; continue; }
            const json p = room_pieces(c, script_to_text(im, f.stem));
            rooms++;
            std::map<std::pair<int, std::string>, int> where;
            for (auto& e : p) {
                total++;
                if (!e["placed"].get<bool>()) continue;
                placed++;
                if (e["gi"].get<int>() >= 0) in_mesh++;
                const std::string k = strfmt("%d,%d,%d", e["x"].get<int>(), e["y"].get<int>(), e["z"].get<int>());
                if (++where[{e["gi"].get<int>(), k}] == 1) {
                    int n = 0;
                    for (auto& w : where) if (w.first.first == e["gi"].get<int>()) n++;
                    if (n == 2) twice++;
                }
                if (want != "ALL")
                    std::cout << strfmt("%s @%04X sub %2d slot %2d grp %s gi %3d place %6d %6d %6d turn %5d %5d %5d anim %d\n", f.stem.c_str(),
                                        e["at"].get<int>(), e["sub"].get<int>(), e["slot"].get<int>(), e["group"].get<std::string>().c_str(),
                                        e["gi"].get<int>(), e["x"].get<int>(), e["y"].get<int>(), e["z"].get<int>(), e["rx"].get<int>(),
                                        e["ry"].get<int>(), e["rz"].get<int>(), e["anim"].get<int>());
            }
        }
        std::cout << strfmt("rooms %d, CREATE %d, with own place %d (%d in the room mesh), groups put at two or more places %d\n",
                            rooms, total, placed, in_mesh, twice);
    } else if (cmd == "bodyrule") {
        // 29.11.2026 (S91, ST504): bodyrule <image> <bake folder> [ROOM|all] - the room's body as the game draws it at the room's
        // zero (roombake.h room_body_out), of the disc's script and the bakes of <bake folder> (RoomBake\display): of the groups no
        // piece names, the ones the bake keeps (Always, Force) - drawn (the player set it up), hidden (he has not), a model the
        // game places itself (around the room's origin), under 3 polygons; the ones it does not keep and its Never ones apart.
        // The disc's script only: a mod's script.txt (its new pieces, the groups it names) is not read - the game reads it, so a
        // room the player's mod scripts may differ
        if (argc < 4) return usage();
        const fs::path bdir = u8path(argv[3]);
        const std::string want = argc > 4 ? upper(argv[4]) : std::string("ALL");
        int rooms = 0, nobake = 0;
        std::map<std::string, int> n, nr;   // category -> groups, rooms
        std::map<std::string, std::string> lst;   // category -> "ROOM GP(polygons)" (drawn, hidden)
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream || (want != "ALL" && f.stem != want)) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room || c.room_block < 0) continue;
            ScriptImage im;
            std::string err;
            if (!script_decompose(c.blocks[c.room_block].data, c.room, im, err)) { std::cout << f.stem << ": " << err << "\n"; continue; }
            const std::string text = script_to_text(im, f.stem);
            json all = room_pieces(c, text);
            const json items = room_items_json(c)["items"];
            for (auto& m : room_item_models(c, text, items)) all.push_back(m);
            json bake = json::object();
            std::error_code ec;
            const fs::path bf = bdir / (f.stem + ".json");
            if (!(fs::exists(bf, ec) && bake_read(bf, bake, err))) {
                bake = json::object();
                nobake++;
            }
            rooms++;
            const std::vector<BakeGroup> groups = bake_groups(c);
            const std::set<int> un = room_unnamed_groups(c, all);
            const std::map<uint32_t, int> out = room_body_out(c, groups, un, bake);
            std::set<uint32_t> keep, never;
            if (bake.contains("pieces") && bake["pieces"].is_array())
                for (const json& p : bake["pieces"]) {
                    uint32_t gp = 0;
                    if (!p.is_object() || !p.contains("gp") || !p["gp"].is_string() || !hex_parse(p["gp"].get<std::string>(), gp)) continue;
                    const std::string s = p.contains("show") && p["show"].is_string() ? p["show"].get<std::string>() : std::string();
                    if (s == "never") never.insert(gp & 0x1FFFFFu);
                    else if (s == "always" || s == "force") keep.insert(gp & 0x1FFFFFu);
                }
            std::set<std::string> here;
            for (int gi : un) {
                if (gi < 0 || gi >= (int)groups.size()) continue;
                const BakeGroup& g = groups[(size_t)gi];
                const uint32_t gp = g.gp & 0x1FFFFFu;
                const auto o = out.find(gp);
                const char* cat = never.count(gp) ? "never" : !keep.count(gp) ? "not kept"
                                : o == out.end() ? "drawn" : o->second == 1 ? "hidden" : g.nt + g.nq < 3 ? "small" : "origin";
                n[cat]++;
                if (here.insert(cat).second) nr[cat]++;
                if (!strcmp(cat, "drawn") || !strcmp(cat, "hidden")) lst[cat] += strfmt(" %s:%06X(%d)", f.stem.c_str(), gp, g.nt + g.nq);
                if (want != "ALL") std::cout << strfmt("%s %06X %4d polygons: %s\n", f.stem.c_str(), gp, g.nt + g.nq, cat);
            }
            if (here.count("drawn") || here.count("hidden") || here.count("origin")) nr["body"]++;
            if (here.count("drawn") || here.count("hidden")) nr["others"]++;
        }
        auto c_of = [&](const char* k) { return n.count(k) ? n[k] : 0; };
        auto r_of = [&](const char* k) { return nr.count(k) ? nr[k] : 0; };
        std::cout << strfmt("rooms %d (no bake %d); the room's body (kept by the bake, 3 polygons or more): %d groups in %d rooms - around the "
                            "origin %d in %d rooms, others %d in %d rooms: drawn %d, hidden %d; under 3 polygons %d; not kept %d in %d rooms; Never %d\n",
                            rooms, nobake, c_of("drawn") + c_of("hidden") + c_of("origin"), r_of("body"), c_of("origin"), r_of("origin"),
                            c_of("drawn") + c_of("hidden"), r_of("others"), c_of("drawn"), c_of("hidden"), c_of("small"), c_of("not kept"),
                            r_of("not kept"), c_of("never"));
        for (const char* k : {"drawn", "hidden"})
            if (lst.count(k)) std::cout << k << ":" << lst[k] << "\n";
    } else if (cmd == "roomsig") {
        // 06.11.2026 (ROOM_DISPLAY_PLAN.md 4): roomsig <image> <ST10D> [export.json] - the groups of a room as the bake keys them
        // (gp, sig, triangles, quads); with the game's export - its signatures checked against this disc
        if (argc < 4) return usage();
        const std::string want = upper(argv[3]);
        const DiscFile* df = nullptr;
        for (auto& f : d.files) if (f.cat == "rooms" && !f.stream && f.stem == want) df = &f;
        FileContent c;
        if (!df || !analyze(d, *df, c) || !c.is_room) { std::cout << want << ": not a room of this disc\n"; return 1; }
        const std::vector<BakeGroup> g = bake_groups(c);
        RoomExport ex;
        const bool have_ex = argc > 4 && read_export(u8path(argv[4]), ex);
        if (argc > 4 && !have_ex) std::cout << "export: " << ex.err << "\n";
        int bad = 0, missing = 0;
        for (const BakeGroup& x : g) {
            std::string note;
            if (have_ex) {
                const json eg = ex.j.contains("groups") && ex.j["groups"].is_object() ? ex.j["groups"].value(hex_up(x.gp, 6), json()) : json();
                uint32_t s = 0;
                if (!eg.is_object()) { note = "  (not in the export)"; missing++; }
                else if (!hex_parse(eg.value("sig", std::string()), s) || s != x.sig) { note = "  SIGNATURE DIFFERS: " + eg.value("sig", std::string()); bad++; }
            }
            std::cout << strfmt("%s  sig %08X  tris %4d  quads %4d%s\n", hex_up(x.gp, 6).c_str(), x.sig, x.nt, x.nq, note.c_str());
        }
        std::cout << strfmt("%s: %d groups", want.c_str(), (int)g.size());
        if (have_ex)
            std::cout << strfmt("; export %s (fnv %s): %d decisions, %d rules, signatures differ %d, not in it %d", ex.made.c_str(),
                                ex.fnv.c_str(), (int)ex.dec.size(), (int)ex.rules.size(), bad, missing);
        std::cout << "\n";
        return bad ? 2 : 0;
    } else if (cmd == "piececopies") {
        // 05.12.2026 (S104): piececopies <image> <ROOM> <the room's mods folder> - the copies of placed pieces the build makes of a
        // copy of the folder's .json / .txt (as the Studio's Save, piece_copies_of): each one's place, counts and sig on the bytes
        // built (the room block of the DAT made, as the game reads it) and against the Studio's copy of the same polygons; marks
        // on them through the bake and back (bake_copies_out, bake_copies_in, bake_doc_of_file), held ones (a copy not built, one
        // in the memory for mods) and a copy moved (its old group gone); the Studio's look-up of them in a room block
        // (copies_in_block: at its place, moved, not there). Nothing written but a temp folder, removed
        if (argc < 5) return usage();
        const std::string want = upper(argv[3]);
        const DiscFile* df = nullptr;
        for (auto& f : d.files) if (f.cat == "rooms" && !f.stream && f.stem == want) df = &f;
        if (!df) { std::cout << want << ": not a room of this disc\n"; return 1; }
        std::error_code ec;
        const fs::path tmp = fs::temp_directory_path(ec) / "dcme_piececopies", pd = tmp / u8path(want), dat = tmp / u8path(want + ".DAT");
        fs::remove_all(tmp, ec);
        fs::create_directories(pd, ec);
        for (const fs::directory_entry& e : fs::directory_iterator(u8path(argv[4]), ec)) {
            const std::string x = path_u8(e.path().extension());
            if (e.is_regular_file(ec) && (x == ".json" || x == ".txt"))
                fs::copy_file(e.path(), pd / e.path().filename(), fs::copy_options::overwrite_existing, ec);
        }
        ConvertReport rep;
        const bool built = convert_room(d, *df, pd, dat, rep);
        Bytes raw;
        const bool have_dat = built && read_file(dat, raw);
        fs::remove_all(tmp, ec);
        if (!built) {
            for (auto& l : rep.lines) std::cout << l << "\n";
            std::cout << want << ": the room does not build\n";
            return 1;
        }
        int bad = 0;
        auto fail = [&](const std::string& s) { std::cout << "FAIL: " << s << "\n"; bad++; };
        const auto rp = rep.pieces.find(want);
        if (rp == rep.pieces.end()) fail("the report has no entry of the room's copies");
        const std::map<std::string, PieceCopyPut> put = rp != rep.pieces.end() ? rp->second : std::map<std::string, PieceCopyPut>();
        FileContent bc;
        const bool have_blk = have_dat && analyze_raw(d, *df, raw, bc) && bc.is_room && bc.room_block >= 0 &&
                              bc.room_block < (int)bc.blocks.size();
        if (!have_blk) fail("the DAT built does not read as a room");
        int in_room = 0, bytes_ok = 0, same = 0;
        for (const auto& kv : put) {
            const PieceCopyPut& pc = kv.second;
            const uint32_t key = piece_copy_gp(upper(kv.first));
            std::cout << strfmt("%s\n  at %08X (%s), tris %u, quads %u, sig %08X, key %s\n", kv.first.c_str(), pc.addr,
                                pc.in_room ? "the room block" : "the memory for mods", (unsigned)pc.nt, (unsigned)pc.nq, pc.sig,
                                hex_up(key, 6).c_str());
            if (!piece_copy_key(key)) fail("its key is not a copy's");
            in_room += pc.in_room ? 1 : 0;
            if (pc.in_room && have_blk) {   // the game's read of the group there (pt_renderer.c bk_check)
                const Bytes& b = bc.blocks[bc.room_block].data;
                const uint32_t base = bc.blocks[bc.room_block].dest, o = pc.addr - base;
                const uint32_t len = 12u + pc.nt * 40u + pc.nq * 52u;
                if (pc.addr < base || (size_t)o + len > b.size()) fail("the group is not inside the room block built");
                else if (le32(&b[o]) != pc.addr + 12 || le32(&b[o + 4]) != pc.addr + 12 + pc.nt * 40u || le16(&b[o + 8]) != pc.nt ||
                         le16(&b[o + 10]) != pc.nq)
                    fail(strfmt("its header in the block built: %08X %08X %u %u", le32(&b[o]), le32(&b[o + 4]), (unsigned)le16(&b[o + 8]),
                                (unsigned)le16(&b[o + 10])));
                else if (bake_sig(b, o + 12, pc.nt, o + 12 + pc.nt * 40u, pc.nq) != pc.sig) fail("its sig on the bytes built differs");
                else if ((pc.addr & 0x1FFFFFu) + 12u >= 0x200000u) fail("past the game's 2 MB");
                else bytes_ok++;
            }
            // the Studio's copy of the same polygons (ui_edit.cpp fk_prepare: piece_from_build; a whole group - the disc's)
            PieceFrom pf;
            if (!piece_from_parse(kv.first, pf)) { fail("its from text does not parse"); continue; }
            const DiscFile* sf = d.find(pf.room + ".DAT");
            FileContent sc;
            if (!sf || !analyze(d, *sf, sc)) { fail("cannot read " + pf.room); continue; }
            uint32_t nt = 0, nq = 0, sig = 0;
            if (pf.polys) {
                Bytes grp;
                std::vector<MTri> tris;
                std::string why;
                if (!piece_from_build(sc, pf, &grp, &tris, nullptr, &why) || grp.size() < 12) { fail("piece_from_build: " + why); continue; }
                nt = le16(&grp[8]);
                nq = le16(&grp[10]);
                sig = bake_sig(grp, 12, nt, 12 + nt * 40u, nq);
            } else if (!pf.groups.empty()) {
                for (const BakeGroup& g : bake_groups(sc))
                    if (g.gp == (pf.groups.front().first & 0x1FFFFFu)) { nt = (uint32_t)g.nt; nq = (uint32_t)g.nq; sig = g.sig; }
            }
            if (nt != pc.nt || nq != pc.nq || sig != pc.sig) fail(strfmt("the Studio's copy: tris %u, quads %u, sig %08X", nt, nq, sig));
            else same++;
        }
        // marks on them through the bake: Two-sided on each copy's first polygon and a "two" of In camera on it; one more copy
        // the build did not make (held)
        std::map<uint32_t, CopyOut> co;
        json file = {{"marks", json::array()}, {"orig_cut", json::array({{{"shot", 0}, {"two", json::array()}}})}, {"groups", json::object()}};
        std::set<uint32_t> keys;
        auto add = [&](uint32_t key, char tq) {
            const PolyKey k{key, tq, 0};
            json m = poly_json(k);
            m["mark"] = "two_sided";
            file["marks"].push_back(m);
            file["orig_cut"][0]["two"].push_back(poly_json(k));
            keys.insert(key);
        };
        for (const auto& kv : put) {
            const uint32_t key = piece_copy_gp(upper(kv.first));
            CopyOut& c = co[key];
            c.from = upper(kv.first);
            c.gp = kv.second.in_room ? kv.second.addr & 0x1FFFFFu : 0;
            c.sig = kv.second.sig;
            add(key, kv.second.nt ? 't' : 'q');
        }
        add(piece_copy_gp("ST999 80100000"), 't');
        if (bake_copy_keys(file) != keys) fail("bake_copy_keys is not the keys put");
        json out = file;
        const int held = bake_copies_out(out, co);
        int want_held = 2;   // the one not made: its mark and its "two"
        for (auto& kv : co) want_held += kv.second.gp ? 0 : 2;
        if (held != want_held) fail(strfmt("held %d, not %d", held, want_held));
        for (auto& kv : co) {
            if (!kv.second.gp) continue;
            const std::string g6 = hex_up(kv.second.gp, 6);
            if (!out["groups"].contains(g6) || out["groups"][g6].value("sig", std::string()) != hex_up(kv.second.sig, 8))
                fail("groups " + g6 + " has not its sig");
            if (!out.contains("piece_copies") || out["piece_copies"].value(g6, std::string()) != kv.second.from)
                fail("piece_copies " + g6 + " is not its from text");
        }
        for (const json& m : out["marks"]) {   // as the game reads them: each one's gp a group of "groups"
            PolyKey k;
            if (!poly_from(m, k) || piece_copy_key(k.gp) || !out["groups"].contains(hex_up(k.gp, 6))) fail("a mark of no group: " + m.dump());
        }
        auto as_set = [](const json& a) {
            std::multiset<std::string> s;
            if (a.is_array())
                for (const json& e : a) s.insert(e.dump());
            return s;
        };
        json back = out;
        bake_copies_in(back);
        if (as_set(back["marks"]) != as_set(file["marks"])) fail("the marks back differ");
        if (as_set(back["orig_cut"][0]["two"]) != as_set(file["orig_cut"][0]["two"])) fail("the In camera entries back differ");
        if (back.contains("piece_copies") || back.contains("piece_copies_held")) fail("piece_copies stay after bake_copies_in");
        for (auto& kv : co)
            if (kv.second.gp && back["groups"].contains(hex_up(kv.second.gp, 6))) fail("a copy's group stays after bake_copies_in");
        const json doc = bake_doc_of_file(out);
        if (as_set(doc["marks"]) != as_set(file["marks"])) fail("the doc read of the file has other marks than the ones put");
        for (auto& kv : co) {   // a copy the build put elsewhere: its old group goes, the new one is there
            if (!kv.second.gp) continue;
            std::map<uint32_t, CopyOut> co2 = co;
            co2[kv.first].gp = kv.second.gp + 0x100;
            json moved = out;
            bake_copies_in(moved);
            bake_copies_out(moved, co2);
            if (moved["groups"].contains(hex_up(kv.second.gp, 6))) fail("the old group stays after its copy moved");
            if (!moved["groups"].contains(hex_up(kv.second.gp + 0x100, 6))) fail("no new group after its copy moved");
            std::map<uint32_t, CopyOut> co3 = co;   // the same one put into the memory for mods: its marks held
            co3[kv.first].gp = 0;
            json mem = file;
            if (bake_copies_out(mem, co3) != held + 2) fail("a copy in the memory for mods: its marks not held");
            break;
        }
        // 05.12.2026 (S104, review): copies_in_block - the Studio's look-up of the copies in the room the game reads (piece_copies_of):
        // on the block built each one at its place; on the block 16 bytes on (as a build that puts more before them) each at its
        // place + 16; on the block cut before them none there (unbuilt), the ones in the memory for mods as they were
        bool look = false;
        if (have_blk && in_room) {
            const Bytes& b = bc.blocks[bc.room_block].data;
            const uint32_t base = bc.blocks[bc.room_block].dest;
            std::map<std::string, PieceCopyPut> p1 = put;
            const int m1 = copies_in_block(b, base, p1);
            for (const auto& kv : put) {
                const PieceCopyPut& c = p1[kv.first];
                if (m1 || c.addr != kv.second.addr || c.in_room != kv.second.in_room || c.unbuilt) fail("copies_in_block on the block built: " + kv.first);
            }
            Bytes b2(16, 0);
            b2.insert(b2.end(), b.begin(), b.end());
            uint32_t first = 0xFFFFFFFFu;
            for (const auto& kv : put)
                if (kv.second.in_room) {
                    const uint32_t o = kv.second.addr - base + 16;
                    put32(&b2[o], le32(&b2[o]) + 16);
                    put32(&b2[o + 4], le32(&b2[o + 4]) + 16);
                    first = std::min(first, kv.second.addr - base);
                }
            std::map<std::string, PieceCopyPut> p2 = put;
            const int m2 = copies_in_block(b2, base, p2);
            if (m2 != in_room) fail(strfmt("copies_in_block on the block moved: %d moved, not %d", m2, in_room));
            for (const auto& kv : put) {
                const PieceCopyPut& c = p2[kv.first];
                if (kv.second.in_room ? (c.addr != kv.second.addr + 16 || !c.in_room || c.unbuilt) : (c.in_room || c.unbuilt))
                    fail(strfmt("copies_in_block on the block moved: %s at %08X", kv.first.c_str(), c.addr));
            }
            const Bytes b3(b.begin(), b.begin() + first);
            std::map<std::string, PieceCopyPut> p3 = put;
            if (copies_in_block(b3, base, p3)) fail("copies_in_block on the block cut: a copy found");
            for (const auto& kv : put) {
                const PieceCopyPut& c = p3[kv.first];
                if (c.in_room || c.unbuilt != kv.second.in_room) fail("copies_in_block on the block cut: " + kv.first);
            }
            look = true;
        }
        // the room the game reads (a 5th argument: its DAT, the package's): the copies as the Studio's Save finds them there
        std::string game_line;
        if (argc > 5) {
            Bytes graw;
            FileContent gc;
            std::map<std::string, PieceCopyPut> pg = put;
            if (!read_file(u8path(argv[5]), graw) || !analyze_raw(d, *df, graw, gc) || !gc.is_room || gc.room_block < 0 ||
                gc.room_block >= (int)gc.blocks.size())
                fail("the DAT the game reads does not read as a room");
            else {
                const int mv = copies_in_block(gc.blocks[gc.room_block].data, gc.blocks[gc.room_block].dest, pg);
                int there = 0, unb = 0;
                for (const auto& kv : pg) {
                    const PieceCopyPut& a = put.at(kv.first);
                    there += kv.second.in_room ? 1 : 0;
                    unb += kv.second.unbuilt ? 1 : 0;
                    const std::string where = kv.second.in_room ? (kv.second.addr == a.addr ? std::string("at its place")
                                                                                            : strfmt("at %08X (moved)", kv.second.addr))
                                              : kv.second.unbuilt ? std::string("not there (held: Convert all builds it)")
                                                                  : std::string("the memory for mods");
                    std::cout << "  in the room the game reads: " << kv.first << " - " << where << "\n";
                }
                game_line = strfmt("; in the room the game reads %d of %d (moved %d, not there %d)", there, (int)pg.size(), mv, unb);
            }
        }
        std::cout << strfmt("%s: %d copies (%d in the room block), the bytes built right %d, the Studio's copy the same %d; the look-up "
                            "in a room block %s; marks through the bake %s%s\n",
                            want.c_str(), (int)put.size(), in_room, bytes_ok, same, look ? "checked" : "not needed", bad ? "FAILED" : "right",
                            game_line.c_str());
        return bad ? 2 : 0;
    } else if (cmd == "convert") {
        if (argc < 4) return usage();
        ConvertReport rep;
        convert_all(d, u8path(argv[3]), rep);
        for (auto& l : rep.lines) std::cout << l << "\n";
        std::cout << "built " << rep.built << ", unchanged " << rep.unchanged << ", errors " << rep.errors << "\n";
        return rep.errors ? 1 : 0;
    } else if (cmd == "merge") {   // 08.11.2026 (review item 24): mods\_merged - the rooms two or more packages change, by records
        if (argc < 4) return usage();
        const std::string how = argc > 4 ? std::string(argv[4]) : std::string();
        const fs::path mods = u8path(argv[3]);
        if (how == "drop") {
            std::string e;
            const bool ok = merge_drop(mods, e);
            std::cout << (ok ? std::string("the merged package is away") : e) << "\n";
            return ok ? 0 : 1;
        }
        MergePlan plan = merge_plan(d, mods);
        ConvertReport rep;
        if (how != "plan") merge_build(d, mods, plan, rep);
        for (auto& l : rep.lines) std::cout << l << "\n";
        for (auto& r : plan.rooms) {
            std::cout << r.stem << ": " << (!r.why_not.empty() ? "not merged - " + r.why_not : r.fresh ? std::string("merged") : std::string("to merge"))
                      << "\n";
            for (auto& l : r.layers) {
                std::cout << "  " << (l.name.empty() ? l.dir : l.name) << " (" << (l.dir.empty() ? std::string("mods") : l.dir) << ")"
                          << (l.edits ? "" : ", no edits") << "\n";
                for (auto& kv : l.changed) {
                    std::cout << "    " << kv.first << ":";
                    for (size_t i = 0; i < kv.second.size() && i < 12; i++) std::cout << " " << kv.second[i];
                    if (kv.second.size() > 12) std::cout << " ... (" << kv.second.size() << ")";
                    std::cout << "\n";
                }
            }
            for (auto& c : r.clashes) std::cout << "  clash: " << c << "\n";
        }
        std::cout << strfmt("rooms of two or more layers %d, merge %d, to build %d; package %s%s; built %d, unchanged %d, errors %d\n",
                            (int)plan.rooms.size(), plan.mergeable(), plan.stale(), plan.pack ? "there" : "none",
                            plan.pack ? (plan.pack_on ? " (on)" : " (off)") : "", rep.built, rep.unchanged, rep.errors);
        return rep.errors ? 1 : 0;
    } else if (cmd == "check") {
        // 31.10.2026: the mod check (modcheck.h); source - given, or the source folder next to mods (a package: two levels up)
        if (argc < 4) return usage();
        const fs::path dir = u8path(argv[3]);
        fs::path src = argc > 4 ? u8path(argv[4]) : fs::path();
        std::error_code ec;
        for (fs::path up = dir.parent_path(); src.empty() && !up.empty() && up != up.parent_path(); up = up.parent_path()) {
            if (fs::is_directory(up / "source", ec)) src = up / "source";
            if (fs::exists(up / "mods", ec) || up == dir.parent_path().parent_path()) break;
        }
        Library lib;
        lib.build(d);
        CheckReport rep;
        mod_check(d, lib, dir, src, rep);
        for (auto& l : rep.lines(1000)) std::cout << l << "\n";
        std::cout << strfmt("source %s, seconds %.1f\n", src.empty() ? "-" : path_u8(src).c_str(),
                            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        return rep.errors ? 1 : 0;
    } else if (cmd == "hdimport") {
        // 31.10.2026: an HD texture pack into the mods folder (hd_import.h); xxh3 of nothing - XXH3 0.8 must give 2D06800538D394C2
        if (argc < 5) return usage();
        std::cout << strfmt("xxh3 self-check: %016llX\n", (unsigned long long)hd_xxh3("", 0));
        std::cout << "xxh128 self-check: " << hd_xxh128("", 0) << "\n";   // XXH3-128 of nothing: 99AA06D3014798D86001C324468D497F
        Library lib;
        lib.build(d);
        HdReport rep;
        hd_import(d, lib, u8path(argv[3]), u8path(argv[4]), argc > 5 && std::string(argv[5]) == "replace", rep);
        for (auto& l : rep.lines) std::cout << l << "\n";
        for (auto& l : rep.done) std::cout << "  " << l << "\n";
        std::cout << strfmt("seconds %.1f\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        return rep.errors ? 1 : 0;
    } else if (cmd == "hdtiles") {
        if (argc < 5) return usage();
        const DiscFile* f = d.find(upper(argv[3]) + ".DAT");
        if (!f) { std::cerr << "no file " << argv[3] << "\n"; return 1; }
        if (!write_text(u8path(argv[4]), hd_file_json(d, *f))) { std::cerr << "cannot write " << argv[4] << "\n"; return 1; }
        return 0;
    } else if (cmd == "textsout" || cmd == "textsin") {
        // 31.10.2026: All texts without the window (texts_csv.h): textsout - every text with the texts.json of the folder into a
        // CSV table; textsin - the table into texts.json files of the folder (1: rows not taken)
        if (argc < 5) return usage();
        const fs::path work = u8path(argv[3]);
        std::vector<TextRow> rows;
        texts_collect_rooms(d, rows);
        texts_collect_program(rows);
        std::vector<std::string> broken;
        texts_read_mods(work, rows, &broken);
        for (auto& b : broken) std::cout << "does not read as JSON: " << b << "\n";
        int changed = 0;
        for (auto& r : rows) changed += r.text != r.game;
        std::cout << "texts " << rows.size() << ", unlike the game in the folder " << changed << "\n";
        if (cmd == "textsout") {
            if (!write_text(u8path(argv[4]), texts_to_csv(rows))) { std::cerr << "cannot write " << argv[4] << "\n"; return 1; }
            std::cout << "table: " << argv[4] << "\n";
        } else {
            Bytes b;
            if (!read_file(u8path(argv[4]), b)) { std::cerr << "cannot read " << argv[4] << "\n"; return 1; }
            TextsImport rep;
            std::string e;
            if (!texts_from_csv(std::string(b.begin(), b.end()), rows, rep, e)) { std::cerr << "table: " << e << "\n"; return 1; }
            for (auto& n : rep.notes) std::cout << n << "\n";
            std::cout << strfmt("changed %d, same %d, empty %d, not taken %d, unknown %d\n", rep.changed, rep.same, rep.empty, rep.bad, rep.unknown);
            std::vector<std::string> lines;
            if (!texts_write_mods(work, rows, lines, e)) { std::cerr << e << "\n"; return 1; }
            for (auto& l : lines) std::cout << l << "\n";
            if (rep.bad || rep.unknown) return 1;
        }
    } else if (cmd == "scripttest") {
        // scripttest <образ> [ИМЯ]: скрипт каждой комнаты — разобрать и собрать (как есть, через script.txt) — байт в байт;
        // вставка и удаление команды — переходы и ссылки на новых местах
        int ok = 0, bad = 0, rooms = 0, atoms = 0, syms = 0;
        // 01.11.2026: the format line - none in an old text (0), a newer one told; a byte order mark and blank lines skipped
        if (script_text_format("@0000 01\n; format: dc-script-text-1\n") != 0 ||
            script_text_format("\xEF\xBB\xBF\r\n; x\r\n;  format: dc-script-text-7\r\n@0000 01\n") != 7) {
            bad++;
            std::cout << "script_text_format: wrong\n";
        }
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream) continue;
            if (argc > 3 && upper(argv[3]) != f.stem) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room || !c.room.script_size) continue;
            rooms++;
            const Bytes& blk = c.blocks[c.room_block].data;
            ScriptImage im;
            std::string e;
            if (!script_decompose(blk, c.room, im, e)) { bad++; std::cout << f.stem << ": " << e << "\n"; continue; }
            atoms += (int)im.atoms.size();
            for (auto& a : im.atoms) syms += (int)a.syms.size();
            Bytes sec;
            const Bytes orig(blk.begin() + c.room.script_off, blk.begin() + c.room.script_off + c.room.script_size);
            if (!script_assemble(im, im.atoms, sec, e) || sec != orig) {
                bad++;
                size_t k = 0;
                while (k < sec.size() && k < orig.size() && sec[k] == orig[k]) k++;
                std::cout << f.stem << ": as-is rebuild differs at +" << strfmt("%X", (unsigned)k) << " " << e << "\n";
                continue;
            }
            std::vector<ScriptAtom> back;
            const std::string txt = script_to_text(im, f.stem);
            if (script_text_format(txt) != kScriptTextFormat) { bad++; std::cout << f.stem << ": script.txt has no format line\n"; continue; }
            if (!script_from_text(im, txt, back, e) || !script_assemble(im, back, sec, e) || sec != orig) {
                bad++;
                std::cout << f.stem << ": script.txt round trip differs: " << e << "\n";
                if (argc > 3) write_text(u8path(f.stem + "_script.txt"), txt);
                continue;
            }
            // сдвиг: пустая команда после каждой 3-й — каждая ссылка в новой секции должна вести в тот же атом, что и прежде
            {
                std::vector<ScriptAtom> sh;
                int n = 0;
                for (auto& a : im.atoms) {
                    sh.push_back(a);
                    if (a.kind == ScriptAtom::OP && ++n % 3 == 0) {
                        ScriptAtom nop;
                        nop.kind = ScriptAtom::OP;
                        nop.b = {0x0D, 0, 0, 0};
                        sh.push_back(nop);
                    }
                }
                Bytes s2;
                if (!script_assemble(im, sh, s2, e)) { bad++; std::cout << f.stem << ": shift: " << e << "\n"; continue; }
                std::map<uint32_t, int64_t> back_of;   // новое начало атома → старое смещение
                uint32_t pos = 0;
                for (auto& a : sh) { back_of[pos] = a.old; pos += (uint32_t)a.b.size(); }
                int wrong = 0;
                pos = 0;
                for (auto& a : sh) {
                    for (auto& s : a.syms) {
                        uint32_t t = 0;
                        if (s.type == 2) t = le32(&s2[pos + s.at]);
                        else t = s.type == 0 ? pos + (int16_t)le16(&s2[pos + s.at]) : pos - (int16_t)le16(&s2[pos + s.at]);
                        // цель — начало атома с тем же прежним смещением (или внутри атома, куда указывала прежде)
                        auto it = back_of.upper_bound(t);
                        if (it == back_of.begin()) { wrong++; continue; }
                        --it;
                        const int64_t old_at = it->second;
                        const int ci = im.containing(s.target);
                        if (old_at < 0 || ci < 0 || im.atoms[ci].old != old_at || (int64_t)(t - it->first) != (int64_t)s.target - old_at) wrong++;
                    }
                    pos += (uint32_t)a.b.size();
                }
                if (wrong) { bad++; std::cout << f.stem << ": shift: " << wrong << " references lead elsewhere\n"; continue; }
            }
            // 10.10.2026: new commands with labels, a new subroutine and a new text: atoms -> script.txt -> atoms give the same
            // section; the new directory entry, the jump and the text reference land on the new atoms
            {
                std::vector<ScriptAtom> nw = im.atoms;
                int nid = script_next_nid(nw);
                ScriptAtom w, r, br, t, tx;
                w.kind = r.kind = br.kind = tx.kind = ScriptAtom::OP;
                w.nid = nid++;
                w.b = {0x02, 0, 1, 0};
                r.nid = nid++;
                r.b = {0x04, 0, 0, 0};
                br.nid = nid++;
                br.b = {0x0E, 0, 0, 0};
                br.syms.push_back({2, 0, 0, r.nid});
                t.kind = ScriptAtom::STRING;
                t.nid = nid++;
                std::vector<uint16_t> codes;
                if (!encode_text("Studio \"test\"\nline 2", codes, e) || !script_set_text(t, codes, e)) { bad++; std::cout << f.stem << ": new text: " << e << "\n"; continue; }
                tx.nid = nid++;
                tx.b = {0x21, 0, 0, 0, 0, 0, 0, 0};
                tx.syms.push_back({4, 2, 0, t.nid});
                for (auto* a : {&w, &tx, &br, &t, &r}) nw.push_back(*a);
                const int ksub = (int)nw[0].b.size() / 4;
                nw[0].syms.push_back({(int)nw[0].b.size(), 2, 0, w.nid});
                nw[0].b.insert(nw[0].b.end(), 4, 0);
                Bytes s1, s2;
                std::vector<ScriptAtom> back2;
                const std::string t2 = script_atoms_text(im, nw, f.stem);
                if (!script_assemble(im, nw, s1, e) || !script_from_text(im, t2, back2, e) || !script_assemble(im, back2, s2, e) || s1 != s2) {
                    bad++;
                    std::cout << f.stem << ": new commands round trip: " << (e.empty() ? std::string("sections differ") : e) << "\n";
                    if (argc > 3) write_text(u8path(f.stem + "_new_script.txt"), t2);
                    continue;
                }
                uint32_t pos = 0, pw = 0, pr = 0, pbr = 0, pt = 0, ptx = 0;
                for (auto& a : nw) {
                    if (a.nid == w.nid) pw = pos;
                    if (a.nid == r.nid) pr = pos;
                    if (a.nid == br.nid) pbr = pos;
                    if (a.nid == t.nid) pt = pos;
                    if (a.nid == tx.nid) ptx = pos;
                    pos += (uint32_t)a.b.size();
                }
                const bool good = le32(&s1[ksub * 4]) == pw && pbr + (int16_t)le16(&s1[pbr + 2]) == pr && le32(&s1[ptx + 4]) == pt &&
                                  le32(&s1[0]) == im.dir[0] + 4;
                if (!good) { bad++; std::cout << f.stem << ": new commands: a reference leads elsewhere\n"; continue; }
            }
            ok++;
        }
        std::cout << strfmt("rooms %d: byte-exact %d, failed %d; atoms %d, references %d\n", rooms, ok, bad, atoms, syms);
        if (bad) return 1;
    } else if (cmd == "scenariodump") {
        // 10.10.2026: scenariodump <image> <NAME> <out.txt>: the scenario of a room as the studio shows it (events, lines)
        if (argc < 5) return usage();
        const DiscFile* f = d.find(upper(argv[3]) + ".DAT");
        FileContent c;
        if (!f || !analyze(d, *f, c) || !c.is_room) { std::cerr << "not a room\n"; return 1; }
        ScriptImage im;
        std::string e;
        if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) { std::cerr << e << "\n"; return 1; }
        Scenario s = scn_parse(im, im.atoms);
        ScnRoomNames rn;
        scn_room_names(im.atoms, rn);
        ScnCtx nm;
        scn_ctx_bind(nm, rn);
        nm.sub = [](int k) { return strfmt("sub %d", k); };
        nm.text = [&](const ScriptSym& sy) { return script_text_quote(im.atoms, sy, 60); };
        std::ostringstream o;
        int known = 0, all = 0;
        std::function<void(const std::vector<ScnNode>&, int)> pr = [&](const std::vector<ScnNode>& ns, int ind) {
            for (auto& n : ns) {
                if (n.k == ScnNode::DATA) continue;
                const std::string pad(ind * 3, ' ');
                if (n.k == ScnNode::IF) {
                    std::vector<const ScriptAtom*> ca;
                    for (int k : n.cond) ca.push_back(&im.atoms[k]);
                    o << pad << scn_if_phrase(ca, im.atoms[n.atom], nm) << "\n";
                    if (!n.cond.empty()) nm.last_test = im.atoms[n.cond.back()].b[0];
                    pr(n.a, ind + 1);
                    if (n.atom2 >= 0) { o << pad << "Else\n"; pr(n.b, ind + 1); }
                    continue;
                }
                if (n.k == ScnNode::LOOP) {
                    o << pad << strfmt("Repeat %d times", (int)le16(&im.atoms[n.atom].b[4])) << "\n";
                    pr(n.a, ind + 1);
                    continue;
                }
                const ScriptAtom& a = im.atoms[n.atom];
                all++;
                // jumps outside IF / LOOP read the last test; they are part of the flow, not unknown commands
                const bool jmp = a.kind == ScriptAtom::OP && !a.b.empty() &&
                                 (a.b[0] == 0x09 || a.b[0] == 0x0A || a.b[0] == 0x0B || a.b[0] == 0x0C || a.b[0] == 0x0E || a.b[0] == 0x17);
                if (scn_op(a) || jmp) known++;
                o << pad << (scn_op(a) || jmp ? "" : "? ") << (jmp ? scn_jump_phrase(a, nm) : scn_line_phrase(a, nm)) << "\n";
                if (a.b.size() >= 4 && a.b[0] == 0x22) { nm.sel_cat = a.b[1]; nm.sel_num = a.b[2]; }
                if (a.kind == ScriptAtom::OP && !a.b.empty() && scn_is_cond_op(a.b[0])) nm.last_test = a.b[0];
            }
        };
        for (auto& g : s.regions) {
            if (g.subs.empty()) continue;
            o << "\n== sub";
            for (int k : g.subs) o << " " << k;
            o << "\n";
            nm.sel_cat = nm.sel_num = 0;
            pr(g.nodes, 1);
        }
        write_text(u8path(argv[4]), o.str());
        std::cout << f->stem << strfmt(": commands %d, named %d (%.0f%%)\n", all, known, all ? 100.0 * known / all : 0.0);
    } else if (cmd == "scenarioadd") {
        // 10.10.2026: scenarioadd <image> <NAME> <sub> "<text>" <out script.txt>: a message (game paused, waits for the
        // player) before the last End of a subroutine, as the studio's Add > Messages > Message does - for checks in the game
        if (argc < 7) return usage();
        const DiscFile* f = d.find(upper(argv[3]) + ".DAT");
        FileContent c;
        if (!f || !analyze(d, *f, c) || !c.is_room) { std::cerr << "not a room\n"; return 1; }
        ScriptImage im;
        std::string e;
        if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) { std::cerr << e << "\n"; return 1; }
        std::vector<ScriptAtom> at = im.atoms;
        Scenario s = scn_parse(im, at);
        const int sub = atoi(argv[4]);
        int reg = -1;
        for (int r = 0; r < (int)s.regions.size(); r++)
            for (int k : s.regions[r].subs) if (k == sub) reg = r;
        if (reg < 0) { std::cerr << "no such subroutine\n"; return 1; }
        auto add = [&](ScriptAtom a) { a.nid = script_next_nid(at); at.push_back(a); return (int)at.size() - 1; };
        ScriptAtom st;
        st.kind = ScriptAtom::STRING;
        std::vector<uint16_t> codes;
        std::string msg = argv[5];
        for (size_t k; (k = msg.find("\\n")) != std::string::npos;) msg.replace(k, 2, "\n");   // \n typed in a shell = a new line
        if (!encode_text(msg, codes, e) || !script_set_text(st, codes, e)) { std::cerr << e << "\n"; return 1; }
        const int si = add(st);
        ScriptAtom tx = scn_new_atom(0x21);
        put16(&tx.b[2], 0xFFFF);
        ScriptSym ts;
        ts.at = 4;
        ts.type = 2;
        ts.tnew = at[si].nid;
        tx.syms.push_back(ts);
        ScnNode tn, wn, dn;
        tn.atom = add(tx);
        wn.atom = add(scn_new_atom(0x12));
        std::vector<ScnNode>* list = nullptr;
        int pos = 0;
        scn_insert_point(s.regions[reg], at, std::string(), list, pos);
        list->insert(list->begin() + pos, wn);
        list->insert(list->begin() + pos, tn);
        dn.k = ScnNode::DATA;
        dn.atom = si;
        s.regions.back().nodes.push_back(dn);
        Bytes sec;
        if (!scn_flatten(s, at, e) || !script_assemble(im, at, sec, e)) { std::cerr << e << "\n"; return 1; }
        write_text(u8path(argv[6]), script_atoms_text(im, at, f->stem));
        std::cout << f->stem << strfmt(": message added to sub %d, script %u -> %u bytes\n", sub, c.room.script_size, (unsigned)sec.size());
    } else if (cmd == "scenarioscene") {
        // 14.10.2026: scenarioscene <image> <NAME> <sub> <in|leap> <out script.txt> [wait] [x,y,z,turn] [land x,y,z]: an enemy
        // comes in as in the game (scn_scenes.h) - a new event started from subroutine <sub>, as the studio's Add does;
        // checks that the block reads back as one scene from the written text
        if (argc < 7) return usage();
        const DiscFile* f = d.find(upper(argv[3]) + ".DAT");
        FileContent c;
        if (!f || !analyze(d, *f, c) || !c.is_room) { std::cerr << "not a room\n"; return 1; }
        ScriptImage im;
        std::string e;
        if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) { std::cerr << e << "\n"; return 1; }
        std::vector<ScriptAtom> at = im.atoms;
        Scenario s = scn_parse(im, at);
        const int sub = atoi(argv[4]);
        int reg = -1;
        for (int r = 0; r < (int)s.regions.size(); r++)
            for (int k : s.regions[r].subs) if (k == sub) reg = r;
        if (reg < 0) { std::cerr << "no such subroutine\n"; return 1; }
        ScnScene sc;
        const int kind = std::string(argv[5]) == "leap" ? SCENE_LEAP_IN : SCENE_COME_IN;
        if (!scn_scene_defaults(at, kind, sc, e)) { std::cerr << e << "\n"; return 1; }
        const bool none_here = sc.model == 0;
        {   // a fighter's motions when the room's raptor is a scene's (as the studio does)
            SpeciesSrc src;
            const int own = species_motions(c, sc.motions);
            if (species_fighter(d, c, sc.model, sc.dkind, src) && (!sc.model || src.nmot > own * 2)) {
                sc.from = strfmt("%s %08X %08X", src.room.c_str(), src.model, src.motions);
                if (!sc.model) { sc.model = src.model; sc.motions = src.motions; }   // the room has no raptor: all of it comes in
                std::cout << strfmt("  the fighter of %s (%d motions) comes in on build; the room's own raptor: %d\n", src.room.c_str(), src.nmot, own);
            }
        }
        if (!sc.model) { std::cerr << "no raptor in the game data to bring in\n"; return 1; }
        if (none_here) std::cout << "  no raptor in this room: its body comes in too\n";
        PlacementCtx pc;
        pc.ensure(d);
        for (int b = 255; b >= 1; b--) if (!pc.used45.count(b)) { sc.death_flag = b; break; }
        const int wait = argc > 7 ? atoi(argv[7]) : 30;
        if (argc > 8) sscanf(argv[8], "%d,%d,%d,%d", &sc.place[0], &sc.place[1], &sc.place[2], &sc.turn);
        if (argc > 9) sscanf(argv[9], "%d,%d,%d", &sc.land[0], &sc.land[1], &sc.land[2]);
        if (argc > 8 && kind == SCENE_COME_IN) {   // the camera again for the given place: 3.5 m in front of it, up
            const float a = sc.turn * 6.2831853f / 4096;
            sc.target[0] = sc.place[0]; sc.target[1] = sc.place[1] - 700; sc.target[2] = sc.place[2];
            sc.eye[0] = sc.place[0] + (int)(3500 * sinf(a)); sc.eye[1] = sc.place[1] - 1800; sc.eye[2] = sc.place[2] + (int)(3500 * cosf(a));
        }
        if (!scn_scene_add(s, at, reg, std::string(), sc, wait, e)) { std::cerr << e << "\n"; return 1; }
        Bytes sec;
        if (!scn_flatten(s, at, e) || !script_assemble(im, at, sec, e)) { std::cerr << e << "\n"; return 1; }
        const std::string txt = script_atoms_text(im, at, f->stem);
        write_text(u8path(argv[6]), txt);
        // read back: the text gives the same bytes and the block is found again
        std::vector<ScriptAtom> back;
        Bytes sec2;
        int found = 0;
        if (!script_from_text(im, txt, back, e) || !script_assemble(im, back, sec2, e)) { std::cerr << "read back: " << e << "\n"; return 1; }
        Scenario s2 = scn_parse(im, back);
        std::function<void(const std::vector<ScnNode>&)> walk = [&](const std::vector<ScnNode>& ns) {
            for (auto& n : ns) {
                ScnScene t;
                if (scn_scene_detect(back, n, t)) found++;
                walk(n.a);
                walk(n.b);
            }
        };
        for (auto& g : s2.regions) walk(g.nodes);
        std::cout << f->stem << strfmt(": %s, slot %d, death flag %d, signal %d, model %08X motions %08X\n", scn_scene_name(kind), sc.slot,
                                       sc.death_flag, sc.signal, sc.model, sc.motions)
                  << strfmt("  place %d %d %d turn %d, land %d %d %d, eye %d %d %d, target %d %d %d\n", sc.place[0], sc.place[1],
                            sc.place[2], sc.turn, sc.land[0], sc.land[1], sc.land[2], sc.eye[0], sc.eye[1], sc.eye[2], sc.target[0],
                            sc.target[1], sc.target[2])
                  << strfmt("  script %u -> %u bytes, read back %s, scenes found %d\n", c.room.script_size, (unsigned)sec.size(),
                            sec2 == sec ? "same" : "DIFFERENT", found);
        if (sec2 != sec || found != 1) return 1;
    } else if (cmd == "scenarioedit") {
        // 10.10.2026: scenarioedit <image> [NAME]: the studio's edits on every event of every room (scenario.h): a new empty
        // command moved up and down, an IF with a command inside, a message (new text + TEXT + wait), the first line removed;
        // the result assembles, and its script.txt reads back to the same bytes
        int rooms = 0, ok = 0, bad = 0, events = 0;
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream) continue;
            if (argc > 3 && upper(argv[3]) != f.stem) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room || !c.room.script_size) continue;
            rooms++;
            ScriptImage im;
            std::string e;
            if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) { bad++; continue; }
            std::vector<ScriptAtom> at = im.atoms;
            Scenario s = scn_parse(im, at);
            auto add = [&](ScriptAtom a) { a.nid = script_next_nid(at); at.push_back(a); return (int)at.size() - 1; };
            bool fail = false;
            for (int r = 0; r < (int)s.regions.size() && !fail; r++) {
                ScnRegion& g = s.regions[r];
                if (g.subs.empty()) continue;
                std::string key0;
                for (auto& n : g.nodes)
                    if (n.k == ScnNode::CMD && !scn_is_final_end(g, at, scn_key(at[n.atom]))) { key0 = scn_key(at[n.atom]); break; }
                if (key0.empty()) continue;
                events++;
                std::vector<ScnNode>* list = nullptr;
                int pos = 0;
                // a) an empty command after the first line, moved up, then down twice
                ScnNode nop;
                nop.atom = add(scn_new_atom(0x0D));
                scn_insert_point(g, at, key0, list, pos);
                list->insert(list->begin() + pos, nop);
                const std::string nk = scn_key(at[nop.atom]);
                scn_move(g, at, nk, -1);
                scn_move(g, at, nk, +1);
                scn_move(g, at, nk, +1);
                // b) If flag 0/1 with an empty command inside
                ScnNode in;
                in.k = ScnNode::IF;
                ScriptAtom tf = scn_new_atom(0x26), br = scn_new_atom(0x0E);
                tf.b[2] = 1;
                br.b[1] = 6;
                ScriptSym sy;
                sy.at = 2;
                br.syms.push_back(sy);
                in.cond.push_back(add(tf));
                in.atom = add(br);
                ScnNode inner;
                inner.atom = add(scn_new_atom(0x0D));
                in.a.push_back(inner);
                scn_insert_point(g, at, key0, list, pos);
                list->insert(list->begin() + pos, in);
                // c) a message: a new text at the end of the script, TEXT (game paused) + wait
                ScriptAtom st;
                st.kind = ScriptAtom::STRING;
                std::vector<uint16_t> codes;
                if (!encode_text(strfmt("Test %s sub %d", f.stem.c_str(), g.subs[0]), codes, e) || !script_set_text(st, codes, e)) { fail = true; break; }
                const int si = add(st);
                ScriptAtom tx = scn_new_atom(0x21);
                put16(&tx.b[2], 0xFFFF);
                ScriptSym ts;
                ts.at = 4;
                ts.type = 2;
                ts.tnew = at[si].nid;
                tx.syms.push_back(ts);
                ScnNode tn, wn;
                tn.atom = add(tx);
                wn.atom = add(scn_new_atom(0x12));
                scn_insert_point(g, at, key0, list, pos);
                list->insert(list->begin() + pos, wn);
                list->insert(list->begin() + pos, tn);
                ScnNode dn;
                dn.k = ScnNode::DATA;
                dn.atom = si;
                s.regions.back().nodes.push_back(dn);
                // d) the first line removed
                if (!scn_remove(s, at, r, key0)) { fail = true; std::cout << f.stem << ": cannot remove " << key0 << "\n"; break; }
            }
            std::vector<ScriptAtom> flat = at;
            Bytes s1, s2;
            std::vector<ScriptAtom> back;
            std::string txt;
            if (!fail && scn_flatten(s, flat, e) && script_assemble(im, flat, s1, e)) {
                txt = script_atoms_text(im, flat, f.stem);
                if (script_from_text(im, txt, back, e) && script_assemble(im, back, s2, e) && s1 == s2) { ok++; continue; }
            }
            bad++;
            std::cout << f.stem << ": " << (e.empty() ? std::string("sections differ") : e) << "\n";
            if (argc > 3 && !txt.empty()) write_text(u8path(f.stem + "_edit_script.txt"), txt);
        }
        std::cout << strfmt("rooms %d: ok %d, failed %d; events edited %d\n", rooms, ok, bad, events);
        if (bad) return 1;
    } else if (cmd == "scenariotest") {
        // 10.10.2026: scenariotest <image> [NAME]: the script of every room as a tree (scenario.h) and back - byte-exact;
        // then a new empty command at the end of every IF / LOOP block: the tree keeps its shape and the jumps follow
        int rooms = 0, ok = 0, bad = 0;
        long n_if = 0, n_else = 0, n_loop = 0, n_raw = 0, n_cmd = 0;
        std::function<void(const std::vector<ScnNode>&, long&, long&, long&)> count = [&](const std::vector<ScnNode>& ns, long& i, long& e, long& l) {
            for (auto& x : ns) {
                if (x.k == ScnNode::IF) { i++; if (x.atom2 >= 0) e++; }
                if (x.k == ScnNode::LOOP) l++;
                count(x.a, i, e, l);
                count(x.b, i, e, l);
            }
        };
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream) continue;
            if (argc > 3 && upper(argv[3]) != f.stem) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room || !c.room.script_size) continue;
            rooms++;
            const Bytes& blk = c.blocks[c.room_block].data;
            const Bytes orig(blk.begin() + c.room.script_off, blk.begin() + c.room.script_off + c.room.script_size);
            ScriptImage im;
            std::string e;
            if (!script_decompose(blk, c.room, im, e)) { bad++; std::cout << f.stem << ": " << e << "\n"; continue; }
            Scenario s = scn_parse(im, im.atoms);
            long i0 = 0, e0 = 0, l0 = 0;
            for (auto& g : s.regions) count(g.nodes, i0, e0, l0);
            n_if += i0; n_else += e0; n_loop += l0;
            for (auto& a : im.atoms)
                if (a.kind == ScriptAtom::OP && !a.b.empty()) {
                    n_cmd++;
                    if (a.b[0] == 0x0C || a.b[0] == 0x0E || a.b[0] == 0x0B || a.b[0] == 0x17) n_raw++;
                }
            n_raw -= i0 + e0;   // jumps that became blocks
            std::vector<ScriptAtom> flat = im.atoms;
            Bytes sec;
            if (!scn_flatten(s, flat, e) || !script_assemble(im, flat, sec, e) || sec != orig) {
                bad++;
                size_t k = 0;
                while (k < sec.size() && k < orig.size() && sec[k] == orig[k]) k++;
                std::cout << f.stem << ": tree round trip differs at +" << strfmt("%X", (unsigned)k) << " " << e << "\n";
                continue;
            }
            // a new empty command (0x0D) at the end of every block: same number of blocks after flatten + parse, assembles
            std::vector<ScriptAtom> mut = im.atoms;
            Scenario s2 = s;
            int nid = script_next_nid(mut);
            std::function<void(std::vector<ScnNode>&)> add = [&](std::vector<ScnNode>& ns) {
                for (auto& x : ns) {
                    if (x.k == ScnNode::IF || x.k == ScnNode::LOOP) {
                        for (auto* blkv : {&x.a, &x.b}) {
                            if (blkv == &x.b && x.atom2 < 0) continue;
                            if (x.k == ScnNode::LOOP && blkv == &x.b) continue;
                            ScriptAtom nop;
                            nop.kind = ScriptAtom::OP;
                            nop.b = {0x0D, 0, 0, 0};
                            nop.nid = nid++;
                            mut.push_back(nop);
                            ScnNode nn;
                            nn.atom = (int)mut.size() - 1;
                            blkv->push_back(nn);
                        }
                    }
                    add(x.a);
                    add(x.b);
                }
            };
            for (auto& g : s2.regions) add(g.nodes);
            Bytes sec2;
            if (!scn_flatten(s2, mut, e) || !script_assemble(im, mut, sec2, e)) { bad++; std::cout << f.stem << ": blocks with a new command: " << e << "\n"; continue; }
            Scenario s3 = scn_parse(im, mut);
            long i3 = 0, e3 = 0, l3 = 0;
            for (auto& g : s3.regions) count(g.nodes, i3, e3, l3);
            if (argc > 4) {   // scenariotest <image> NAME v: the blocks before and after (place of the jump)
                auto at_name = [](const std::vector<ScriptAtom>& v, int k) {
                    return k < 0 ? std::string("?") : v[k].old >= 0 ? strfmt("@%04X", (unsigned)v[k].old) : strfmt("#%d", v[k].nid);
                };
                std::function<void(const std::vector<ScnNode>&, const std::vector<ScriptAtom>&, int)> pr =
                    [&](const std::vector<ScnNode>& ns, const std::vector<ScriptAtom>& v, int ind) {
                        for (auto& x : ns) {
                            if (x.k != ScnNode::IF && x.k != ScnNode::LOOP) continue;
                            std::cout << std::string(ind * 2, ' ') << (x.k == ScnNode::IF ? "IF " : "LOOP ") << at_name(v, x.atom)
                                      << (x.atom2 >= 0 ? " / " + at_name(v, x.atom2) : "") << " (" << x.a.size() << "+" << x.b.size() << ")\n";
                            pr(x.a, v, ind + 1);
                            pr(x.b, v, ind + 1);
                        }
                    };
                std::cout << "-- before\n";
                for (auto& g : s.regions) pr(g.nodes, im.atoms, 0);
                std::cout << "-- after\n";
                for (auto& g : s3.regions) pr(g.nodes, mut, 0);
            }
            // what the game runs is the same: the old commands keep their order, and every jump of an old command lands, through
            // the new empty commands only, on the command it went to before (a jump to the end of nested blocks that end at the
            // same place may leave the inner ones, so the block count alone is no measure)
            {
                std::vector<int64_t> o1, o2;
                for (auto& a : im.atoms) o1.push_back(a.old);
                for (auto& a : mut) if (a.old >= 0) o2.push_back(a.old);
                if (o1 != o2) { bad++; std::cout << f.stem << ": blocks with a new command: the old commands changed their order\n"; continue; }
                std::map<int64_t, int> by_old;
                std::map<int, int> by_nid;
                for (size_t k = 0; k < mut.size(); k++) {
                    if (mut[k].old >= 0 && mut[k].kind != ScriptAtom::DIR) by_old[mut[k].old] = (int)k;
                    if (mut[k].nid >= 0) by_nid[mut[k].nid] = (int)k;
                }
                int wrong = 0;
                for (auto& a : mut) {
                    if (a.old < 0 || a.kind != ScriptAtom::OP || a.b.empty()) continue;
                    const int oi = im.find((uint32_t)a.old);
                    for (auto& sy : a.syms) {
                        if (sy.type == 2) continue;
                        int tn = -1;
                        if (sy.tnew >= 0) { auto it = by_nid.find(sy.tnew); if (it != by_nid.end()) tn = it->second; }
                        else { auto it = by_old.find(sy.target); if (it != by_old.end()) tn = it->second; }
                        while (tn >= 0 && tn < (int)mut.size() && mut[tn].old < 0 && !mut[tn].b.empty() && mut[tn].b[0] == 0x0D) tn++;
                        uint32_t was = 0;
                        for (auto& so : im.atoms[oi].syms) if (so.at == sy.at) was = so.target;
                        if (tn < 0 || tn >= (int)mut.size() || mut[tn].old != (int64_t)was) wrong++;
                    }
                }
                if (wrong) { bad++; std::cout << f.stem << ": blocks with a new command: " << wrong << " jumps land elsewhere\n"; continue; }
            }
            ok++;
        }
        std::cout << strfmt("rooms %d: ok %d, failed %d; commands %ld: IF %ld (with ELSE %ld), LOOP %ld, other jumps %ld\n", rooms, ok, bad, n_cmd,
                            n_if, n_else, n_loop, n_raw);
        if (bad) return 1;
    } else if (cmd == "states") {
        // states <image> [ROOM]: the versions of each room the game builds (room_states.h); the groups each adds or takes away
        int rooms = 0, multi = 0, capped = 0, most = 0;
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream) continue;
            if (argc > 3 && upper(argv[3]) != f.stem) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room || !c.room.script_size) continue;
            ScriptImage im;
            std::string e;
            if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) { std::cout << f.stem << ": " << e << "\n"; continue; }
            rooms++;
            const RoomStates st = room_states(c.room, im, im.atoms);
            if (st.capped) capped++;
            most = std::max(most, (int)st.list.size());
            if (st.list.size() < 2 && argc <= 3) continue;
            multi += st.list.size() > 1;
            std::cout << strfmt("%s: %d states (%d tried%s), creates met %d\n", f.stem.c_str(), (int)st.list.size(), st.tried,
                                st.capped ? ", CAPPED" : "", (int)st.met.size());
            for (size_t k = 0; k < st.list.size(); k++) {
                const RoomState& s = st.list[k];
                std::string sh, gd;
                for (int x : s.shots) sh += strfmt(" %d/%d", x, c.room.cameras[x].raw[2]);
                if (k)
                    for (uint32_t g : s.groups) if (!st.list[0].groups.count(g)) gd += strfmt(" +%06X", g);
                if (k)
                    for (uint32_t g : st.list[0].groups) if (!s.groups.count(g)) gd += strfmt(" -%06X", g);
                std::cout << strfmt("  %d. phase %d, shots (record/routine)%s; shown %d, groups %d; flags: %s%s%s\n", (int)k + 1, s.phase, sh.c_str(),
                                    (int)s.shown.size(), (int)s.groups.size(), s.flags.empty() ? "none" : room_state_flags(s).c_str(),
                                    gd.empty() ? "" : "; groups vs 1:", gd.c_str());
                if (argc <= 3) continue;
                // 13.11.2026 (S50): the room named - the scenes walked from this state, each step (room_states.h room_scenes)
                for (const RoomScene& sc : room_scenes(c.room, im, im.atoms, s)) {
                    std::string sl;
                    for (int x : sc.slots) sl += strfmt(" %d", x);
                    std::cout << (sc.sub < 0 ? strfmt("     scene all in order: %d steps, slots%s\n", (int)sc.steps.size() - 1, sl.c_str())
                                             : strfmt("     scene sub %d: %d steps, slots%s\n", sc.sub, (int)sc.steps.size() - 1, sl.c_str()));
                    for (size_t j = 1; j < sc.steps.size(); j++) {
                        const RoomStep& st = sc.steps[j];
                        std::string ss, mg;
                        for (int x : st.slots) ss += strfmt(" %d", x);
                        for (int64_t a : st.made)
                            for (const ScriptAtom& at : im.atoms)
                                if (at.kind == ScriptAtom::OP && at.old == a && at.b.size() >= 12)
                                    mg += strfmt(" %06X", ((uint32_t)at.b[8] | ((uint32_t)at.b[9] << 8) | ((uint32_t)at.b[10] << 16)) & 0x1FFFFFu);
                        std::cout << strfmt("       %zu. sub %d @%04X create %d destroy %d show %d hide %d; slots%s; shown %d%s%s\n", j, st.sub, (unsigned)st.at,
                                            st.creates, st.destroys, st.shows, st.hides, ss.c_str(), (int)st.shown.size(),
                                            mg.empty() ? "" : "; new:", mg.c_str());
                    }
                }
            }
        }
        std::cout << strfmt("rooms %d, with several states %d, most states %d, capped %d\n", rooms, multi, most, capped);
    } else if (cmd == "twin") {
        // 25.12.2026 (S197): twin <image> <FROM> <TO> [lights.json of FROM] [out: the lights.json as TO has it]: one room before and after
        // (roomtwin.h) - the groups, polygons and textures of FROM in TO's numbers; the emissive areas of the file moved
        if (argc < 5) return usage();
        Disc d;
        std::string err;
        if (!d.open(u8path(argv[2]), err)) return std::cerr << err << "\n", 1;
        FileContent c[2];
        for (int k = 0; k < 2; k++) {
            const DiscFile* f = d.find(upper(argv[3 + k]) + ".DAT");
            if (!f || !analyze(d, *f, c[k]) || !c[k].is_room) return std::cerr << argv[3 + k] << ": not a room\n", 1;
        }
        const RoomTwin t = room_twin(c[0], c[1]);
        int one = 0;
        for (const RoomTwin::Pair& p : t.pairs) one += p.same_uv;
        int as = 0;
        for (const auto& kv : t.gp) as += kv.first == kv.second;
        std::cout << strfmt("%s -> %s: %d of %d polygons, %d with their picture; %d groups, %d at the same address\n", argv[3], argv[4], (int)t.pairs.size(), t.polys, one,
                            (int)t.gp.size(), as);
        std::map<std::pair<std::pair<int, int>, RoomTwin::Tex>, int> tx;
        for (const RoomTwin::Pair& p : t.pairs)
            if (p.same_uv) tx[{{p.tpage, p.clut}, p.to}]++;
        for (const auto& kv : tx)
            std::cout << strfmt("  page %d palette %d -> page %d palette %d%s: %d polygons\n", kv.first.first.first, kv.first.first.second, kv.first.second.tpage, kv.first.second.clut,
                                kv.first.second.du || kv.first.second.dv ? strfmt(" moved %d %d", kv.first.second.du, kv.first.second.dv).c_str() : "", kv.second);
        if (argc > 5) {
            Bytes b;
            if (!read_file(u8path(argv[5]), b)) return std::cerr << argv[5] << ": not read\n", 1;
            json j = json::parse(b.begin(), b.end());
            std::vector<RoomLight> v;
            if (!lights_from_json(j, v, err)) return std::cerr << err << "\n", 1;
            RoomLook look = look_from_json(j);
            const std::vector<TexGlow> was = look.glow;
            const TwinMoved m = twin_move(t, c[0], c[1], look, v);
            std::cout << strfmt("emissive: %d areas -> %d, %d polygons named; dynamic %d; lamps' pieces %d; polygons not there %d\n", (int)was.size(), m.areas, m.polys, m.dyn, m.rides, m.lost_polys);
            for (const std::string& q : m.lost) std::cout << "  no such texture: " << q << "\n";
            for (const TexGlow& g : was) std::cout << strfmt("  was page %d palette %d rect %.0f %.0f %.0f %.0f polygons %s\n", g.tpage, g.clut, g.rect[0], g.rect[1], g.rect[2], g.rect[3], g.only ? strfmt("%d", (int)g.polys.size()).c_str() : "all");
            for (const TexGlow& g : look.glow) std::cout << strfmt("  now page %d palette %d rect %.0f %.0f %.0f %.0f polygons %s\n", g.tpage, g.clut, g.rect[0], g.rect[1], g.rect[2], g.rect[3], g.only ? strfmt("%d", (int)g.polys.size()).c_str() : "all");
            if (argc > 6) {
                json o = lights_json(upper(argv[4]), v);
                look_to_json(o, look);
                write_text(u8path(argv[6]), o.dump(1));
            }
        }
        return 0;
    } else if (cmd == "roomvm") {
        // 06.11.2026: roomvm <image> <ROOM> [sub] [ticks] [out.json]: the room script run tick by tick (room_vm.h): the summary,
        // the golden checks of the room (docs/script_vm/room_vm.md), the events ("~" - after a wait the studio let go);
        // roomvm <image> all [ticks]: every room from its start and from each of its subs, totals and the rooms with problems
        if (argc < 4) return usage();
        const std::string room = upper(argv[3]);
        auto jstr = [](const std::string& s) {
            std::string o = "\"";
            for (char ch : s) {
                if (ch == '"' || ch == '\\') { o += '\\'; o += ch; }
                else if ((unsigned char)ch < 0x20) o += strfmt("\\u%04x", (unsigned char)ch);
                else o += ch;
            }
            return o + "\"";
        };
        auto place = [](int64_t at) { return at >= 0 ? strfmt("@%04X", (unsigned)at) : std::string("@new "); };
        // 23.12.2026 (S188): CORE's models and motions (the actors' figures: VmOptions::figs) - read once
        auto core_c = std::make_shared<FileContent>();
        int core_got = 0;   // 1 read, 2 none
        auto figs_of = [&](const FileContent& c) {
            if (!core_got) {
                const DiscFile* cf = d.find("CORE.DAT");
                core_got = cf && analyze(d, *cf, *core_c) ? 1 : 2;
            }
            return vm_figs(c, core_got == 1 ? core_c.get() : nullptr);
        };
        // (S143) the doors of every room of the disc that lead into a room; (S188) every room read once
        std::map<std::string, std::vector<VmDoorIn>> doors_in;
        bool doors_got = false;
        auto doors_into = [&](const std::string& rm) -> std::vector<VmDoorIn> {
            if (!doors_got) {
                doors_got = true;
                for (auto& rf : d.files) {
                    if (rf.cat != "rooms" || rf.stream) continue;
                    FileContent rc;
                    if (!analyze(d, rf, rc) || !rc.is_room) continue;
                    const json j = room_doors_json(rc);
                    if (!j.contains("doors")) continue;
                    for (auto& de : j["doors"]) {
                        const std::string to = upper(de.value("to", std::string()));
                        if (to == rf.stem) continue;
                        VmDoorIn v;
                        v.stem = rf.stem;
                        v.from = vm_room_code(rf.stem);
                        v.x = de.value("x", 0);
                        v.y = de.value("y", 0);
                        v.z = de.value("z", 0);
                        v.rot = de.value("rotation", 0);
                        v.locked = de.value("lock", 0) != 0;
                        std::vector<VmDoorIn>& l = doors_in[to];
                        bool dup = false;
                        for (const VmDoorIn& w : l) dup = dup || (w.from == v.from && w.x == v.x && w.y == v.y && w.z == v.z && w.rot == v.rot);
                        if (!dup) l.push_back(v);
                    }
                }
            }
            const auto it = doors_in.find(rm);
            return it == doors_in.end() ? std::vector<VmDoorIn>() : it->second;
        };
        auto roster_of = [&](const std::string& rm) -> std::shared_ptr<const Bytes> {
            const int stage = rm.size() > 2 ? rm[2] - '0' : 0;
            for (auto& sf : d.files)
                if (stage >= 1 && stage <= 9 && sf.stem == strfmt("ST%d", stage) && upper(sf.name).find(".BIN") != std::string::npos) {
                    Bytes ovl;
                    if (!d.read_file(sf, ovl)) break;
                    const std::vector<uint32_t> offs = roster_offsets(ovl, stage);
                    if (!offs.empty()) return std::make_shared<const Bytes>(ovl.begin() + offs[0], ovl.begin() + offs[0] + 240);
                    break;
                }
            return nullptr;
        };
        // 25.12.2026 (S193): roomvm <image> <ROOM>|all rides [v] - the rides of the room (rides.h): where the big pieces go while she
        // stands, from which floor to which, the run that shows it; v - the sections of each at its ends and what is painted over
        if (argc > 4 && std::string(argv[4]) == "rides") {
            const bool more = argc > 5;
            int nr = 0, nrun = 0, nroom = 0;
            const auto t0 = std::chrono::steady_clock::now();
            for (auto& f : d.files) {
                if (f.cat != "rooms" || f.stream || (room != "ALL" && f.stem != room)) continue;
                FileContent c;
                ScriptImage im;
                std::string e;
                if (!analyze(d, f, c) || !c.is_room || !c.room.script_size || !script_decompose(c.blocks[c.room_block].data, c.room, im, e)) continue;
                RideRoom rr;
                rr.c = &c;
                rr.im = &im;
                rr.atoms = &im.atoms;
                rr.doors = doors_into(f.stem);
                rr.base.roster = roster_of(f.stem);
                rr.base.block = std::make_shared<const Bytes>(c.blocks[c.room_block].data);
                rr.base.figs = figs_of(c);
                rr.floor = ride_floor;
                int runs = 0;
                const auto t1 = std::chrono::steady_clock::now();
                const std::vector<RoomRide> v = room_rides(rr, &runs);
                nrun += runs;
                if (v.empty() && !runs) continue;
                nroom++;
                nr += (int)v.size();
                std::cout << strfmt("%s: %d ride(s), %d runs, %d ms\n", f.stem.c_str(), (int)v.size(), runs,
                                    (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t1).count());
                std::cout << "   floors by the map:";
                for (const VmDoorIn& q : rr.doors) std::cout << strfmt(" %03X %s", q.from, ride_floor(q.from).c_str());
                std::cout << "\n";
                for (const RoomRide& q : v) {
                    std::string sl, mv, pk;
                    for (int k : q.slots) sl += strfmt(" k%d", k);
                    for (int a : q.movers) mv += strfmt(" %s(%d)", place(im.atoms[(size_t)a].old).c_str(), im.atoms[(size_t)a].sub);
                    for (const auto& kv : q.opt.pick) pk += strfmt(" %s=%d", place(kv.first).c_str(), kv.second + 1);
                    std::cout << strfmt("  %s%s%s%s: %s(%03X) -> %s(%03X), ticks %d..%d,%s, %d %d %d mm a tick, by%s, sub %d%s%s%s\n", q.talk ? "Story " : "", q.part ? "part " : "", q.back ? "back " : "", q.id.c_str(), q.from_name.c_str(), q.in,
                                        q.to_name.c_str(), q.out, q.from, q.to, sl.c_str(), q.way[0], q.way[1], q.way[2], mv.c_str(), q.opt.start_sub,
                                        pk.empty() ? "" : ", answers", pk.c_str(), q.story.empty() ? "" : (", story " + q.story).c_str());
                    if (!more) continue;
                    VmOptions o = q.opt;
                    o.max_ticks = q.to + 60;
                    o.big = ride_big_groups(c);
                    const RoomTimeline t = room_timeline(c.room, im, im.atoms, o);
                    for (int at : {std::max(0, q.from - 1), (q.from + q.to) / 2, std::min(t.end, q.to + 1)}) {
                        const VmState s = t.at(at);
                        const RidePainted p = ride_painted(c, s);
                        std::string w;
                        for (int k = 0; k < kVmSections; k++) {
                            const VmSection& x = s.sec[k];
                            if (!x.alive || !vm_section_drawn(s, k)) continue;
                            const int off = (int)p.off[k].size();
                            w += strfmt(" k%d:%06X y %d%s", k, x.gp, x.place[1], p.whole[k] ? " OVER" : off ? strfmt(" (%d over)", off).c_str() : "");
                        }
                        std::cout << strfmt("      t%d:%s\n", at, w.c_str());
                    }
                    std::string sc;   // what else goes on then: its scenes, its words
                    for (const VmScene& z : t.scenes)
                        if (z.from <= q.to && z.to >= q.from) sc += strfmt(" %s(sub %d, %s, %d..%d)", z.id.c_str(), z.sub, z.why.c_str(), z.from, z.to);
                    for (const VmEvent& z : t.events)
                        if ((z.kind == VmEvent::TEXT || z.op == 0x5F || z.op == 0x56) && z.tick >= q.from - 1 && z.tick <= q.to) sc += strfmt("\n        t%d %02X %s", z.tick, z.op, z.text.c_str());
                    std::cout << strfmt("      scenes%s\n", sc.c_str());
                    {   // the pieces put elsewhere in a tick, and the camera's cut nearest to it (ticks from the jump)
                        std::map<int, int> jumps, by;   // a tick -> how many; the distance to the cut -> how many
                        for (const VmGo& g : t.goes)
                            if (std::abs(g.d[0]) + std::abs(g.d[1]) + std::abs(g.d[2]) > 1000 && g.tick >= q.from && g.tick <= q.to) jumps[g.tick]++;
                        std::string w;
                        for (const auto& [at, n] : jumps) {
                            int best = 99;
                            for (int z = std::max(1, at - 20); z <= at + 20 && z < (int)t.cams.size(); z++)
                                if (vm_cam_cut(t, z) && std::abs(z - at) < std::abs(best)) best = z - at;
                            by[best]++;
                            if (jumps.size() <= 24) w += strfmt(" t%d x%d%s", at, n, best == 99 ? "" : strfmt("(cut %+d)", best).c_str());
                        }
                        std::cout << strfmt("      jumps %d:%s", (int)jumps.size(), w.c_str());
                        for (const auto& [k, n] : by) std::cout << (k == 99 ? strfmt("; no cut near: %d", n) : strfmt("; cut at %+d: %d", k, n));
                        std::cout << "\n";
                    }
                    {   // the big pieces a camera's own routine hides on the way (the game's merged room draws them still)
                        const std::vector<char> big = ride_big_groups(c);
                        std::map<int, std::array<int, 3>> hid;
                        for (int at = q.from; at <= std::min(q.to, q.from + 2400); at += 5) {
                            const VmState s = t.at(at);
                            for (int k = 0; k < kVmSections; k++) {
                                const VmSection& x = s.sec[k];
                                if (!x.alive || x.gi < 0 || x.gi >= (int)big.size() || !big[(size_t)x.gi] || vm_section_drawn(s, k)) continue;
                                auto& h = hid.emplace(k, std::array<int, 3>{0, 0, at}).first->second;
                                h[vm_hid_by_camera(s, k) ? 0 : 1]++;
                            }
                        }
                        for (const auto& [k, h] : hid) std::cout << strfmt("      hidden k%d: by a camera %d, by the script %d (of %d looks), first t%d\n", k, h[0], h[1], (std::min(q.to, q.from + 2400) - q.from) / 5 + 1, h[2]);
                    }
                    {   // two sections of one group made at one place and drawn at once: the view has that piece once
                        int nd = 0, first = -1;
                        std::string w;
                        for (int at = q.from; at <= std::min(q.to, q.from + 1800); at += 3) {
                            const VmState s = t.at(at);
                            std::map<std::array<int, 7>, int> seen;
                            for (int k = 0; k < kVmSections; k++) {
                                const VmSection& x = s.sec[k];
                                if (!vm_section_drawn(s, k)) continue;
                                const auto it = seen.emplace(std::array<int, 7>{(int)x.gp, x.rest_place[0], x.rest_place[1], x.rest_place[2], x.rest_turn[0], x.rest_turn[1], x.rest_turn[2]}, k);
                                if (it.second) continue;
                                nd++;
                                if (first < 0) {
                                    first = at;
                                    w = strfmt("k%d and k%d of %06X", it.first->second, k, x.gp);
                                }
                            }
                        }
                        if (nd) std::cout << strfmt("      the same piece twice: %d times, first t%d %s\n", nd, first, w.c_str());
                    }
                }
            }
            std::cout << strfmt("%d room(s) with moving big pieces, %d ride(s), %d runs, %d ms\n", nroom, nr, nrun,
                                (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
            return 0;
        }
        // 26.12.2026 (S202): roomvm <image> <ROOM>|all held <RoomBake> - what Page through holds against the script (App::scr_holds): the pieces
        // his bake has as Always and a routine hides, their ticks; how many of the big pieces the run began with are still there, the new ones
        if (argc > 5 && std::string(argv[4]) == "held") {
            const std::string rb = argv[5];
            struct Job { std::string stem; std::shared_ptr<FileContent> c; std::shared_ptr<ScriptImage> im; std::vector<uint32_t> al; std::map<uint32_t, std::string> kind; std::vector<int> subs; std::string out; };
            std::vector<Job> jobs;
            for (auto& f : d.files) {
                if (f.cat != "rooms" || f.stream || (room != "ALL" && f.stem != room)) continue;
                Bytes db, sb;
                if (!read_file(u8path(rb + "/display/" + f.stem + ".json"), db)) continue;
                const json D = json::parse(db.begin(), db.end(), nullptr, false);
                Job j;
                j.stem = f.stem;
                std::set<uint32_t> al, nv;
                if (D.is_object() && D.contains("pieces")) for (const json& p : D["pieces"]) {
                    const std::string s = p.value("show", std::string());
                    const uint32_t gp = (uint32_t)strtoul(p.value("gp", std::string("0")).c_str(), nullptr, 16) & 0x1FFFFFu;
                    if (s == "always") al.insert(gp); else if (s == "never") nv.insert(gp);
                }
                for (uint32_t g : al) if (!nv.count(g)) j.al.push_back(g);
                j.c = std::make_shared<FileContent>();
                j.im = std::make_shared<ScriptImage>();
                std::string e;
                if (j.al.empty() || !analyze(d, f, *j.c) || !j.c->is_room || !j.c->room.script_size || !script_decompose(j.c->blocks[j.c->room_block].data, j.c->room, *j.im, e)) continue;
                if (read_file(u8path(rb + "/story/" + f.stem + ".json"), sb)) {
                    const json S = json::parse(sb.begin(), sb.end(), nullptr, false);
                    if (S.is_object() && S.contains("groups")) for (auto it = S["groups"].begin(); it != S["groups"].end(); ++it) j.kind[(uint32_t)strtoul(it.key().c_str(), nullptr, 16) & 0x1FFFFFu] = it.value().value("kind", std::string());
                }
                Bytes sec;
                std::vector<int> cams;
                if (room_dyn_inputs(j.c->blocks[j.c->room_block].data, j.c->room, sec, cams)) {
                    const RoomDyn y = room_dyn(sec, cams, j.c->room.stage);
                    for (const auto& [sl, gs] : y.moved) for (const auto& [g, who] : gs) j.kind[g & 0x1FFFFFu] = "moves";
                }
                const std::vector<int> dir = script_dir_atoms(*j.im, j.im->atoms);
                for (int s = 1; s < (int)dir.size(); s++) if (dir[s] >= 0) j.subs.push_back(s);
                jobs.push_back(std::move(j));
            }
            std::atomic<size_t> next{0};
            auto work = [&]() {
                for (size_t n = next++; n < jobs.size(); n = next++) {
                    Job& j = jobs[n];
                    const std::vector<char> big = ride_big_groups(*j.c);
                    const std::set<uint32_t> al(j.al.begin(), j.al.end());
                    for (int s : j.subs) {
                        VmOptions o;
                        o.start_sub = s;
                        o.room_start = true;
                        o.max_ticks = 2600;
                        o.model = true;
                        o.model_groups = j.al;
                        o.model_groups_on = true;
                        const RoomTimeline t = room_timeline(j.c->room, *j.im, j.im->atoms, o);
                        const VmState s0 = t.at(0);
                        struct R { int from, to; uint32_t gp; bool cam; };
                        std::map<int, R> cur;
                        std::vector<std::pair<int, R>> all;
                        for (int at = 1; at <= t.end; at += 6) {
                            const VmState x = t.at(at);
                            for (int k = 0; k < kVmSections; k++) {
                                const VmSection& q = x.sec[k];
                                const auto kd = j.kind.find(q.gp);
                                const std::string w = kd == j.kind.end() ? std::string() : kd->second;
                                const bool zero = !q.rest_place[0] && !q.rest_place[1] && !q.rest_place[2] && !q.rest_turn[0] && !q.rest_turn[1] && !q.rest_turn[2];
                                const bool h = q.alive && !q.shown && q.type == 0 && q.parent_cat == 0 && al.count(q.gp) && (q.taken || (q.built && zero)) &&
                                               (w.empty() || w == "static" || w == "camera" || w == "swap" || w == "gone" || w == "entry" || w == "flags");
                                auto c0 = cur.find(k);
                                if (h && c0 != cur.end() && c0->second.gp == q.gp) c0->second.to = at;
                                else {
                                    if (c0 != cur.end()) { all.push_back(*c0); cur.erase(c0); }
                                    if (h) cur[k] = R{at, at, q.gp, vm_hid_by_camera(x, k)};
                                }
                            }
                        }
                        for (auto& c0 : cur) all.push_back(c0);
                        for (const auto& [k, r] : all) {
                            const VmState x = t.at((r.from + r.to) / 2);
                            int had = 0, still = 0;
                            std::string fresh;
                            auto isbig = [&](const VmSection& q) { return q.type == 0 && q.gi >= 0 && q.gi < (int)big.size() && big[(size_t)q.gi]; };
                            for (int z = 0; z < kVmSections; z++) {
                                const bool b0 = vm_section_drawn(s0, z) && isbig(s0.sec[z]), b1 = vm_section_drawn(x, z) && isbig(x.sec[z]);
                                had += b0;
                                still += b0 && b1 && x.sec[z].gp == s0.sec[z].gp;
                                if (b1 && (!b0 || x.sec[z].gp != s0.sec[z].gp)) fresh += strfmt(" k%d:%06X", z, x.sec[z].gp);
                            }
                            int runs = 0, shown = 0;   // the ticks of it looked at: all of the big pieces shown are on the run
                            for (int at = r.from; at <= r.to; at += 6) {
                                const VmState y = t.at(at), a = t.at(std::max(0, at - 2)), b = t.at(std::min(t.end, at + 2));
                                int nb = 0, nm = 0;
                                for (int z = 0; z < kVmSections; z++) {
                                    const VmSection& q = y.sec[z];
                                    if (!vm_section_drawn(y, z) || !isbig(q) || q.parent_cat != 0) continue;
                                    nb++;
                                    nm += memcmp(a.sec[z].place, b.sec[z].place, sizeof q.place) != 0;
                                }
                                shown++;
                                runs += nb > 0 && nm == nb;
                            }
                            const auto kd = j.kind.find(r.gp);
                            j.out += strfmt("HALL %.2f RUNS %d/%d ", ride_hall_taken(*j.c, s0, x), runs, shown);
                            j.out += strfmt("%s sub %d t%d..%d k%d %06X %s by %s | big at the start %d, still %d, new:%s%s\n", j.stem.c_str(), s, r.from, r.to, k, r.gp, kd == j.kind.end() ? "-" : kd->second.c_str(),
                                            r.cam ? "camera" : "event", had, still, fresh.empty() ? " -" : fresh.c_str(), had && !still && !fresh.empty() ? "  SWAPPED" : "");
                        }
                    }
                }
            };
            std::vector<std::thread> th;
            for (int q = 0; q < 6; q++) th.emplace_back(work);
            for (auto& q : th) q.join();
            for (const Job& j : jobs) std::cout << j.out;
            std::cout << jobs.size() << " rooms\n";
            return 0;
        }
        // 23.12.2026 (S188): roomvm <image> <ROOM>|all parts - how the script comes to each routine; the ones only a RESTART goes on
        // as: the run that comes to them (room_sub_part), Regina in through the studio's door, the stage's roster
        if (argc > 4 && std::string(argv[4]) == "parts") {   // parts inner: every routine only others start (a FORK too)
            const bool inner = argc > 5 && std::string(argv[5]) == "inner";
            int nr = 0, ng = 0, nf = 0, nrun = 0;
            const auto t0 = std::chrono::steady_clock::now();
            for (auto& f : d.files) {
                if (f.cat != "rooms" || f.stream || (room != "ALL" && f.stem != room)) continue;
                FileContent c;
                if (!analyze(d, f, c) || !c.is_room || !c.room.script_size) continue;
                ScriptImage im;
                std::string e;
                if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) continue;
                const VmWays w = room_ways(c.room, im, im.atoms);
                const std::vector<int> dir = script_dir_atoms(im, im.atoms);
                std::string lines;
                for (int s = 1; s < (int)dir.size(); s++) {
                    if (dir[s] < 0 || !(inner ? w.inner(s) : w.goes_on(s))) continue;
                    ng++;
                    VmOptions o;
                    o.start_sub = s;
                    o.roster = roster_of(f.stem);
                    o.block = std::make_shared<const Bytes>(c.blocks[c.room_block].data);
                    const std::vector<VmDoorIn> doors = doors_into(f.stem);
                    const int di = vm_entry_pick(im.atoms, s, "", f.stem[2] - '0', doors);
                    if (di >= 0) vm_enter(o, doors[di], c.room.cameras, 0);
                    VmPart p;
                    int runs = 0;
                    const bool got = room_sub_part(c.room, im, im.atoms, o, p, 48, &runs);
                    nrun += runs;
                    nf += got ? 1 : 0;
                    std::string from;
                    if (w.restart.count(s))
                        for (int q : w.restart.at(s)) from += strfmt(" %d", q);
                    if (w.fork.count(s))
                        for (int q : w.fork.at(s)) from += strfmt(" fork:%d", q);
                    std::string how = "NOT FOUND";
                    if (got) {
                        VmOptions v = o;
                        v.by = p.by;
                        v.mash = p.mash;
                        for (auto& kv : p.flags) v.flags[kv.first] = kv.second;
                        const RoomTimeline tl = room_timeline(c.room, im, im.atoms, v);
                        const auto it = tl.ran.find(s);
                        const int sc = it != tl.ran.end() ? it->second.scene : -1;
                        how = strfmt("in the run of %d%s%s: tick %d, task %d%s", p.by, p.story.empty() ? "" : (" with " + p.story).c_str(), p.mash ? "" : ", no presses",
                                     tl.sub_tick, tl.sub_task, sc >= 0 ? strfmt(", in %s (%d-%d)", tl.scenes[sc].id.c_str(), tl.scenes[sc].from, tl.scenes[sc].to).c_str() : ", no scene open");
                    }
                    lines += strfmt("  routine %d (RESTART of%s, in from %s): %s; %d runs\n", s, from.c_str(), di >= 0 ? doors[di].stem.c_str() : "-", how.c_str(), runs);
                }
                if (lines.empty()) continue;
                nr++;
                std::cout << f.stem << "\n" << lines;
            }
            std::cout << strfmt("rooms %d, routines %d, found %d, runs %d, %.1f s\n", nr, ng, nf, nrun,
                                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
            return 0;
        }
        if (room == "ALL") {
            const int ticks = argc > 4 ? std::max(1, atoi(argv[4])) : 900;
            // 21.11.2026 (S84): after the ticks - "list" (a line a run: its end, its scenes), answers=0 / gone=0 (VmOptions::answers,
            // gone_setters off: the run as before S84)
            bool list = false, answers = true, gone = true, figs = false, mash = true;   // (S188) figs=1: with the figures; mash=0
            for (int q = 5; q < argc; q++) {
                const std::string s = argv[q];
                if (s == "list") list = true;
                else if (s == "answers=0") answers = false;
                else if (s == "gone=0") gone = false;
                else if (s == "figs=1") figs = true;
                else if (s == "mash=0") mash = false;
            }
            int rooms = 0, runs = 0, crashes = 0, capped = 0, unknown = 0, other = 0, scenes = 0, unstarted = 0, ended = 0, forced = 0, atchecked = 0;
            long long evs = 0, tk = 0;
            std::map<std::string, int> why;
            std::vector<std::string> bad;
            for (auto& f : d.files) {
                if (f.cat != "rooms" || f.stream) continue;
                FileContent c;
                if (!analyze(d, f, c) || !c.is_room || !c.room.script_size) continue;
                ScriptImage im;
                std::string e;
                if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) continue;
                rooms++;
                std::set<std::string> probs;
                const std::vector<int> dir = script_dir_atoms(im, im.atoms);
                const std::shared_ptr<const VmFigs> rf = figs ? figs_of(c) : nullptr;   // (S188)
                for (int s = 0; s < (int)dir.size(); s++) {
                    if (dir[s] < 0) continue;
                    runs++;
                    try {
                        VmOptions o;
                        o.start_sub = s;
                        o.max_ticks = ticks;
                        o.answers = answers;
                        o.gone_setters = gone;
                        o.figs = rf;
                        o.mash = mash;
                        const RoomTimeline t = room_timeline(c.room, im, im.atoms, o);
                        if (list) {
                            std::string sc;
                            for (const VmScene& x : t.scenes) sc += strfmt(" %s:%d-%d", x.id.c_str(), x.from, x.to);
                            std::cout << strfmt("run %s %d: end %d %s; scenes%s\n", f.stem.c_str(), s, t.end, t.end_why.substr(0, t.end_why.find(':')).c_str(),
                                                sc.empty() ? " -" : sc.c_str());
                        }
                        evs += (long long)t.events.size();
                        tk += t.end + 1;
                        scenes += (int)t.scenes.size();
                        why[t.end_why.substr(0, t.end_why.find(':'))]++;
                        for (const std::string& p : t.problems) probs.insert(strfmt("sub %d: ", s) + p);
                        // the start, the middle sub, and every sub the studio did not start at tick 1 (it waited for a scene,
                        // started it anyway, never started it, or the script started it itself)
                        if (s == 0 || s == (int)dir.size() / 2 || t.sub_tick != 1) {
                            atchecked++;
                            // at(): a keyframe run forward must equal the straight run (a timeline keyed every tick)
                            VmOptions o1 = o;
                            o1.keyframe_every = 1;
                            const RoomTimeline t1 = room_timeline(c.room, im, im.atoms, o1);
                            for (int q : {0, 7, t.end / 3, t.end / 2, t.end - 1, t.end}) {
                                const VmState x = t.at(q), y = t1.at(q);
                                bool same = x.tick == y.tick && x.cam.rec == y.cam.rec && x.letterbox == y.letterbox;
                                for (int k = 0; k < kVmSections; k++)
                                    same = same && x.sec[k].alive == y.sec[k].alive && x.sec[k].shown == y.sec[k].shown && x.sec[k].gp == y.sec[k].gp &&
                                           x.sec[k].place[0] == y.sec[k].place[0] && x.sec[k].place[1] == y.sec[k].place[1] && x.sec[k].place[2] == y.sec[k].place[2] &&
                                           x.sec[k].turn[1] == y.sec[k].turn[1];
                                for (int k = 0; k < 3; k++) same = same && x.cam.eye[k] == y.cam.eye[k] && x.cam.target[k] == y.cam.target[k];
                                for (int k = 0; k < kVmActors; k++)   // (S188) its place and its pose
                                    same = same && !memcmp(x.act[k].pos, y.act[k].pos, sizeof x.act[k].pos) && x.act[k].yaw == y.act[k].yaw && x.act[k].ang == y.act[k].ang;
                                for (int k = 0; k < kVmTasks; k++) same = same && x.task[k].state == y.task[k].state && x.task[k].atom == y.task[k].atom;
                                if (!same) { probs.insert(strfmt("sub %d: at(%d) from a keyframe differs from the straight run", s, q)); break; }
                            }
                            if (t1.events.size() != t.events.size()) probs.insert(strfmt("sub %d: keyframe spacing changed the events", s));
                            std::vector<int> src;
                            const std::vector<MTri> tr = room_tris_vm(c, t, t.at(t.end), &src);
                            if (src.size() != tr.size()) probs.insert("room_tris_vm: src size differs");
                        }
                    } catch (const std::exception& x) {
                        crashes++;
                        probs.insert(strfmt("sub %d: CRASH %s", s, x.what()));
                    }
                }
                for (const std::string& p : probs) {
                    if (p.find("commands in one tick") != std::string::npos) capped++;
                    else if (p.find("unknown opcode") != std::string::npos) unknown++;
                    else if (p.find("the studio did not start") != std::string::npos) unstarted++;
                    else if (p.find("(started by the studio in task") != std::string::npos) ended++;
                    else if (p.find("the studio started it at tick") != std::string::npos) forced++;
                    else if (p.find("CRASH") == std::string::npos) other++;
                }
                if (!probs.empty()) {
                    std::string l = f.stem + ":";
                    int n = 0;
                    for (const std::string& p : probs)
                        if (n++ < 6) l += " [" + p + "]";
                    if (probs.size() > 6) l += strfmt(" (+%d more)", (int)probs.size() - 6);
                    bad.push_back(l);
                }
            }
            std::cout << strfmt("rooms %d, runs %d (the start and every sub, %d ticks at most), ticks run %lld, events %lld, scenes %d\n", rooms, runs, ticks, tk, evs, scenes);
            std::cout << strfmt("crashes %d, command cap hit %d, unknown opcode %d, other problems %d\n", crashes, capped, unknown, other);
            std::cout << strfmt("the sub: not started by the last tick %d, ended by the room's own FORK / KILL %d, started anyway over a scene %d\n",
                                unstarted, ended, forced);
            std::cout << strfmt("at() checked against a timeline keyed every tick: %d runs\n", atchecked);
            std::cout << "end:";
            for (auto& w : why) std::cout << strfmt(" %s %d;", w.first.c_str(), w.second);
            std::cout << "\nrooms with problems " << bad.size() << "\n";
            for (const std::string& l : bad) std::cout << "  " << l << "\n";
            return crashes ? 1 : 0;
        }
        // positional [sub] [ticks] [out.json]; named (anywhere after the room): flag=B/b[,B/b..] (set at the start, e.g. a story
        // flag the room start tests), rec=N (the start camera record), slot=N (VmOptions::start_slot), ext=N (ext_wait),
        // raise=B/b@T[,..] (VmOptions::raise_at), answers=0 / gone=0 (S84: VmOptions::answers, gone_setters off - as before S84);
        // 03.12.2026 (S101) story=1: a sub's run as Display's census runs it - first the flags its actors need (room_sub_flags),
        // then, when the run does not show the sub's own cutscene, its story moment (room_sub_moment); the flags the run tested
        // 03.12.2026 (S102) model=1: the game's room model tick by tick (VmOptions::model, Page through's Always): when it takes a
        // place from the table (VmSection::taken) or has it built at the room's zero (::built), and when it lets it go
        // 10.12.2026 (S122) door=S0EDC: the door scene of that FOLLOWER line (VmOptions::door_scene), as Display's list plays it
        VmOptions o;
        std::vector<std::string> pos;
        std::string opts;
        // 23.12.2026 (S188) by=N: a run of routine N that comes to the sub (VmOptions::by); mash=0: no button presses (0x47); figs=0:
        // no figures (no poses, no standing foot); path=N: actor N tick by tick - its place, facing, what it plays, its pelvis
        bool story = false, model = false, roster = false, figs = true;
        int path = -1;
        std::string from;   // (S143)
        for (int q = 4; q < argc; q++) {
            const std::string s = argv[q];
            const size_t eq = s.find('=');
            const std::string key = eq == std::string::npos ? std::string() : s.substr(0, eq), val = eq == std::string::npos ? std::string() : s.substr(eq + 1);
            auto each = [&](const std::function<void(int, int, int)>& fn) {   // "B/b" or "B/b@T", comma separated
                size_t p = 0;
                while (p <= val.size()) {
                    const size_t c = std::min(val.find(',', p), val.size());
                    const std::string it = val.substr(p, c - p);
                    int bank = -1, bit = -1, at = -1;
                    if (sscanf(it.c_str(), "%d/%d@%d", &bank, &bit, &at) >= 2 && bank >= 0 && bit >= 0) fn(bank, bit, at);
                    p = c + 1;
                }
            };
            if (key == "flag" || key == "flags") each([&](int bank, int bit, int) { o.flags[bank * 1000 + bit] = true; opts += strfmt(" flag %d/%d", bank, bit); });
            else if (key == "raise") each([&](int bank, int bit, int at) { if (at >= 0) { o.raise_at[bank * 1000 + bit] = at; opts += strfmt(" raise %d/%d at %d", bank, bit, at); } });
            else if (key == "rec") { o.start_rec = atoi(val.c_str()); opts += strfmt(" camera record %d", o.start_rec); }
            else if (key == "slot") { o.start_slot = atoi(val.c_str()); opts += strfmt(" slot %d", o.start_slot); }
            else if (key == "ext") { o.ext_wait = std::max(1, atoi(val.c_str())); opts += strfmt(" ext_wait %d", o.ext_wait); }
            else if (key == "answers") { o.answers = atoi(val.c_str()) != 0; opts += strfmt(" answers %d", (int)o.answers); }   // (S84)
            else if (key == "gone") { o.gone_setters = atoi(val.c_str()) != 0; opts += strfmt(" gone_setters %d", (int)o.gone_setters); }
            else if (key == "story") { story = atoi(val.c_str()) != 0; opts += strfmt(" story %d", (int)story); }   // (S101)
            else if (key == "model") { model = atoi(val.c_str()) != 0; opts += strfmt(" model %d", (int)model); }   // (S102)
            else if (key == "door") { o.door_scene = val; opts += " door scene " + val; }   // (S122)
            else if (key == "from") { from = upper(val); opts += " from " + from; }   // (S143)
            else if (key == "by") { o.by = atoi(val.c_str()); opts += strfmt(" by %d", o.by); }   // (S188)
            else if (key == "mash") { o.mash = atoi(val.c_str()) != 0; opts += strfmt(" mash %d", (int)o.mash); }
            else if (key == "figs") { figs = atoi(val.c_str()) != 0; opts += strfmt(" figs %d", (int)figs); }
            else if (key == "path") path = atoi(val.c_str());
            else if (key == "roster") { roster = atoi(val.c_str()) != 0; opts += strfmt(" roster %d", (int)roster); }   // (S143)
            else if (key == "followers") { o.followers = atoi(val.c_str()) != 0; opts += strfmt(" followers %d", (int)o.followers); }   // (S143)
            else pos.push_back(s);
        }
        const int sub = pos.size() > 0 ? atoi(pos[0].c_str()) : 0;
        const int ticks = pos.size() > 1 ? std::max(1, atoi(pos[1].c_str())) : 3600;
        const std::string out = pos.size() > 2 ? pos[2] : std::string();
        const DiscFile* f = d.find(room + ".DAT");
        FileContent c;
        if (!f || !analyze(d, *f, c) || !c.is_room || !c.room.script_size) { std::cerr << "not a room with a script\n"; return 1; }
        ScriptImage im;
        std::string e;
        if (!script_decompose(c.blocks[c.room_block].data, c.room, im, e)) { std::cerr << e << "\n"; return 1; }
        o.start_sub = sub;
        o.max_ticks = ticks;
        // 15.12.2026 (S143) from=ST103 | auto: Regina comes in through that room's door (auto: the studio's, vm_entry_pick) - the
        // doors of every room of the disc that lead here, the camera that holds her there (phase 0); roster=1 (and any from=): the
        // stage's roster (its first version) and the room block, ROSTER_DINO as the game; followers=1: every FOLLOWER line puts its
        // dinosaur in (as before S143)
        if (figs) o.figs = figs_of(c);   // (S188)
        if (!from.empty() || roster) {
            o.roster = roster_of(room);
            o.block = std::make_shared<const Bytes>(c.blocks[c.room_block].data);
            opts += o.roster ? " - the stage's roster read" : " - no roster";
        }
        if (!from.empty()) {
            const std::vector<VmDoorIn> doors = doors_into(room);
            int di = -1;
            if (from == "AUTO") di = vm_entry_pick(im.atoms, sub, o.door_scene, room[2] - '0', doors);
            else
                for (size_t q = 0; q < doors.size() && di < 0; q++)
                    if (doors[q].stem == from) di = (int)q;
            std::string dl;
            for (size_t q = 0; q < doors.size(); q++)
                dl += strfmt(" %s%s(%d %d %d%s)", (int)q == di ? "*" : "", doors[q].stem.c_str(), doors[q].x, doors[q].y, doors[q].z, doors[q].locked ? " locked" : "");
            if (di >= 0) {
                const int zr = vm_rec_at(c.room.cameras, doors[di].x, doors[di].z, std::clamp((int)std::lround(-doors[di].y / 425.0), 0, 255), 0);
                vm_enter(o, doors[di], c.room.cameras, 0);
                opts += strfmt(" - in from %s at %d %d %d turn %d, camera record %d%s", doors[di].stem.c_str(), doors[di].x, doors[di].y, doors[di].z,
                               doors[di].rot, o.start_rec, zr < 0 ? " (none holds her there: the start's)" : "");
            } else
                opts += " - no such door in";
            opts += "; doors in:" + (dl.empty() ? std::string(" none") : dl);
        }
        std::string told;   // (S101) what story=1 set
        if (story && sub > 0) {
            std::string w;
            if (room_sub_flags(im, im.atoms, sub, o.flags, o.flags, &w) && !w.empty()) told += " its actors: " + w + ";";
            const auto t0 = std::chrono::steady_clock::now();
            int runs = 0;
            std::string mw;
            const bool got = room_sub_moment(c.room, im, im.atoms, o, o.flags, &mw, nullptr, 48, &runs);
            told += strfmt(" story moment: %s (%d runs, %d ms)", got ? mw.c_str() : "none", runs,
                           (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
        }
        o.model = model;   // (S102) the story moment's runs above without it
        const RoomTimeline t = room_timeline(c.room, im, im.atoms, o);
        std::cout << strfmt("%s sub %d: ticks %d, end: %s; events %d, changes %d, scenes %d\n", room.c_str(), sub, t.end + 1, t.end_why.c_str(),
                            (int)t.events.size(), (int)t.changes.size(), (int)t.scenes.size());
        if (!opts.empty()) std::cout << "  options:" << opts << "\n";
        if (!told.empty()) std::cout << "  story:" << told << "\n";
        if (!t.asked.empty()) {   // (S101)
            std::string a;
            for (int k : t.asked) a += strfmt(" %d/%d", k / 1000, k % 1000);
            std::cout << "  tested, not set:" << a << "\n";
        }
        std::cout << (t.sub_tick >= 0 ? strfmt("  sub %d runs from tick %d in task %d%s\n", sub, t.sub_tick, t.sub_task,
                                               t.sub_script ? " (it came in the game's own way)" : "")
                                      : strfmt("  sub %d never started\n", sub));
        if (!t.go_flags.empty()) {   // 13.11.2026 (S54)
            std::string g;
            for (auto& f : t.go_flags) g += strfmt(" %d/%d (task %d)", f.second / 1000, f.second % 1000, f.first);
            std::cout << "  go on - the game sets:" << g << "\n";
        }
        for (const VmScene& s : t.scenes)
            std::cout << strfmt("  scene %s: task %d sub %d, ticks %d..%d (%s)\n", s.id.c_str(), s.task, s.sub, s.from, s.to, s.why.c_str());
        {   // (S188) the routines it ran: how each began, in which scene; the button presses
            std::string g;
            for (const auto& kv : t.ran)
                g += strfmt(" %d(%s t%d @%d%s)", kv.first, kv.second.how == 1 ? "fork" : kv.second.how == 5 ? "goes on" : kv.second.how == 15 ? "call" : "start",
                            kv.second.task, kv.second.tick, kv.second.scene >= 0 ? (" " + t.scenes[kv.second.scene].id).c_str() : "");
            std::cout << "  ran:" << g << "\n";
            if (t.mash) std::cout << strfmt("  counts button presses: %s\n", o.mash ? "one every 2 ticks here" : "none here");
        }
        if (path >= 0 && path < kVmActors) {
            std::string l;
            for (int tk = 0; tk <= t.end; tk++) {
                const VmState s = t.at(tk);
                const VmActor& a = s.act[path];
                std::string now = strfmt(" %.0f %.0f %.0f yaw %d play %d motion %X body %.0f %.0f %.0f%s", a.pos[0], a.pos[1], a.pos[2], a.yaw, a.play, (uint32_t)a.motion,
                                         a.body[0], a.body[1], a.body[2], a.shown ? "" : " hidden");
                if (now != l) std::cout << strfmt("path %d %4d%s\n", path, tk, now.c_str());
                l = now;
            }
        }
        std::string ss;
        for (int s : room_scene_subs(im, im.atoms)) ss += strfmt(" %d", s);
        std::cout << "  scene subs (static):" << (ss.empty() ? " none" : ss) << "\n";
        for (const std::string& p : t.problems) std::cout << "  problem: " << p << "\n";
        for (const std::string& l : room_vm_golden(room, sub, c.room, im, im.atoms)) std::cout << "  " << l << "\n";
        for (const VmEvent& v : t.events)
            std::cout << strfmt("%5d%s t%d %s %02X %s\n", v.tick, v.estimated ? "~" : " ", v.task, place(v.at).c_str(), v.op, v.text.c_str());
        if (model) {   // (S102) the model's places of the room's own sections (type 0, hung on nothing), as Page through's Always reads them
            std::cout << (t.end >= 0 && t.at(0).model ? "model: on\n" : "model: off (the script does not assemble here)\n");
            if (!t.model_note.empty()) std::cout << "  " << t.model_note << "\n";   // (S102, the fifth round) md_group_ok
            std::map<int, std::pair<uint32_t, int>> was;   // slot -> group, 1 taken | 2 built | let << 2
            static const char* const lets[] = {"", "the game blinks it", "moved away, or its slot taken or destroyed by an event",
                                               "turned at its place", "its slot swapped", "two versions of one place"};
            for (int tk = 0; tk <= t.end; tk++) {
                const VmState s = t.at(tk);
                if (!s.model) break;
                std::string l;
                for (int k = 0; k < kVmSections; k++) {
                    const VmSection& x = s.sec[k];
                    const bool own = x.alive && x.type == 0 && x.parent_cat == 0;
                    const std::pair<uint32_t, int> now(own ? x.gp : 0u, own ? (x.taken ? 1 : 0) | (x.built ? 2 : 0) | (x.let << 2) : 0);
                    auto it = was.find(k);
                    const std::pair<uint32_t, int> old = it != was.end() ? it->second : std::pair<uint32_t, int>(0u, 0);
                    if (now == old) continue;
                    was[k] = now;
                    if (!now.second && !old.second) continue;
                    l += strfmt(" %d:%06X", k, now.first ? now.first : old.first);
                    if (now.first != old.first && old.first && old.second) l += strfmt(" (was %06X)", old.first);
                    if ((now.second ^ old.second) & 1) l += (now.second & 1) ? " taken+" : " taken-";
                    if ((now.second ^ old.second) & 2) l += (now.second & 2) ? " built+" : " built-";
                    if (((now.second ^ old.second) >> 2) && (now.second >> 2) >= 1 && (now.second >> 2) <= 5)
                        l += strfmt(" (let go: %s)", lets[now.second >> 2]);
                    if (now.second && !(x.shown && x.sort_mode < 4)) l += " (hidden)";
                }
                if (!l.empty()) std::cout << strfmt("  model %5d:%s\n", tk, l.c_str());
            }
        }
        if (!out.empty()) {
            std::string j = "{\"events\":[";
            for (size_t q = 0; q < t.events.size(); q++) {
                const VmEvent& v = t.events[q];
                j += strfmt("%s{\"tick\":%d,\"task\":%d,\"at\":%lld,\"op\":%d,\"kind\":%d,\"slot\":%d,\"gp_old\":%u,\"gp_new\":%u,\"visible\":%s,\"estimated\":%s,\"text\":",
                            q ? "," : "", v.tick, v.task, (long long)v.at, v.op, (int)v.kind, v.slot, v.gp_old, v.gp_new, v.visible ? "true" : "false",
                            v.estimated ? "true" : "false") + jstr(v.text) + "}";
            }
            j += "],\"scenes\":[";
            for (size_t q = 0; q < t.scenes.size(); q++) {
                const VmScene& s = t.scenes[q];
                j += strfmt("%s{\"id\":%s,\"task\":%d,\"sub\":%d,\"at\":%lld,\"from\":%d,\"to\":%d,\"why\":%s}", q ? "," : "", jstr(s.id).c_str(), s.task, s.sub,
                            (long long)s.at, s.from, s.to, jstr(s.why).c_str());
            }
            j += "],\"changes\":[";
            for (size_t q = 0; q < t.changes.size(); q++) j += strfmt("%s%d", q ? "," : "", t.changes[q]);
            j += strfmt("],\"end\":%d,\"end_why\":", t.end) + jstr(t.end_why) + ",\"states\":[";
            for (size_t q = 0; q < t.changes.size(); q++) {
                const VmState s = t.at(t.changes[q]);
                j += strfmt("%s{\"tick\":%d,\"sections\":[", q ? "," : "", s.tick);
                bool first = true;
                for (int k = 0; k < kVmSections; k++) {
                    const VmSection& x = s.sec[k];
                    if (!x.alive) continue;
                    j += strfmt("%s{\"k\":%d,\"gp\":\"%06X\",\"shown\":%s,\"place\":[%d,%d,%d],\"turn\":[%d,%d,%d],\"parent\":%d,\"type\":%d,\"order\":%d}", first ? "" : ",", k, x.gp,
                                x.shown && x.sort_mode < 4 ? "true" : "false", x.place[0], x.place[1], x.place[2], x.turn[0], x.turn[1], x.turn[2], x.parent, x.type, x.sort_slot);
                    first = false;
                }
                j += "],\"lamps\":[";   // 25.12.2026 (S193): the game's lamps that moved
                bool lf = true;
                for (size_t n = 0; n < s.lamps.size(); n++)
                    if (s.lamps[n].moved) {
                        j += strfmt("%s[%d,%d,%d,%d]", lf ? "" : ",", (int)n, s.lamps[n].pos[0], s.lamps[n].pos[1], s.lamps[n].pos[2]);
                        lf = false;
                    }
                j += strfmt("],\"cam\":{\"rec\":%d,\"eye\":[%.0f,%.0f,%.0f],\"target\":[%.0f,%.0f,%.0f],\"scripted\":%s}}", s.cam.rec, s.cam.eye[0], s.cam.eye[1], s.cam.eye[2],
                            s.cam.target[0], s.cam.target[1], s.cam.target[2], s.cam.scripted ? "true" : "false");
            }
            j += "]}\n";
            if (!write_text(u8path(out.c_str()), j)) { std::cerr << "cannot write " << out << "\n"; return 1; }
        }
    } else if (cmd == "scriptshift" || cmd == "scripttxt") {
        // scriptshift <образ> <ИМЯ> <out.DAT> [каждая N-я]: проверка перекладчика в игре — после каждой N-й команды пустая
        // 0x0D (всё за ней съезжает); scripttxt <образ> <ИМЯ> <out.txt>: текст скрипта для правки
        if (argc < 5) return usage();
        const DiscFile* f = d.find(upper(argv[3]) + ".DAT");
        FileContent c;
        if (!f || !analyze(d, *f, c) || !c.is_room) { std::cerr << "not a room\n"; return 1; }
        Bytes blk = c.blocks[c.room_block].data;
        ScriptImage im;
        std::string e;
        if (!script_decompose(blk, c.room, im, e)) { std::cerr << e << "\n"; return 1; }
        if (cmd == "scripttxt") { write_text(u8path(argv[4]), script_to_text(im, f->stem)); return 0; }
        const int every = argc > 5 ? atoi(argv[5]) : 5;
        std::vector<ScriptAtom> at;
        int n = 0, ins = 0;
        for (auto& a : im.atoms) {
            at.push_back(a);
            if (a.kind == ScriptAtom::OP && ++n % every == 0 && a.b[0] != 0x04 && a.b[0] != 0x05 && a.b[0] != 0x10 && a.b[0] != 0x11 &&
                a.b[0] != 0x0C && !(a.b[0] == 0x0E && a.b[1] == 0)) {
                ScriptAtom nop;
                nop.kind = ScriptAtom::OP;
                nop.b = {0x0D, 0, 0, 0};
                at.push_back(nop);
                ins++;
            }
        }
        Bytes sec;
        std::vector<std::string> notes;
        if (!script_assemble(im, at, sec, e) || !script_install(blk, 0x80100000, c.room, sec, 0x5D000, notes, e)) { std::cerr << e << "\n"; return 1; }
        Bytes raw, file;
        d.read_file(*f, raw);
        if (!rebuild_container(raw, c.ents, c.blocks[c.room_block].entry, blk, f->nsec * 2048u, file, e)) { std::cerr << e << "\n"; return 1; }
        write_file(u8path(argv[4]), file.data(), file.size());
        std::cout << f->stem << ": inserted " << ins << " empty commands, script " << c.room.script_size << " -> " << sec.size() << " bytes\n";
        for (auto& x : notes) std::cout << "  " << x << "\n";
    } else if (cmd == "roomjson") {
        // roomjson <образ> <файл .DAT> <папка>: данные комнаты из файла (например, собранного в mods) — для сверки
        if (argc < 5) return usage();
        Bytes raw;
        if (!read_file(u8path(argv[3]), raw)) { std::cerr << "cannot read " << argv[3] << "\n"; return 1; }
        const DiscFile* f = d.find(upper(path_u8(u8path(argv[3]).filename())));
        if (!f) { std::cerr << "no disc file of that name\n"; return 1; }
        FileContent c;
        if (!analyze_raw(d, *f, raw, c) || !c.is_room) { std::cerr << "not a room file\n"; return 1; }
        write_room_json(u8path(argv[4]), c);
        int ntri = 0;
        for (auto& m : c.meshes) ntri += (int)m.tris.size();
        std::cout << "room " << f->stem << ": mesh tris " << ntri << ", models " << c.actors.size() << ", texts " << c.room.strings.size()
                  << ", cameras " << c.room.cameras.size() << ", file " << raw.size() << " bytes (room for " << f->nsec * 2048u << ")\n";
    } else if (cmd == "strpng") {
        // strpng <образ> <ИМЯ.STR> <кадр> <out.png>: один кадр ролика — проверка декодера
        if (argc < 6) return usage();
        const DiscFile* f = d.find(upper(argv[3]));
        if (!f) { std::cerr << "no such file\n"; return 1; }
        auto frames = str_scan(d, *f);
        int k = atoi(argv[4]);
        if (k < 0 || k >= (int)frames.size()) { std::cerr << "frames: " << frames.size() << "\n"; return 1; }
        std::vector<uint32_t> px;
        bool ok = str_decode(d, frames[k], px);
        if (!px.empty()) write_png(u8path(argv[5]), frames[k].w, frames[k].h, px.data());
        std::cout << "frames " << frames.size() << ", frame " << frames[k].number << " " << frames[k].w << "x" << frames[k].h
                  << " decoded " << (ok ? "ok" : "FAILED") << "\n";
    } else if (cmd == "vram") {
        // vram <образ> <ИМЯ.DAT> <out.bin>: видеопамять файла 1024x512x16 (как её видит приложение) — сверка с игрой
        if (argc < 5) return usage();
        const DiscFile* f = d.find(upper(argv[3]));
        if (!f) { std::cerr << "no such file\n"; return 1; }
        FileContent c;
        if (!analyze(d, *f, c)) { std::cerr << "cannot read\n"; return 1; }
        FILE* o = fopen(argv[4], "wb");
        if (!o) return 1;
        fwrite(c.vram.px.data(), 2, c.vram.px.size(), o);
        fclose(o);
        std::cout << "uploads " << c.uploads.size() << "\n";
        for (auto& u : c.uploads) std::cout << u.x << "," << u.y << " " << u.w << "x" << u.h << "\n";
    } else if (cmd == "vramuse") {
        // vramuse <image>: every video memory upload of every file of the disc - "<FILE> <cat> <type> x y w h" (06.10.2026: where
        // the game never puts pictures - room for the pictures of an enemy of another room)
        int n = 0;
        for (auto& f : d.files) {
            if (f.stream) continue;
            FileContent c;
            if (!analyze(d, f, c)) continue;
            for (auto& u : c.uploads) {
                std::cout << strfmt("%s %s %d %d %d %d %d\n", f.name.c_str(), f.cat.empty() ? "-" : f.cat.c_str(), u.type, u.x, u.y, u.w, u.h);
                n++;
            }
        }
        std::cout << n << " uploads\n";
    } else if (cmd == "blocks") {
        // blocks <образ> <ИМЯ.DAT> <папка>: распакованные блоки RAM файла — <адрес>.bin (сверка с памятью игры)
        if (argc < 5) return usage();
        const DiscFile* f = d.find(upper(argv[3]));
        if (!f) { std::cerr << "no such file\n"; return 1; }
        FileContent c;
        if (!analyze(d, *f, c)) { std::cerr << "cannot read\n"; return 1; }
        std::error_code ec;
        fs::create_directories(u8path(argv[4]), ec);
        for (auto& b : c.blocks) {
            write_file(u8path(argv[4]) / u8path(strfmt("%08X.bin", b.dest)), b.data.data(), b.data.size());
            std::cout << strfmt("%08X %u", b.dest, (unsigned)b.data.size()) << "\n";
        }
        for (auto& a : c.actors)
            std::cout << "actor " << actor_export_name(c, a) << " block " << strfmt("%08X", a.block_dest) << " verts "
                      << strfmt("+%X", a.model.vert_off) << " n " << a.model.nv_disk << "\n";
    } else if (cmd == "stepsounds") {
        // 08.11.2026 (S16, D6): stepsounds <image> <out folder> - each room's footstep materials: the zones of each, the sample each
        // foot plays (fnv of its PCM) -> stepsounds.csv, one WAV per sample (names the materials by the sound, not the number)
        if (argc < 4) return usage();
        const fs::path out = u8path(argv[3]);
        std::error_code ec;
        fs::create_directories(out, ec);
        std::string csv = "room,material,zones,foot,sound,slot,program,tone,bank,sample,fnv,frames,rate\n";
        std::map<uint32_t, std::string> users;
        std::set<uint32_t> written;
        int rooms = 0;
        for (auto& f : d.files) {
            if (f.cat != "rooms" || f.stream) continue;
            FileContent c;
            if (!analyze(d, f, c) || !c.is_room) continue;
            rooms++;
            int per[256] = {};
            for (const TriggerRec& t : c.room.triggers) per[t.raw[17]]++;
            for (int m = 0; m < 8; m++)
                for (int foot = 0; foot < 2; foot++) {
                    const StepSound ss = step_sound(c, m, foot);
                    if (!ss.why.empty()) {
                        csv += strfmt("%s,%d,%d,%d,%02X,,,,,,none,,\n", f.stem.c_str(), m, per[m], foot, ss.id);
                        continue;
                    }
                    const VabSample& smp = c.banks[ss.bank].vab.samples[ss.sample];
                    const uint32_t h = fnv1a32((const uint8_t*)smp.pcm.data(), smp.pcm.size() * 2);
                    const int rate = sample_rate_for(smp, true);
                    csv += strfmt("%s,%d,%d,%d,%02X,%d,%d,%d,%s,%d,%08X,%d,%d\n", f.stem.c_str(), m, per[m], foot, ss.id, ss.slot, ss.prog, ss.tone,
                                  c.banks[ss.bank].name.c_str(), ss.sample, h, (int)smp.pcm.size(), rate);
                    users[h] += strfmt(" %s/%d%s", f.stem.c_str(), m, per[m] ? strfmt("(%d)", per[m]).c_str() : "");
                    if (written.insert(h).second) write_wav(out / u8path(strfmt("%08X.wav", h)), smp.pcm.data(), smp.pcm.size(), 1, rate);
                }
        }
        write_text(out / "stepsounds.csv", csv);
        for (auto& [h, u] : users) std::cout << strfmt("%08X:%s\n", h, u.c_str());
        std::cout << strfmt("%d rooms, %d samples\n", rooms, (int)written.size());
    } else if (cmd == "species") {
        // species <image>: enemy kinds of the game for the enemy drop-down (06.10.2026) - the source room, addresses, motions
        Library lib;
        lib.build(d);
        for (auto& s : lib.species)
            std::cout << strfmt("%-6s kind %2d %-15s variant %2d actor %-16s model %08X motions %08X (%d) ai %d hp %d\n", s.f->stem.c_str(),
                                s.kind, s.kind_name.c_str(), s.variant, s.actor.c_str(), s.model, s.motions, s.nmot, s.ai, s.hp);
        std::cout << lib.species.size() << " kinds\n";
    } else if (cmd == "itemtable") {
        // itemtable <image>: the program's item table (01.11.2026: the groups of Add here, placement.h item_group)
        const json t = exe_items_json();
        for (auto& e : t["items"])
            std::cout << strfmt("%3d  a %5d  b %3d  class %3d  group %-8s %s\n", e["id"].get<int>(), e["a"].get<int>(), e["b"].get<int>(),
                                e["class"].get<int>(), item_group_name(item_group(e["id"].get<int>())), e["name"].get<std::string>().c_str());
    } else if (cmd == "packsize") {
        // packsize <image> <NAME.DAT>: packed blocks - size on the disc, sectors, our re-pack (06.10.2026: room fits)
        if (argc < 4) return usage();
        const DiscFile* f = d.find(upper(argv[3]));
        Bytes raw;
        if (!f || !d.read_file(*f, raw)) { std::cerr << "no such file\n"; return 1; }
        for (auto& e : parse_container(raw)) {
            if (e.type != 7 && e.type != 8) continue;
            Bytes plain;
            if (!lzss_decode(&raw[e.offset], e.size, plain)) { std::cout << "decode failed\n"; continue; }
            Bytes re = lzss_encode(plain.data(), plain.size());
            std::cout << strfmt("type %u dest %08X plain %u disc %u (%u sectors, room %u) ours %u (%+d)\n", e.type, e.dest,
                                (unsigned)plain.size(), e.size, (e.size + 2047u) / 2048u, ((e.size + 2047u) / 2048u) * 2048u,
                                (unsigned)re.size(), (int)re.size() - (int)e.size);
        }
    } else if (cmd == "mp4info") {
        // mp4info <образ> <файл.mp4>: размер кадра, длительность, число кадров (проверка выгрузки)
        if (argc < 4) return usage();
        int w = 0, h = 0, n = 0;
        double sec = 0;
        std::string e;
        bool ok = read_mp4_info(u8path(argv[3]), w, h, sec, n, e);
        std::cout << "mp4 " << (ok ? "ok" : "FAILED " + e) << ": " << w << "x" << h << ", " << sec << " s, frames " << n << "\n";
    } else if (cmd == "selftest") {
        int bad = 0, nblk = 0;
        uint64_t orig_sz = 0, our_sz = 0;
        int rooms = 0, coll_ok = 0, coll_bad = 0, texts = 0, text_bad = 0, models = 0, motions = 0, samples = 0;
        int cb_ok = 0, cb_bad = 0, cb_set = 0, cb_del = 0, cb_add = 0;   // 08.11.2026 (R8): the collision bake there and back
        uint32_t max_room = 0;
        for (auto& f : d.files) {
            if (f.cat.empty() || f.stream) continue;
            Bytes raw;
            if (!d.read_file(f, raw)) continue;
            auto ents = parse_container(raw);
            for (auto& e : ents) {
                if (e.type != 7 && e.type != 8) continue;
                Bytes plain, re, back;
                if (!lzss_decode(&raw[e.offset], e.size, plain)) { bad++; std::cout << "decode failed: " << f.name << "\n"; continue; }
                re = lzss_encode(plain.data(), plain.size());
                if (!lzss_decode(re.data(), re.size(), back) || back != plain) { bad++; std::cout << "roundtrip failed: " << f.name << "\n"; }
                nblk++;
                orig_sz += e.size;
                our_sz += re.size();
            }
            if (f.cat == "rooms") {
                FileContent c;
                analyze(d, f, c);
                models += (int)c.actors.size();
                for (auto& s : c.motion_sets) motions += (int)s.motions.size();
                for (auto& b : c.banks) samples += (int)b.vab.samples.size();
                if (!c.is_room) continue;
                rooms++;
                const Bytes& blk = c.blocks[c.room_block].data;
                max_room = std::max<uint32_t>(max_room, (uint32_t)blk.size());
                if (c.room.coll.ok) {
                    Bytes sec = build_collision(c.room.coll);
                    bool same = sec.size() == c.room.coll.size && memcmp(sec.data(), &blk[c.room.coll.off], sec.size()) == 0;
                    if (same) coll_ok++;
                    else {
                        coll_bad++;
                        if (coll_bad <= 5) std::cout << "collision rebuild differs: " << f.name << " (" << sec.size() << " vs " << c.room.coll.size << ")\n";
                    }
                    // 08.11.2026 (R8): the collision bake there and back - with no edits (an empty file), then with edits as the studio
                    // makes them (records changed, deleted, added at the end of a row): baked, read back as text, applied as the game would
                    const Collision& d0 = c.room.coll;
                    Collision ed = d0;
                    uint32_t s = fnv1a32((const uint8_t*)f.name.data(), f.name.size());
                    auto rnd = [&]() { s = s * 1664525u + 1013904223u; return s >> 8; };
                    for (int r = 0; r < 17 && r < (int)ed.floors.size() && r < (int)ed.walls.size(); r++) {
                        auto& F = ed.floors[r];
                        auto& W = ed.walls[r];
                        if (!F.empty() && rnd() % 3 == 0) F[rnd() % F.size()].x += 25;
                        if (!F.empty() && rnd() % 4 == 0) F.erase(F.begin() + rnd() % F.size());
                        if (!F.empty() && rnd() % 6 == 0) F[rnd() % F.size()].h[rnd() % 4] -= 100;
                        if (rnd() % 5 == 0) {
                            FloorRec n{};
                            n.x = 100; n.z = -200; n.sx = 500; n.sz = 600;
                            for (int k = 0; k < 4; k++) n.h[k] = (int16_t)(-425 * r);
                            F.push_back(n);
                        }
                        if (!W.empty() && rnd() % 3 == 0) W[rnd() % W.size()].sz += 40;
                        if (!W.empty() && rnd() % 4 == 0) W.erase(W.begin() + rnd() % W.size());
                        if (rnd() % 5 == 0) {
                            WallRec n{};
                            n.x = 300; n.z = 300; n.sx = 200; n.sz = 50; n.lvl_lo = n.lvl_hi = (uint8_t)r;
                            W.push_back(n);
                        }
                    }
                    auto trip = [&](const Collision& e2, bool none) {
                        const json b = json::parse(collision_bake(room_st(f.stem), d0, e2, "").dump(1));
                        for (const char* k : {"floors", "walls"})
                            for (const json& x : b.at(k)) (x.count("set") ? cb_set : x.count("del") ? cb_del : cb_add)++;
                        Collision back;
                        std::string err;
                        const bool ok = collision_bake_apply(d0, b, back, err) && collision_same(back, e2) && (!none || (b.at("floors").empty() && b.at("walls").empty()));
                        if (!ok && cb_bad < 5) std::cout << "collision bake there and back differs: " << f.name << (none ? " (no edits)" : "") << " " << err << "\n";
                        return ok;
                    };
                    const bool t0 = trip(d0, true), t1 = trip(ed, false);
                    if (t0 && t1) cb_ok++;
                    else cb_bad++;
                }
                for (auto& s : c.room.strings) {
                    std::vector<uint16_t> codes;
                    std::string e;
                    texts++;
                    if (!encode_text(s.text, codes, e) || codes != s.codes) {
                        text_bad++;
                        if (text_bad <= 5) std::cout << "text roundtrip differs: " << f.name << ": " << s.text.substr(0, 60) << " (" << e << ")\n";
                    }
                }
            } else {
                FileContent c;
                analyze(d, f, c);
                models += (int)c.actors.size();
                for (auto& s : c.motion_sets) motions += (int)s.motions.size();
                for (auto& b : c.banks) samples += (int)b.vab.samples.size();
            }
        }
        std::cout << strfmt("LZSS: %d blocks, roundtrip failures %d, game %llu bytes, ours %llu bytes (%.1f%%)\n", nblk, bad,
                            (unsigned long long)orig_sz, (unsigned long long)our_sz, orig_sz ? 100.0 * our_sz / orig_sz : 0.0);
        std::cout << strfmt("rooms %d (largest block %u bytes), collision byte-exact %d, differs %d\n", rooms, max_room, coll_ok, coll_bad);
        std::cout << strfmt("collision bake there and back %d, differs %d (edits: set %d, del %d, add %d)\n", cb_ok, cb_bad, cb_set, cb_del, cb_add);
        std::cout << strfmt("texts %d, roundtrip differs %d\n", texts, text_bad);
        std::cout << strfmt("models %d, motions %d, sound samples %d\n", models, motions, samples);
        if (bad || coll_bad || text_bad || cb_bad) return 1;
    } else {
        return usage();
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "done in " << ms << " ms\n";
    return 0;
}

// 31.10.2026: paths in any letters - the arguments as Windows has them (UTF-16) into UTF-8; char** of main is in the system's
// code page, a name in other letters came as "???"
int wmain(int argc, wchar_t** wargv) {
    std::vector<std::string> a;
    for (int i = 0; i < argc; i++) a.push_back(path_u8(fs::path(wargv[i])));
    std::vector<char*> av;
    for (auto& s : a) av.push_back(&s[0]);
    av.push_back(nullptr);
    return main_u8(argc, av.data());
}
