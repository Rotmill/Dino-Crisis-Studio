// The cheat packages (02.11.2026): see cheatpacks.h. The formats are agreed with the game (CHEATS_SPEC.md: "index.txt of the
// heroes", "the build in the studio - a hero" and the player's decisions 02.11 night); what they leave open is decided here
// and said in the pack's index.txt.
#include "cheatpacks.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "cheats.h"
#include "export.h"
#include "hero_walks.h"

namespace dc {

namespace {

// 02.11.2026: the places the game compares in its program in RAM before it does any cheat (dc_cheats.c s_exe_sig: the starts of
// the functions the cheats catch, the call of the creatures' moves, the sine table; of the 18 installed versions only USA v1.1
// matches them) - here in the disc's program file
struct ExeSig { uint32_t a; uint8_t n; uint8_t b[16]; };
const ExeSig kExeSig[] = {
    {0x62F94u, 16, {0xE0, 0xFF, 0xBD, 0x27, 0x18, 0x00, 0xB0, 0xAF, 0x21, 0x80, 0x80, 0x00, 0x1C, 0x00, 0xBF, 0xAF}},   // Regina's move
    {0x4A47Cu, 16, {0x00, 0x00, 0x00, 0x00, 0x09, 0xF8, 0x40, 0x00, 0x21, 0x20, 0x20, 0x02, 0x60, 0x02, 0x10, 0x26}},   // creatures' moves
    {0x77D64u, 16, {0xE8, 0xFF, 0xBD, 0x27, 0x0B, 0x80, 0x03, 0x3C, 0x10, 0x00, 0xBF, 0xAF, 0x03, 0x00, 0x82, 0x90}},   // title phases
    {0x2FAACu, 16, {0xE0, 0xFF, 0xBD, 0x27, 0x14, 0x00, 0xB1, 0xAF, 0x21, 0x88, 0x80, 0x00, 0x28, 0x00, 0x24, 0x26}},   // a raptor's move
    {0x7825Cu, 16, {0xB8, 0xFF, 0xBD, 0x27, 0x30, 0x00, 0xB2, 0xAF, 0x21, 0x90, 0x80, 0x00, 0x02, 0x80, 0x02, 0x3C}},   // costume choice
    {0x66F58u, 16, {0xD8, 0xFF, 0xBD, 0x27, 0x20, 0x00, 0xB4, 0xAF, 0x21, 0xA0, 0x80, 0x00, 0x24, 0x00, 0xBF, 0xAF}},   // new game's bag
    {0x4D294u, 16, {0xE0, 0xFF, 0xBD, 0x27, 0x10, 0x00, 0xB0, 0xAF, 0x21, 0x80, 0x80, 0x00, 0x18, 0x80, 0x05, 0x3C}},   // Regina set up
    {0xAC9A0u, 12, {0x70, 0x05, 0x0C, 0x0F, 0x76, 0x05, 0x0A, 0x0F, 0x7C, 0x05, 0x08, 0x0F}},                           // sine table
};

// cheat.play_as 1..4 (cheats_def.h: Gail, Rick, Kirk, Tom) - the catalog's character of each (library.cpp kPeople)
const char* const kFixedHero[] = {nullptr, "gail", "rick", "kirk", "tom"};
const int kFixedHeroes = 4;

// the persons' sex (the men walk and run with a man's motions, the women with Regina's) - by the catalog's people, named by
// their faces 06.10.2026 (library.cpp kPeople): "Scientist (woman)" the one woman; a person not named there - not known
struct PersonSex { const char* chr; char sex; };
const PersonSex kPersonSex[] = {{"gail", 'm'}, {"rick", 'm'}, {"kirk", 'm'}, {"tom", 'm'}, {"scientist", 'm'}, {"scientist_woman", 'f'}};

// 02.11.2026: the people's paints, looked at in the PNGs of this pack (cp_heroes): the scientist's model wears two (library.cpp:
// ST202, ST303) and the one in ST202 has blood on it - his hero is from ST303; Tom's and the woman scientist's only paint has
// blood on it - kept, said in index.txt. room - the room to take the model from (nullptr - its first room)
struct PersonPaint { const char* chr; const char* room; const char* note; };
const PersonPaint kPersonPaint[] = {
    {"scientist", "ST303", "from ST303: the paint in ST202 has blood on it"},
    {"tom", nullptr, "his only paint has blood on it"},
    {"scientist_woman", nullptr, "her only paint has blood on it"},
};

struct Person {
    int chr = -1, actor = -1;   // Library::chars, ::actors (the model taken)
    LibPlace at;                // the room it is taken from (its pictures are of that room's video memory)
    int v = 0;                  // cheat.play_as
    char sex = 0;               // 'm' / 'f', 0 - not known (m written, said so)
    std::string shown;          // the name the studio shows (Library::chars en; 1..4 - cheats_def.h)
    std::string word, dir;      // index.txt's word, the folder (and file) name
    std::string paint;          // what kPersonPaint says of its paint (index.txt), empty - nothing
};

// one word of index.txt: a space as '_', only the printable ASCII a folder name takes
std::string hero_word(const std::string& s) {
    std::string o;
    for (char ch : s) {
        const unsigned char u = (unsigned char)ch;
        if (u == ' ' || u == '_') {
            if (!o.empty() && o.back() != '_') o += '_';
            continue;
        }
        if (u < 0x21 || u > 0x7E || strchr("\\/:*?\"<>|", ch)) continue;
        o += ch;
    }
    while (!o.empty() && (o.back() == '_' || o.back() == '.')) o.pop_back();
    return o;
}

std::string lower_ascii(std::string s) {
    for (auto& ch : s)
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
    return s;
}

// the rooms a model is in: its first one, then the others in the catalog's order (each once)
std::vector<const DiscFile*> model_rooms(const LibActor& a) {
    std::vector<const DiscFile*> out{a.at.f};
    for (const LibPlace& p : a.also)
        if (p.f && std::find(out.begin(), out.end(), p.f) == out.end()) out.push_back(p.f);
    return out;
}

// the main model of a person: the one without a variant (library.cpp: not unarmed, not wounded); no such - the one in the most
// rooms, the first room's name deciding a tie
int main_model(const Library& lib, const LibChar& ch, bool& by_rooms) {
    by_rooms = false;
    for (int ai : ch.actors)
        if (lib.actors[ai].var_en.empty()) return ai;
    int best = -1;
    for (int ai : ch.actors) {
        if (best < 0) { best = ai; continue; }
        const size_t na = model_rooms(lib.actors[ai]).size(), nb = model_rooms(lib.actors[best]).size();
        if (na > nb || (na == nb && lib.actors[ai].at.f->name < lib.actors[best].at.f->name)) best = ai;
    }
    by_rooms = best >= 0;
    return best;
}

// "Gail: ST109 model 1 (also ST10D, ST10E; not ST106 model 0 - unarmed)": where the hero is from and what else there is
std::string person_note(const Library& lib, const Person& p, bool by_rooms) {
    const LibActor& a = lib.actors[p.actor];
    std::string s = strfmt("%s: %s model %d", p.shown.c_str(), p.at.f->stem.c_str(), p.at.part);
    std::string also;
    for (const DiscFile* f : model_rooms(a)) {
        if (f == p.at.f) continue;
        // the same model wears other pictures there (the catalog keeps a picture once, at the first room that shows it: known
        // when the model is taken from its first room)
        const bool other = p.at.f == a.at.f && std::any_of(a.tex.begin(), a.tex.end(), [&](const LibTex& t) { return t.f == f; });
        also += (also.empty() ? "" : ", ") + f->stem + (other ? " other pictures" : "");
    }
    std::string nots;
    for (int ai : lib.chars[p.chr].actors) {
        if (ai == p.actor) continue;
        const LibActor& o = lib.actors[ai];
        nots += strfmt("%snot %s model %d - %s", nots.empty() ? "" : ", ", o.at.f->stem.c_str(), o.at.part,
                       o.var_en.empty() ? "another model" : o.var_en.c_str());
    }
    if (!also.empty() || !nots.empty())
        s += " (" + (also.empty() ? std::string() : "also " + also) + (!also.empty() && !nots.empty() ? "; " : "") + nots + ")";
    if (by_rooms) s += "; no model without a variant: the one in the most rooms";
    if (!p.paint.empty()) s += " - " + p.paint;
    return s;
}

// "a%20b" -> "a b": a glTF's relative URI as a path (gltf.cpp rel_uri)
std::string uri_path(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else o += s[i];
    }
    return o;
}

// 02.11.2026 (cr_engineer): the files a written glTF names - its .bin and pictures - are there and not empty (write_model checks
// the .gltf only: a PNG not written, a path over Windows' 259 characters or a full disk, left a hero without pictures and the
// build without an error); why - the first one missing
bool gltf_files_ok(const fs::path& gltf, std::string& why) {
    Bytes b;
    json j;
    if (!read_file(gltf, b)) { why = "cannot read " + path_u8(gltf.filename()); return false; }
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        why = "cannot read " + path_u8(gltf.filename()) + " as glTF";
        return false;
    }
    for (const char* k : {"buffers", "images"}) {
        if (!j.contains(k) || !j[k].is_array()) continue;
        for (const json& x : j[k]) {
            const std::string u = x.value("uri", std::string());
            if (u.empty() || u.compare(0, 5, "data:") == 0) continue;
            const fs::path p = gltf.parent_path() / u8path(uri_path(u));
            std::error_code ec;
            if (fs::is_regular_file(p, ec) && fs::file_size(p, ec) > 0 && !ec) continue;
            const int len = (int)p.native().size();
            why = path_u8(p.filename()) + " not written" +
                  (len > 259 ? strfmt(" - its path is %d characters, Windows takes 259: a game folder with a shorter path", len) : std::string());
            return false;
        }
    }
    return true;
}

// play_as\ (CHEATS_SPEC.md, the player's decisions 02.11 night: "let the studio pick the models itself"): a hero for every
// person of the disc - the catalog's people (kind 1 of the spawn records, the studio's "human"), each from its main model. The
// game turns a hero's bones by Regina's motions: 15 bones with her parents (CORE) or no hero line, the reason in the report.
// index.txt written last (the game reads a pack by it). 02.11.2026 (cr_engineer): made in play_as.new next to it and put in place
// only whole (play_as -> play_as.old, play_as.new -> play_as, play_as.old removed): a cancelled build or one with an error keeps
// the pack there was, the game never reads half a pack and an index.txt never outlives its files
bool build_play_as(Disc& d, const Library& lib, const fs::path& dir, CheatPacksReport& rep, const CheatPacksProgress& progress,
                   const std::atomic<bool>* cancel) {
    std::error_code ec;
    fs::path tmp = dir, old = dir;
    tmp += ".new";
    old += ".old";
    for (const fs::path& p : {tmp, old}) {   // left by a build that stopped
        fs::remove_all(p, ec);
        if (fs::exists(p, ec)) {
            rep.errors++;
            rep.lines.push_back("play_as: cannot remove " + path_u8(p) + " (a file of it is open?) - the pack there was is kept");
            return false;
        }
    }
    fs::create_directories(tmp, ec);
    const std::string kept = fs::exists(dir / "index.txt", ec) ? "the pack there was is kept" : "nothing written";
    auto discard = [&](const std::string& why) {
        fs::remove_all(tmp, ec);
        rep.lines.push_back("play_as: " + why + " - " + kept);
        return false;
    };
    // Regina's skeleton (CORE): the parent of every bone
    const LibActor* rg = lib.actor("regina");
    std::vector<int> rpar;
    {
        FileContent rc;
        if (rg && analyze(d, *rg->at.f, rc) && rg->at.part >= 0 && rg->at.part < (int)rc.actors.size())
            for (const Bone& b : rc.actors[rg->at.part].model.bones) rpar.push_back(b.parent);
    }
    if (rpar.size() != 15) {
        rep.errors++;
        return discard("Regina's model of CORE not found on the disc, no heroes");
    }
    // the persons and their numbers: 1..4 fixed, the others from 5 by the first room of the model taken (then the catalog's id)
    std::vector<Person> ps;
    std::vector<bool> by_rooms;
    for (size_t c = 0; c < lib.chars.size(); c++) {
        const LibChar& ch = lib.chars[c];
        if (ch.kind != "human" || ch.actors.empty()) continue;
        bool br = false;
        Person p;
        p.chr = (int)c;
        p.actor = main_model(lib, ch, br);
        if (p.actor < 0) continue;
        p.at = lib.actors[p.actor].at;
        for (const PersonPaint& x : kPersonPaint) {
            if (ch.id != x.chr) continue;
            p.paint = x.note;
            if (!x.room || p.at.f->stem == x.room) continue;
            const std::vector<LibPlace>& also = lib.actors[p.actor].also;
            const auto it = std::find_if(also.begin(), also.end(), [&](const LibPlace& pl) { return pl.f && pl.f->stem == x.room; });
            if (it != also.end()) p.at = *it;
            else p.paint = strfmt("%s (its clean paint) is not among its rooms: from its first room", x.room);
        }
        p.shown = ch.en.empty() ? ch.id : ch.en;
        const char** fixed_names = g_cheat_defs[CHEAT_PLAY_AS].choices_en;   // the Cheats window's names of 1..4
        int nfixed = 0;
        while (fixed_names && fixed_names[nfixed]) nfixed++;
        for (int v = 1; v <= kFixedHeroes; v++)
            if (ch.id == kFixedHero[v]) {
                p.v = v;
                if (v < nfixed) p.shown = fixed_names[v];
            }
        for (const PersonSex& x : kPersonSex)
            if (ch.id == x.chr) p.sex = x.sex;
        p.word = hero_word(p.shown);
        if (p.word.empty()) p.word = hero_word(ch.id);
        p.dir = lower_ascii(p.word);
        ps.push_back(p);
        by_rooms.push_back(br);
    }
    std::vector<int> ord;
    for (size_t i = 0; i < ps.size(); i++) ord.push_back((int)i);
    std::stable_sort(ord.begin(), ord.end(), [&](int x, int y) {
        const Person &a = ps[x], &b = ps[y];
        if ((a.v > 0) != (b.v > 0)) return a.v > 0;
        if (a.v > 0) return a.v < b.v;
        const std::string &ra = lib.actors[a.actor].at.f->name, &rb = lib.actors[b.actor].at.f->name;
        if (ra != rb) return ra < rb;
        return lib.chars[a.chr].id < lib.chars[b.chr].id;
    });
    int next = kFixedHeroes + 1;
    for (int i : ord)
        if (!ps[i].v) ps[i].v = next++;
    // the same folder twice (two names alike): the later one gets its number after the name
    for (size_t k = 0; k < ord.size(); k++)
        for (size_t j = 0; j < k; j++)
            if (ps[ord[k]].dir == ps[ord[j]].dir) {
                ps[ord[k]].word += strfmt("_%d", ps[ord[k]].v);
                ps[ord[k]].dir = lower_ascii(ps[ord[k]].word);
            }
    // 02.11.2026 (cp_walks): the men's walk and run - Regina's walk and run get a man's legs, his own cycle or another man's
    // (hero_walks.h); a person of unknown sex is written m and walks as a man
    std::vector<HeroMan> men;
    for (int i : ord)
        if (ps[i].sex != 'f') {
            HeroMan m;
            m.chr = ps[i].chr;
            m.v = ps[i].v;
            m.name = ps[i].dir;
            men.push_back(m);
        }
    HeroWalks walks;
    walks.prepare(d, lib, men);
    for (const std::string& s : walks.report) rep.lines.push_back(s);
    // the heroes
    Exporter ex(d, tmp, ExportOptions(), nullptr, false);
    std::vector<std::string> notes, heroes, anims;
    int done = 0;
    for (int i : ord) {
        const Person& p = ps[i];
        const LibActor& a = lib.actors[p.actor];
        if (progress) progress(done, (int)ord.size(), p.shown);
        if (cancel && *cancel) {
            rep.cancelled = true;
            return discard("cancelled");
        }
        done++;
        std::string why;
        FileContent c;
        const ActorPart* ap = nullptr;
        if (!analyze(d, *p.at.f, c) || p.at.part < 0 || p.at.part >= (int)c.actors.size() || c.actors[p.at.part].block < 0)
            why = "cannot read its model in " + p.at.f->name;
        else {
            ap = &c.actors[p.at.part];
            const RamBlock& b = c.blocks[ap->block];
            const std::vector<Bone>& bones = ap->model.bones;
            if (actor_key_blk(b.data, b.dest, ap->model.hdr) != a.key) why = "its model is not where the catalog has it in " + p.at.f->name;
            else if (bones.size() != rpar.size()) why = strfmt("%d bones, Regina has %d", (int)bones.size(), (int)rpar.size());
            else
                for (size_t k = 0; k < bones.size() && why.empty(); k++)
                    if (bones[k].parent != rpar[k])
                        why = strfmt("bone %d hangs on bone %d, Regina's on bone %d", (int)k, bones[k].parent, rpar[k]);
        }
        if (!why.empty()) {
            notes.push_back(p.shown + ": not used - " + why);
            rep.lines.push_back(strfmt("%d %s: not used - %s", p.v, p.shown.c_str(), why.c_str()));
            rep.skipped++;
            continue;
        }
        const fs::path gl = tmp / u8path(p.dir) / u8path(p.dir + ".gltf");
        if (!ex.write_model(c, p.at.part, gl.parent_path(), p.dir)) {
            rep.errors++;
            rep.lines.push_back(strfmt("%d %s: cannot write play_as\\%s\\%s.gltf", p.v, p.shown.c_str(), p.dir.c_str(), p.dir.c_str()));
            continue;
        }
        const char sex = p.sex ? p.sex : 'm';
        // 02.11.2026: a man's walk and run into his glTF (anim lines, what they are made of - comments after his note)
        std::vector<std::string> lines, said;
        if (sex == 'm') {
            const auto mi = std::find_if(men.begin(), men.end(), [&](const HeroMan& m) { return m.chr == p.chr; });
            std::string err;
            if (mi != men.end() && !walks.write(*mi, gl, lines, said, err)) {
                rep.errors++;
                rep.lines.push_back(strfmt("anim %d %s: %s", p.v, p.word.c_str(), err.c_str()));
                continue;
            }
        }
        std::string bad;
        if (!gltf_files_ok(gl, bad)) {
            rep.errors++;
            rep.lines.push_back(strfmt("%d %s: %s", p.v, p.shown.c_str(), bad.c_str()));
            continue;
        }
        notes.push_back(person_note(lib, p, by_rooms[i]));
        notes.insert(notes.end(), said.begin(), said.end());
        heroes.push_back(strfmt("hero %d %s %s/%s.gltf %s %c", p.v, p.word.c_str(), p.dir.c_str(), p.dir.c_str(), p.at.f->stem.c_str(), sex));
        rep.lines.push_back(strfmt("hero %d %s: %s model %d, %c%s -> play_as\\%s\\%s.gltf", p.v, p.word.c_str(), p.at.f->stem.c_str(),
                                   p.at.part, sex, p.sex ? "" : " (sex not known to the studio)", p.dir.c_str(), p.dir.c_str()));
        rep.heroes++;
        std::vector<std::string> srcs;   // the man's motions the anims are made of (the last field of a line)
        for (const std::string& l : lines) {
            const std::string s = l.substr(l.rfind(' ') + 1);
            if (std::find(srcs.begin(), srcs.end(), s) == srcs.end()) srcs.push_back(s);
        }
        std::string from;
        for (const std::string& s : srcs) from += (from.empty() ? "" : ", ") + s;
        if (!lines.empty()) rep.lines.push_back(strfmt("anim %d %s: %d on Regina's walk and run, of %s", p.v, p.word.c_str(), (int)lines.size(), from.c_str()));
        anims.insert(anims.end(), lines.begin(), lines.end());
    }
    if (progress) progress(done, (int)ord.size(), std::string());
    if (cancel && *cancel) {
        rep.cancelled = true;
        return discard("cancelled");
    }
    if (rep.errors) return discard(strfmt("%d errors, not put in place", rep.errors));
    // what the format leaves open, said in the file (a line of its own each, the game skips '#')
    std::string par;
    for (int x : rpar) par += strfmt("%s%d", par.empty() ? "" : " ", x);
    std::string women, unknown;
    for (int i : ord) {
        if (ps[i].sex == 'f') women += (women.empty() ? "" : ", ") + ps[i].shown;
        if (!ps[i].sex) unknown += (unknown.empty() ? "" : ", ") + ps[i].shown;
    }
    std::string sexes = women.empty() ? "every human on this disc is a man" : "f - " + women + ", the others are men";
    if (!unknown.empty()) sexes += "; not known to the studio, written m: " + unknown;
    std::string t = "version=1\n";
    t += "# Dino Crisis ME Studio: the heroes of cheat.play_as, made from this player's disc (Cheats, CLI cheatpacks); made again on every build\n";
    t += "# hero <v> <name> <gltf> <room> <m|f>: name - one word, '_' for a space; gltf - from play_as\\; room - where the model is from\n";
    t += "# a hero: the person's main model (no unarmed, wounded or other variant) from the first room it is in, or from a room of "
         "its paint without blood (said in its line); model n - its place among the room's models from 0; nodes bone_00..bone_14\n";
    t += "# skeleton: 15 bones with the parents of Regina's in CORE (" + par + "), else no hero line\n";
    t += strfmt("# numbers: 1-%d as cheat.play_as has them, the others from %d by the first room of the model (a person not used keeps "
                "its number)\n", kFixedHeroes, kFixedHeroes + 1);
    t += "# sex (the studio's names of the people, library.cpp kPeople): " + sexes + "\n";
    for (auto& n : walks.notes) t += "# " + n + "\n";
    for (auto& n : notes) t += "# " + n + "\n";
    for (auto& h : heroes) t += h + "\n";
    for (auto& a : anims) t += a + "\n";
    if (!write_text(tmp / "index.txt", t)) {
        rep.errors++;
        return discard("cannot write " + path_u8(tmp / "index.txt"));
    }
    // the new pack in place of the old one
    if (fs::exists(dir, ec)) {
        fs::rename(dir, old, ec);
        if (ec) {
            rep.errors++;
            return discard("cannot replace " + path_u8(dir) + " (a file of it is open? close the game)");
        }
    }
    fs::rename(tmp, dir, ec);
    if (ec) {
        std::error_code e2;
        fs::rename(old, dir, e2);   // the old one back
        rep.errors++;
        return discard("cannot rename " + path_u8(tmp) + " to " + path_u8(dir.filename()));
    }
    fs::remove_all(old, ec);
    if (fs::exists(old, ec)) rep.lines.push_back("play_as: " + path_u8(old) + " not removed (a file of it is open?) - the next build removes it");
    return true;
}

}  // namespace

fs::path cheatpacks_dir(const fs::path& game) { return game / "mods" / "_cheats"; }

bool cheatpacks_disc_ok(Disc& d, std::string& why) {
    if (!d.dino_crisis) { why = "not a Dino Crisis disc"; return false; }
    const DiscFile* f = d.exe_name.empty() ? nullptr : d.find(upper(d.exe_name));
    Bytes b;
    if (!f || !d.read_file(*f, b) || b.size() < 0x800 || memcmp(b.data(), "PS-X EXE", 8) != 0) {
        why = "the disc's program (" + (d.exe_name.empty() ? std::string("SYSTEM.CNF") : d.exe_name) + ") cannot be read";
        return false;
    }
    const uint32_t addr = le32(&b[0x18]);
    for (const ExeSig& s : kExeSig) {
        const uint32_t at = 0x80000000u | s.a;
        if (at < addr || (size_t)(at - addr) + 0x800 + s.n > b.size() || memcmp(&b[0x800 + (at - addr)], s.b, s.n) != 0) {
            why = "not Dino Crisis USA v1.1 (its program " + d.exe_name + strfmt(" differs at %08X)", at);
            return false;
        }
    }
    return true;
}

// ui.cpp App::load_settings: %APPDATA%\DinoCrisisME_Studio\settings.json, then studio.json next to the programs (the installer's)
std::string cheatpacks_last_image() {
    auto image_of = [](const fs::path& p) {
        Bytes b;
        if (!read_file(p, b)) return std::string();
        try {
            const json j = json::parse(b.begin(), b.end());
            const std::string s = j.value("image", std::string());
            std::error_code ec;
            return !s.empty() && fs::is_regular_file(u8path(s), ec) ? s : std::string();
        } catch (...) {
            return std::string();
        }
    };
    std::string img;
    if (const wchar_t* ad = _wgetenv(L"APPDATA")) img = image_of(fs::path(ad) / L"DinoCrisisME_Studio" / L"settings.json");
    wchar_t exe[MAX_PATH];
    if (img.empty() && GetModuleFileNameW(nullptr, exe, MAX_PATH)) img = image_of(fs::path(exe).parent_path() / L"studio.json");
    return img;
}

bool cheatpacks_build(Disc& d, const Library* lib, const fs::path& game, CheatPacksReport& rep, const CheatPacksProgress& progress,
                      const std::atomic<bool>* cancel) {
    rep = CheatPacksReport();
    if (cheats_game_dir(game).empty()) {
        rep.errors++;
        rep.lines.push_back("no DinoCrisisME.exe in " + path_u8(game));
        return false;
    }
    rep.dir = cheatpacks_dir(game);
    std::string why;
    // the packs are built from Dino Crisis USA v1.1 only (the studio's check of the disc's program); 14.12.2026 (S131): the game's
    // cheats themselves work on every disc since 12.12 - the line says what is refused
    if (!cheatpacks_disc_ok(d, why)) {
        rep.refused = true;
        rep.lines.push_back("cheat packs: " + why + " - the cheat packs are built from Dino Crisis USA v1.1 only, nothing written");
        return false;
    }
    Library own;
    if (!lib) {
        own.build(d);
        lib = &own;
    }
    // play_as\ - the heroes
    if (!build_play_as(d, *lib, rep.dir / "play_as", rep, progress, cancel)) return false;
    // dino_kind\ - the enemy kinds of cheat.dino_kind: a later task (CHEATS_SPEC.md 02.11 evening: rooms\<ROOM>.DAT,
    // rooms\<ROOM>\kinds\index.txt, index.txt), its own folder removed and made again here, as play_as\ above
    return rep.errors == 0;
}

}  // namespace dc
