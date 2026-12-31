// Replace... (08.11.2026, S23; D9 "Replace - yes"; the critic of 08.11: "Replace... at a model, a picture and a sound (glTF, PNG,
// WAV)"). The header's button puts your file in place of the picked thing of the game, where the game takes it from the mod you
// work in:
// - a model (glTF, GLB, FBX, OBJ; the files a glTF or an OBJ names next to it come along) - <cat>\<id>\<id>.<ext>; a model the
//   game would take there before it goes to the Recycle Bin (mods_view.h mv_models_in). No build: the game reads it as it is;
// - a texture (any picture, any size) - as a PNG next to the owner the game finds it under (ui_textures.cpp owner_win); a
//   screen picture (any size) - screens\<FILE>\image*.png; an item picture - items\<FILE>\item_NNN.png made 96 x 64. The mod is
//   built after it (Rebuild mod: the game finds them by its lists); 15.12.2026 (S146, the audit's O2): a texture and an
//   Interface picture - textures\index.txt alone, made again by the studio itself in the background (ui.cpp tix_tick), no Rebuild;
// - a sample, a song, speech (WAV) - where the game looks for it (export.cpp sample_wav_path, mods_scan.cpp), a movie (MP4) -
//   movie\<NAME>\<NAME>.mp4. No build.
// Revert to game... puts these files into the Recycle Bin. --replace-probe <dir> checks it without a person.
#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include "../deps/stb/stb_image.h"
#include "export.h"
#include "faces.h"   // 25.12.2026 (S191)
#include "mp4.h"
#include "packs.h"
#include "ui.h"
#include "wic.h"

namespace dc {

namespace {

bool rp_kind(const Sel& s) {
    switch (s.k) {
    case K_MODEL: case K_MESH: case K_IMAGE: case K_SAMPLE: case K_SONG: case K_XA: case K_VIDEO: return s.f != nullptr;
    case K_PTEX: return s.f != nullptr && (s.b >= 0 || s.a >= 0);   // 15.12.2026 (S141): no texture picked - its part (grid_owner)
    default: return false;
    }
}

std::string rp_lower(std::string s) {
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

std::string rp_ext(const fs::path& p) { return rp_lower(path_u8(p.extension())); }

// one file, however its path is spelled (separators, case)
bool rp_same(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (fs::exists(a, ec) && fs::exists(b, ec)) return fs::equivalent(a, b, ec);
    return upper(path_u8(a.lexically_normal())) == upper(path_u8(b.lexically_normal()));
}

bool rp_same_bytes(const fs::path& a, const fs::path& b) {
    Bytes x, y;
    return read_file(a, x) && read_file(b, y) && x == y;
}

bool rp_under(const fs::path& p, const fs::path& root) {
    if (p.empty()) return false;
    const std::string a = upper(path_u8(p.lexically_normal())), r = upper(path_u8(root.lexically_normal()));
    return a.size() > r.size() && a.compare(0, r.size(), r) == 0 && (a[r.size()] == '\\' || a[r.size()] == '/');
}

std::string rp_decode(const std::string& s) {   // %20 and the like of a glTF's uri
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else o += s[i];
    }
    return o;
}

// a file named next to the model: relative and inside its folder (no drive, no "..", not data: or a web address)
bool rp_rel_ok(const std::string& u) {
    if (u.empty() || u.rfind("data:", 0) == 0 || u.find(':') != std::string::npos || u[0] == '/' || u[0] == '\\') return false;
    std::string seg;
    for (size_t i = 0; i <= u.size(); i++) {
        if (i == u.size() || u[i] == '/' || u[i] == '\\') {
            if (seg == "..") return false;
            seg.clear();
        } else seg += u[i];
    }
    return true;
}

std::vector<std::string> rp_lines(const Bytes& d) {
    std::vector<std::string> v;
    std::string cur;
    for (uint8_t c : d) {
        if (c == '\n') { v.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += (char)c;
    }
    if (!cur.empty()) v.push_back(cur);
    return v;
}

std::string rp_trim(std::string s) {
    while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back();
    size_t a = 0;
    while (a < s.size() && isspace((unsigned char)s[a])) a++;
    return s.substr(a);
}

// the files a model names next to it: a glTF's buffers and images, an OBJ's materials and their pictures (from its folder)
void rp_refs(const fs::path& model, std::vector<std::string>& out) {
    const std::string x = rp_ext(model);
    Bytes b;
    if (!read_file(model, b)) return;
    auto add = [&](const std::string& u) {
        if (rp_rel_ok(u) && std::find(out.begin(), out.end(), u) == out.end()) out.push_back(u);
    };
    if (x == ".gltf" || x == ".glb") {
        std::string js;
        if (x == ".gltf") js.assign(b.begin(), b.end());
        else if (b.size() >= 20 && !memcmp(b.data(), "glTF", 4)) {   // the JSON chunk of a GLB
            uint32_t n = 0, t = 0;
            memcpy(&n, &b[12], 4);
            memcpy(&t, &b[16], 4);
            if (t == 0x4E4F534Au && 20 + (size_t)n <= b.size()) js.assign((const char*)&b[20], n);
        }
        json j = json::parse(js, nullptr, false);
        if (j.is_discarded() || !j.is_object()) return;
        for (const char* key : {"buffers", "images"})
            if (j.contains(key) && j[key].is_array())
                for (auto& e : j[key])
                    if (e.is_object() && e.contains("uri") && e["uri"].is_string()) add(rp_decode(e["uri"].get<std::string>()));
        return;
    }
    if (x != ".obj") return;
    for (const std::string& l0 : rp_lines(b)) {
        const std::string l = rp_trim(l0);
        if (l.rfind("mtllib", 0) != 0 || l.size() < 8 || !isspace((unsigned char)l[6])) continue;
        const std::string rest = rp_trim(l.substr(7));
        std::vector<std::string> names;
        std::error_code ec;
        if (fs::is_regular_file(model.parent_path() / u8path(rest), ec)) names.push_back(rest);   // one name (spaces in it)
        else {
            std::string w;
            for (size_t i = 0; i <= rest.size(); i++) {
                if (i == rest.size() || isspace((unsigned char)rest[i])) { if (!w.empty()) names.push_back(w); w.clear(); }
                else w += rest[i];
            }
        }
        for (const std::string& mn : names) {
            if (!rp_rel_ok(mn)) continue;
            add(mn);
            Bytes mb;
            if (!read_file(model.parent_path() / u8path(mn), mb)) continue;
            const std::string md = path_u8(u8path(mn).parent_path());   // its pictures are named from the material's folder
            for (const std::string& ml0 : rp_lines(mb)) {
                const std::string ml = rp_trim(ml0);
                const size_t sp = ml.find_first_of(" \t");
                if (sp == std::string::npos) continue;
                const std::string k = rp_lower(ml.substr(0, sp));
                if (k.rfind("map_", 0) != 0 && k != "bump" && k != "disp" && k != "decal" && k != "refl" && k != "norm") continue;
                const std::string fn = ml.substr(ml.find_last_of(" \t") + 1);   // the file - the last word (options before it)
                add(md.empty() ? fn : md + "/" + fn);
            }
        }
    }
}

// the files the models of a folder name (every glTF, GLB and OBJ there, the studio's export too): kept when a model goes
std::set<std::string> rp_named(const fs::path& dir) {
    std::set<std::string> s;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string x = rp_ext(e.path());
        if (x != ".gltf" && x != ".glb" && x != ".obj") continue;
        std::vector<std::string> r;
        rp_refs(e.path(), r);
        for (auto& u : r) s.insert(upper(path_u8((dir / u8path(u)).lexically_normal())));
    }
    return s;
}

bool rp_model_ext(const std::string& x) { return x == ".gltf" || x == ".glb" || x == ".fbx" || x == ".obj"; }

// a picture: stb, then the decoders of Windows (WEBP, DDS ...); RGBA as the studio keeps it (R in the low byte)
bool rp_picture(const fs::path& p, int& w, int& h, std::vector<uint32_t>& px, std::string& err) {
    Bytes b;
    if (!read_file(p, b) || b.empty()) { err = "cannot be read"; return false; }
    int n = 0;
    if (unsigned char* d = stbi_load_from_memory(b.data(), (int)b.size(), &w, &h, &n, 4)) {
        px.resize((size_t)w * (size_t)h);
        memcpy(px.data(), d, px.size() * 4);
        stbi_image_free(d);
        return w > 0 && h > 0;
    }
    int ch = 0;
    std::vector<uint8_t> rgba;
    if (wic_decode(b.data(), b.size(), w, h, ch, rgba) && w > 0 && h > 0 && rgba.size() >= (size_t)w * (size_t)h * 4) {
        px.resize((size_t)w * (size_t)h);
        memcpy(px.data(), rgba.data(), px.size() * 4);
        return true;
    }
    err = "not a picture the studio reads (PNG, JPG, BMP, TGA, WEBP, DDS)";
    return false;
}

// the whole picture inside W x H, its proportions kept, in the middle, the rest transparent (an item picture of the game's size)
std::vector<uint32_t> rp_fit(const std::vector<uint32_t>& src, int w, int h, int W, int H) {
    std::vector<uint32_t> out((size_t)W * (size_t)H, 0);
    const double s = std::min((double)W / w, (double)H / h);
    const int dw = std::clamp((int)std::lround(w * s), 1, W), dh = std::clamp((int)std::lround(h * s), 1, H);
    const int ox = (W - dw) / 2, oy = (H - dh) / 2;
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++) {
            const int x0 = std::min(w - 1, (int)(x / s)), y0 = std::min(h - 1, (int)(y / s));
            const int x1 = std::clamp((int)std::ceil((x + 1) / s), x0 + 1, w), y1 = std::clamp((int)std::ceil((y + 1) / s), y0 + 1, h);
            double r = 0, g = 0, bl = 0, a = 0;
            int n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    const uint32_t c = src[(size_t)yy * w + xx];
                    const double ca = (c >> 24) / 255.0;
                    r += (c & 255) * ca;
                    g += ((c >> 8) & 255) * ca;
                    bl += ((c >> 16) & 255) * ca;
                    a += ca;
                    n++;
                }
            if (!n || a <= 0) continue;
            const uint32_t A = (uint32_t)std::lround(a / n * 255.0);
            out[(size_t)(oy + y) * W + ox + x] = (uint32_t)std::lround(r / a) | (uint32_t)std::lround(g / a) << 8 | (uint32_t)std::lround(bl / a) << 16 | A << 24;
        }
    return out;
}

// the game's own pixels (size, colours; transparent ones only by transparency) - as convert.cpp png_same_as_crop
bool rp_same_crop(const std::vector<uint32_t>& px, int w, int h, const TexCrop& c) {
    if (w != c.w() || h != c.h() || c.rgba.size() != px.size()) return false;
    for (size_t i = 0; i < px.size(); i++) {
        if ((c.rgba[i] >> 24) == 0 && (px[i] >> 24) == 0) continue;
        if (px[i] != c.rgba[i]) return false;
    }
    return true;
}

const char* rp_formats(int kind) {
    switch (kind) {
    case 1: return "glTF, GLB, FBX or OBJ";
    case 2: case 3: case 4: case 9: return "PNG, JPG, BMP, TGA, WEBP or DDS";
    case 8: return "MP4";
    default: return "WAV";
    }
}

}  // namespace

// ---------------------------------------------------------------- what the selection is replaced by and where
void App::rep_refresh(bool now) {
    if (!now && rep_sel_ == sel_ && rep_folder_ == sel_folder_ && rep_tl_ == tl_pick_ && frame_no - rep_at_ < 30 && frame_no >= rep_at_) return;
    rep_sel_ = sel_;
    rep_tl_ = tl_pick_;   // (S142) a pick on All textures
    rep_folder_ = sel_folder_;   // (S140) an Interface picture is a page's key, not a file's part
    rep_at_ = frame_no;
    RepTarget t;
    // 15.12.2026 (S141, the player: "one click instead of several"): Library's one row of a model, a mesh or a room is its grid of
    // textures - with no texture picked Replace... takes the model, the mesh, the room's model (they were Mesh and Room body)
    const Sel s = faces_page() ? faces_sel() : !sel_.f && sel_folder_ == kPageTexLib ? texlib_sel() : grid_owner(sel_);   // (S142) All textures: the one picked; (S192) a face
    // 15.12.2026 (S140, the audit 15.12 O4; the player: "Group A"): a picture of the Interface's map screen (ui_iface.cpp) - replaced
    // as any texture, into textures\ui\map of the work folder (any size; the game takes it by textures\index.txt after the build)
    const std::string ui_id = iface_pic_picked();
    if (!rp_kind(s) && ui_id.empty()) { rep_ = t; return; }
    static const DiscFile kNoFile{};
    const DiscFile& f = s.f ? *s.f : kNoFile;
    const fs::path root = work_root();
    const bool lib_ok = lib_.ready.load();
    const std::string ext = upper(path_u8(u8path(f.name).extension()));
    std::error_code ec;
    fs::path at;   // the file (not a model)
    // the WAV the game plays for it now, when it is in this package: that one is replaced
    auto playing = [&](fs::path& p) {
        if (mv_media_.sel == s && mv_media_.state != 0 && rp_under(mv_media_.file.file, root)) p = mv_media_.file.file;
    };
    if (!ui_id.empty()) {   // (S140) its PNG in the work folder
        int w = 0, h = 0;
        at = iface_pic_file(root, ui_id, &w, &h);
        t.kind = 9;
        t.what = "interface picture";
        t.build = true;
        t.note = strfmt("Any size: the game shows it where this %dx%d one is (a bigger one is drawn finer). The studio lists it for the game\n"
                        "itself (textures\\index.txt), no Rebuild", w, h);
    }
    switch (ui_id.empty() ? s.k : K_NONE) {
    case K_MODEL: {
        if (!lib_ok) { t.why = "The catalog of models is still being made"; break; }
        for (const LibActor& a : lib_.actors) {
            bool here = a.at.f == s.f && a.at.part == s.a;
            for (auto& p : a.also) here = here || (p.f == s.f && p.part == s.a);
            if (!here) continue;
            t.kind = 1;
            t.id = a.id;
            t.dir = root / "characters" / u8path(a.id);
            t.what = "model";
            break;
        }
        if (!t.kind) t.why = "This model is not in the catalog the game replaces models by";
        break;
    }
    case K_MESH: {
        Loaded* L = load(s.f);
        if (!L || s.a < 0 || s.a >= (int)L->c.meshes.size()) break;
        if (L->c.meshes[(size_t)s.a].kind == "room") {
            t.kind = 1;
            t.id = f.stem;
            t.dir = root / "rooms" / u8path(f.stem);
            t.what = "room model";
            if (const LibRoom* r = lib_ok ? lib_.room(s.f) : nullptr) {
                if (r->keys.size() > 1)
                    t.note = strfmt("The room has %d parts: the nodes group_00 ... group_%02d of your file replace them (Export shows how)",
                                    (int)r->keys.size(), (int)r->keys.size() - 1);
                if (r->twin) t.note += (t.note.empty() ? "" : "\n") + ("Its body is the same as " + r->twin->stem + "'s: the game takes this model there too");
            }
            break;
        }
        if (!lib_ok) { t.why = "The catalog of models is still being made"; break; }
        for (const LibMesh& m : lib_.meshes) {
            bool here = m.at.f == s.f && m.at.part == s.a;
            for (auto& p : m.also) here = here || (p.f == s.f && p.part == s.a);
            if (!here) continue;
            t.kind = 1;
            t.id = m.id;
            t.dir = root / u8path(m.cat) / u8path(m.id);
            t.what = "model";
            if (m.keys.size() > 1)
                t.note = strfmt("The model has %d parts: the nodes group_00 ... group_%02d of your file replace them (Export shows how)",
                                (int)m.keys.size(), (int)m.keys.size() - 1);
            break;
        }
        if (!t.kind) t.why = "This mesh is not in the catalog the game replaces models by";
        break;
    }
    case K_PTEX: {
        if (!lib_ok) { t.why = "The catalog of models is still being made (it says where a texture goes)"; break; }
        Loaded* L = load(s.f);
        if (!L) break;
        const auto& cr = part_crops(*L, s.a);
        if (s.b < 0 || s.b >= (int)cr.size()) break;
        const TexCrop& c = cr[(size_t)s.b];
        const fs::path dnew = root / u8path(tex_home(tex_dir(s.f, s.a), s.f, c)), dold = root / "textures" / u8path(f.stem);
        at = dnew / u8path(c.file_name());
        if (const OwnerWin* ow = owner_win(c.hash))   // shared with an owner earlier in the tree: under it, as the game finds it
            if (!ow->dir.empty()) at = root / u8path(ow->dir) / u8path(ow->name);
        for (const fs::path& p : {dnew / u8path(c.file_name()), dold / u8path(c.file_name())})
            if (!rp_same(p, at) && fs::is_regular_file(p, ec)) t.before.push_back(p);
        t.kind = 2;
        t.what = "texture";
        t.build = true;
        t.crop = c;
        t.note = strfmt("Any size: the game shows it where this %dx%d one is, in every place that has it. The studio lists it for the\n"
                        "game itself (textures\\index.txt), no Rebuild", c.w(), c.h());
        break;
    }
    case K_IMAGE: {
        Loaded* L = load(s.f);
        if (!L || s.a < 0 || s.a >= (int)L->c.images.size()) break;
        const ImagePart& im = L->c.images[(size_t)s.a];
        if (f.cat == "screens") {
            at = root / "screens" / u8path(f.stem) / u8path(im.name + ".png");
            t.kind = 3;
            t.what = "screen picture";
            t.build = true;
            t.note = "Any size (a bigger one is sharper in the game). The mod is built after it";
        } else if (f.cat == "items") {
            at = root / "items" / u8path(f.stem) / u8path(im.name + ".png");
            t.kind = 4;
            t.what = "item picture";
            t.build = true;
            t.note = strfmt("Made %d x %d, the game's size (the proportions kept). The mod is built after it", kItemW, kItemH);
        } else t.why = "Replace takes the pictures of screens and items; this one is a part of " + f.name;
        break;
    }
    case K_SAMPLE: {
        Loaded* L = load(s.f);
        if (!L || s.a < 0 || s.a >= (int)L->c.banks.size() || s.b < 0 || s.b >= (int)L->c.banks[(size_t)s.a].vab.samples.size()) break;
        if (ext != ".DAT" || f.stream) { t.why = "The game takes a WAV for the samples of .DAT files only"; break; }
        if (lib_ok)
            for (const LibSample& ls : lib_.samples)
                if (ls.at.f == s.f && ls.bank == s.a && ls.index == s.b) { at = sample_wav_path(root, ls); break; }
        if (at.empty()) {   // the place export gives it in this file (the game finds a WAV by the sample's bytes, in every file)
            LibSample ls;
            ls.at.f = s.f;
            ls.bank = s.a;
            ls.index = s.b;
            ls.nbanks = (int)L->c.banks.size();
            at = sample_wav_path(root, ls);
        }
        playing(at);
        t.kind = 5;
        t.what = "sound";
        t.note = "The game plays it in mono, as this sample (the notes still set its pitch)";
        break;
    }
    case K_SONG: {
        Loaded* L = load(s.f);
        if (!L || s.a < 0 || s.a >= (int)L->c.seqs.size()) break;
        if (ext != ".DAT" || f.stream) { t.why = "The game takes a WAV for the songs of .DAT files only"; break; }
        at = root / "sound" / "bgm" / u8path(f.stem) / u8path(strfmt("song_%d.wav", s.a));
        playing(at);
        t.kind = 6;
        t.what = "song";
        t.note = "The game plays it at 44100 Hz, stereo";
        break;
    }
    case K_XA: {
        Loaded* L = load(s.f);
        if (!L || s.a < 0 || s.a >= (int)L->c.xa.size()) break;
        if (ext != ".XAS" || (f.cat != "sound\\voice" && f.cat != "sound\\se")) { t.why = "The game takes a WAV for the channels of .XAS files only"; break; }
        const XaChannel& x = L->c.xa[(size_t)s.a];
        at = root / u8path(f.cat) / u8path(f.stem) / u8path(strfmt("ch%02d.wav", x.chan));
        playing(at);
        t.kind = 7;
        t.what = f.cat == "sound\\voice" ? "speech" : "sound";
        t.note = strfmt("The game plays it at %d Hz, stereo", x.rate);
        break;
    }
    case K_VIDEO:
        if (f.cat != "movie") break;
        at = root / "movie" / u8path(f.stem) / u8path(f.stem + ".mp4");
        t.kind = 8;
        t.what = "movie";
        t.note = "The game plays it instead of this movie (its sound too)";
        break;
    default:
        break;
    }
    at.make_preferred();   // one kind of separator (tex_dir gives "characters/regina")
    t.dir.make_preferred();
    if (t.kind && t.kind != 1) {
        t.dir = at.parent_path();
        t.name = path_u8(at.filename());
        if (fs::is_regular_file(at, ec)) t.have.push_back(at);
        for (const fs::path& p : t.before) t.have.push_back(p);
    } else if (t.kind == 1) {
        t.have = mv_models_in(t.dir, t.id);
        if (fs::is_regular_file(t.dir / u8path(t.id + ".gltf"), ec) && (t.have.empty() || !rp_same(t.have[0], t.dir / u8path(t.id + ".gltf"))) &&
            fs::is_regular_file(t.dir / u8path(t.id + ".json"), ec))
            t.note += (t.note.empty() ? "" : "\n") + std::string("The studio's export lies there as it was: the game keeps its own model by it");
    }
    if (t.kind && !rp_same(root, mods_root()) && !mode_on()) {   // the package worked in is off in the load order: the game does not read it
        bool on = false;
        for (auto& po : pack_order(mods_root()))
            if (upper(po.first) == upper(path_u8(root.filename()))) on = po.second;
        if (!on) t.note += (t.note.empty() ? "" : "\n") + std::string("The package you work in is off in the load order: the game does not read it");
    }
    if (!t.kind && t.why.empty()) t.why = "Nothing here to replace";
    rep_ = std::move(t);
}

float App::replace_width() {
    const Sel rs = faces_page() ? faces_sel() : !sel_.f && sel_folder_ == kPageTexLib ? texlib_sel() : sel_;   // (S142) All textures: the one picked; (S192) a face
    if (!rp_kind(rs) && iface_pic_picked().empty()) return 0;   // (S140) an Interface picture too
    const ImGuiStyle& st = ImGui::GetStyle();
    return ImGui::CalcTextSize("Replace...").x + st.FramePadding.x * 2 + st.ItemSpacing.x;
}

void App::replace_button() {
    ImGui::BeginDisabled(!rep_.kind || job_ != nullptr);
    const bool go = ImGui::Button("Replace...###hreplace");
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        std::string tip;
        if (!rep_.kind) tip = rep_.why;
        else {
            std::string rel = path_u8(rep_.dir.lexically_relative(work_root()));
            if (rel.empty() || rel == ".") rel = path_u8(rep_.dir);
            tip = "Your " + rep_.what + " instead of the game's: " + rp_formats(rep_.kind) + "\nInto " + work_label() + "\\" + rel + "\\" +
                  (rep_.kind == 1 ? rep_.id + ".<its extension>" : rep_.name);
            if (!rep_.note.empty()) tip += "\n" + rep_.note;
            if (rep_.kind == 1) tip += "\nChecked first by the game's rules: bones, parts, size";   // 12.11.2026 (S42)
            if (job_) tip += "\nAfter the job that runs now";
        }
        ImGui::SetTooltip("%s", tip.c_str());
    }
    if (go) replace_start("");
}

void App::replace_start(const std::string& file, bool asked) {
    if (job_) return;
    if (set_.mods.empty() && !choose_mods()) { status_ = "Replace: choose the game's mods folder first"; return; }
    const bool face = !file.empty() && face_of_name(u8path(file));   // 25.12.2026 (S191): its place is by its name, whatever is picked
    rep_refresh(true);
    if (!face && !rep_.kind) { status_ = "Replace: " + rep_.why; return; }
    if (face) {   // nothing in it to take: said at once, before the box asks for a mod's name
        std::vector<FaceChange> ch;
        std::string err;
        if (!face_file_changes(u8path(file), ch, err) || ch.empty()) {
            replace_face(file);
            return;
        }
    }
    if (!asked && set_.work.empty() && !mod_skip_) {   // 08.11.2026 (S20, D1): no mod of one's own - its name first
        rep_file_ = file;                               // (empty: the dialog once the box is answered)
        mod_after_ = MOD_REPLACE;
        mod_test_ = TestReq();
        mod_image_.clear();
        mod_name_[0] = 0;
        mod_msg_.clear();
        mod_open_ = true;
        return;
    }
    if (face) {
        replace_face(file);
        return;
    }
    std::string p = file;
    if (p.empty()) {
        std::error_code ec;
        std::string start = rep_last_dir_;
        if (start.empty()) {   // the export of the same thing, when there is one
            const fs::path rel = rep_.dir.lexically_relative(work_root());
            const fs::path ex = source_root() / rel;
            start = fs::is_directory(ex, ec) ? path_u8(ex) : fs::is_directory(source_root(), ec) ? path_u8(source_root()) : set_.base;
        }
        p = pick_replace_dialog(win_, rep_.kind, start);
        if (p.empty()) return;
        rep_last_dir_ = path_u8(u8path(p).parent_path());
    }
    rep_refresh(true);   // the box may have made a mod: its folder now
    if (!rep_.kind) return;
    // 12.11.2026 (S42): a model checked first (ui_repcheck.cpp): something off - the box asks, Replace anyway puts it in
    const bool model = rep_.kind == 1 && rp_model_ext(rp_ext(u8path(p)));
    if (model && !rep_check(p)) return;
    if (replace_apply(p) && model && !rep_chk_.summary.empty()) status_ += " (" + rep_chk_.summary + ")";
}

// 15.12.2026 (S140, the audit 15.12 Sh1): what a file dropped on the window is by its extension - 1 a model, 2 a picture, 5 a WAV,
// 8 an MP4 (Replace's kinds), (S191) 10 the contours of a face, 0 anything else (a disc image; a folder and an archive are on_drop's own)
int App::drop_kind(const fs::path& p) const {
    const std::string x = rp_ext(p);
    if (face_of_name(p)) return 10;
    if (rp_model_ext(x)) return 1;
    static const char* const pics[] = {".png", ".jpg", ".jpeg", ".bmp", ".tga", ".webp", ".dds", ".gif", ".tif", ".tiff", ".psd", ".jxl", ".avif"};
    for (const char* e : pics)
        if (x == e) return 2;
    if (x == ".wav") return 5;
    if (x == ".mp4") return 8;
    return 0;
}

// a file of drop_kind dropped: Replace... of what is picked with it (the box asks the mod's name first, as the button does);
// nothing it fits picked, a job running or no disc open - one line, nothing else changes
void App::drop_replace(const std::string& path, int dk) {
    const std::string what = dk == 1 ? "A model" : dk == 2 ? "A picture" : dk == 5 ? "A WAV" : dk == 10 ? "A face file" : "An MP4";
    if (!disc_.is_open()) { status_ = what + " dropped: open the disc image first, then drop it on what it replaces"; return; }
    if (job_) { status_ = what + " dropped: wait for the job that runs now, then drop it again"; return; }
    if (dk == 10) { replace_start(path); return; }
    rep_refresh(true);
    const int k = rep_.kind;
    const bool fit = dk == 1 ? k == 1 : dk == 2 ? ((k >= 2 && k <= 4) || k == 9) : dk == 5 ? (k >= 5 && k <= 7) : k == 8;
    if (!fit) {
        const char* pick = dk == 1 ? "a model" : dk == 2 ? "a texture (or a screen, an item or interface picture)"
                                    : dk == 5 ? "a sound, a song or speech" : "a movie";
        status_ = what + " dropped: pick " + pick + " first, then drop it to replace it";
        return;
    }
    replace_start(path);
}

bool App::rep_bin(const fs::path& p) {
    std::error_code ec;
    if (!fs::exists(p, ec)) return true;
    std::string probe = !rep_probe_.empty() ? rep_probe_ : mm_probe_;   // 09.11.2026 (S24): My mod's Revert too
    if (probe.empty() && !shot_path.empty())   // 25.12.2026 (S192): a scripted check of the window (ui_crawl.cpp) keeps its files with it too
        if (const char* o = getenv("DCME_TOUR_OUT")) probe = o;
    if (probe.empty()) return to_recycle_bin(p);
    // a probe: into its own bin folder (the Recycle Bin of the person stays as it is)
    const fs::path bin = u8path(probe) / "bin";
    fs::create_directories(bin, ec);
    fs::path to;
    for (int k = 0; k < 1000; k++) {
        to = bin / u8path(strfmt("%03d_", k) + path_u8(p.filename()));
        if (!fs::exists(to, ec)) break;
    }
    fs::rename(p, to, ec);
    if (ec) {
        ec.clear();
        if (fs::copy_file(p, to, ec)) fs::remove(p, ec);
    }
    (!rep_probe_.empty() ? rep_log_ : mm_log_) += "  bin: " + path_u8(p) + " -> " + path_u8(to.filename()) + "\n";
    return !fs::exists(p, ec);
}

// the models the game could take in dir (but keep) into the Recycle Bin, then the files they named that no model left there
// names (an OBJ's material and pictures, a glTF's .bin); the models gone returned, their files in extra
int App::rep_drop_models(const fs::path& dir, const std::string& id, const fs::path& keep, int& extra, std::string& err,
                         const std::vector<fs::path>& more) {
    std::vector<fs::path> refs = more;
    int away = 0;
    extra = 0;
    for (int k = 0; k < 16 && err.empty(); k++) {
        const std::vector<fs::path> v = mv_models_in(dir, id);
        auto it = std::find_if(v.begin(), v.end(), [&](const fs::path& p) { return keep.empty() || !rp_same(p, keep); });
        if (it == v.end()) break;
        std::vector<std::string> r;
        rp_refs(*it, r);
        for (auto& u : r) refs.push_back(dir / u8path(u));
        if (rep_bin(*it)) away++;
        else err = "cannot put away " + path_u8(*it);
    }
    const std::set<std::string> named = rp_named(dir);
    std::error_code ec;
    for (const fs::path& p : refs) {
        if (rp_model_ext(rp_ext(p)) || !fs::is_regular_file(p, ec) || named.count(upper(path_u8(p.lexically_normal())))) continue;
        if (rep_bin(p)) extra++;
    }
    return away;
}

void App::rep_after(bool build, bool tex) {
    view_mods_ = true;      // the views show what the game takes now
    view_mods_ = true;   // (S187) the one Mods switch: what was put in shows
    view_mod_key_.clear();
    tex_pics_free();        // the pictures of mods read again
    iface_reread();         // (S140) the Interface's pictures too
    mv_scan_t_ = -100;      // the folders of mods looked at again at once
    mv_want_frame_ = frame_no;
    rep_refresh(true);
    if (tex) tix_ask();   // 15.12.2026 (S146, the audit's O2): a texture or an Interface picture - textures\index.txt by the studio
    if (build && !job_) start_convert();
}

bool App::replace_apply(const std::string& file) {
    const RepTarget t = rep_;
    const fs::path src = u8path(file);
    std::error_code ec;
    std::string err, said;
    if (!fs::is_regular_file(src, ec)) err = file + " is not a file";
    else fs::create_directories(t.dir, ec);
    auto put = [&](const fs::path& to) {   // the picked file in place of to (the one there goes to the Recycle Bin)
        if (rp_same(src, to)) return true;
        if (fs::exists(to, ec) && !rep_bin(to)) { err = "cannot put away " + path_u8(to); return false; }
        if (!fs::copy_file(src, to, fs::copy_options::overwrite_existing, ec)) { err = "cannot write " + path_u8(to); return false; }
        return true;
    };
    fs::path to = t.dir / u8path(t.name);
    if (err.empty()) switch (t.kind) {
    case 1: {
        const std::string x = rp_ext(src);
        if (x != ".gltf" && x != ".glb" && x != ".fbx" && x != ".obj") { err = "a model is glTF, GLB, FBX or OBJ"; break; }
        to = t.dir / u8path(t.id + x);
        std::vector<fs::path> old_refs;   // the files the model of the same name there named (it goes)
        if (fs::is_regular_file(to, ec) && !rp_same(src, to)) {
            std::vector<std::string> r;
            rp_refs(to, r);
            for (auto& u : r) old_refs.push_back(t.dir / u8path(u));
        }
        std::vector<std::string> refs;   // a glTF's .bin and pictures, an OBJ's materials and their pictures
        rp_refs(src, refs);
        int copied = 0, missing = 0;
        for (const std::string& r : refs) {
            const fs::path a = src.parent_path() / u8path(r), b = t.dir / u8path(r);
            if (!fs::is_regular_file(a, ec)) { missing++; continue; }
            if (rp_same(a, b)) continue;
            if (fs::exists(b, ec) && !rp_same_bytes(a, b) && !rep_bin(b)) { err = "cannot put away " + path_u8(b); break; }
            fs::create_directories(b.parent_path(), ec);
            if (!fs::copy_file(a, b, fs::copy_options::overwrite_existing, ec)) { err = "cannot write " + path_u8(b); break; }
            copied++;
        }
        if (!err.empty() || !put(to)) break;
        int extra = 0;   // every other model the game could take there (mods_view.h mv_models_in) and its files: yours is the one
        const int away = rep_drop_models(t.dir, t.id, to, extra, err, old_refs);
        if (!err.empty()) break;
        const std::vector<fs::path> v = mv_models_in(t.dir, t.id);
        if (v.empty()) said = ": it is the studio's export as it was - the game keeps its own model";
        if (copied) said += strfmt(", with %d file(s) it names", copied);
        if (missing) said += strfmt(", %d file(s) it names are not next to it", missing);
        if (away) said += strfmt(", %d model(s) there before it into the Recycle Bin", away);
        if (x == ".fbx") said += " (an FBX's pictures: put them next to it)";
        break;
    }
    case 2: case 3: case 4: {
        int w = 0, h = 0;
        std::vector<uint32_t> px;
        if (!rp_picture(src, w, h, px, err)) break;
        if (t.kind == 2 && rp_same_crop(px, w, h, t.crop)) { err = "it has the game's own pixels: nothing to replace"; break; }
        if (t.kind == 4 && (w != kItemW || h != kItemH)) {
            px = rp_fit(px, w, h, kItemW, kItemH);
            said = strfmt(" (made %dx%d from %dx%d)", kItemW, kItemH, w, h);
            w = kItemW;
            h = kItemH;
        } else said = strfmt(" (%dx%d)", w, h);
        for (const fs::path& b : t.before)   // a texture's other places, read before this one
            if (!rep_bin(b)) { err = "cannot put away " + path_u8(b); break; }
        if (!err.empty()) break;
        if (!rp_same(src, to) && fs::exists(to, ec) && !rep_bin(to)) { err = "cannot put away " + path_u8(to); break; }
        if (!write_png(to, w, h, px.data())) err = "cannot write " + path_u8(to);
        break;
    }
    case 9: {   // 15.12.2026 (S140): a picture of the Interface's map screen - any size, as it is (textures\ui\map\<id>.png)
        int w = 0, h = 0, gw = 0, gh = 0;
        std::vector<uint32_t> px, g;
        if (!rp_picture(src, w, h, px, err)) break;
        if (iface_game_pixels(path_u8(u8path(t.name).stem()), gw, gh, g) && gw == w && gh == h && g.size() == px.size()) {
            bool same = true;   // as the page's "as the game's": the pixels any of the two draws
            for (size_t i = 0; same && i < g.size(); i++)
                if ((g[i] >> 24) || (px[i] >> 24)) same = g[i] == px[i];
            if (same) { err = "it has the game's own pixels: nothing to replace"; break; }
        }
        said = strfmt(" (%dx%d)", w, h);
        if (!rp_same(src, to) && fs::exists(to, ec) && !rep_bin(to)) { err = "cannot put away " + path_u8(to); break; }
        if (!write_png(to, w, h, px.data())) err = "cannot write " + path_u8(to);
        break;
    }
    case 5: case 6: case 7: {
        std::vector<int16_t> pcm;
        int ch = 0, rate = 0;
        std::string why;
        if (rp_ext(src) != ".wav" || !mods_wav_read(src, pcm, ch, rate, why)) { err = "the game cannot read it as a WAV" + (why.empty() ? "" : ": " + why); break; }
        if (!put(to)) break;
        said = strfmt(" (WAV %d Hz, %d ch, %.1f s)", rate, ch, ch > 0 && rate > 0 ? (double)pcm.size() / ch / rate : 0.0);
        break;
    }
    case 8: {
        int w = 0, h = 0, frames = 0;
        double secs = 0;
        std::string why;
        if (rp_ext(src) != ".mp4" || !read_mp4_info(src, w, h, secs, frames, why)) { err = "not an MP4 the game reads" + (why.empty() ? "" : ": " + why); break; }
        if (!put(to)) break;
        said = strfmt(" (MP4 %dx%d, %.1f s)", w, h, secs);
        break;
    }
    default:
        err = "nothing here to replace";
        break;
    }
    if (!err.empty()) {
        status_ = "Replace: " + err;
        if (!rep_probe_.empty()) rep_log_ += "  replace: " + err + "\n";
        rep_refresh(true);
        return false;
    }
    std::string rel = path_u8(to.lexically_relative(work_root()));
    const std::string msg = "Replaced: " + work_label() + "\\" + rel + said;
    const bool tex = t.kind == 2 || t.kind == 9;   // (S146) textures\index.txt alone: the studio lists it, no Rebuild
    rep_after(t.build && !tex, tex);
    status_ = msg + (tex ? ". Listing it for the game (textures\\index.txt)" : t.build ? ". The mod is being built" : ". The game takes it as it is");
    if (t.build) rep_note_ = msg;   // said again with the build's result (S146: with the index's)
    if (!rep_probe_.empty()) rep_log_ += "  " + msg + "\n";
    return true;
}

// 25.12.2026 (S191): the contours of a face out of the export folder, changed - into the mod next to the model's pictures; the studio lists
// them for the game itself (textures\index.txt)
bool App::replace_face(const std::string& file) {
    const fs::path src = u8path(file);
    std::vector<FaceChange> ch;
    std::string err, folder;
    std::error_code ec;
    const FaceDef* f = face_of_name(src);
    if (!f || !face_file_changes(src, ch, err)) err = path_u8(src.filename()) + ": " + (err.empty() ? "not a face file" : err);
    else if (ch.empty()) err = path_u8(src.filename()) + " has the game's own contours: nothing to replace";
    else if (!lib_.ready.load()) err = "the catalog of models is still being made";
    else {
        const std::string up = path_u8(src.parent_path().filename());   // the model's folder it lies in, else the model that wears it
        for (const LibActor& a : lib_.actors)
            if (upper(a.id) == upper(up)) folder = a.id;
        if (folder.empty()) folder = face_model(disc_, lib_, *f, ch[0].costume);
        if (folder.empty()) err = std::string("no model of this disc has the face ") + f->id;
    }
    const fs::path to = f ? work_root() / "characters" / u8path(folder) / u8path(std::string("face_") + f->id + ".json") : fs::path();
    if (err.empty() && !rp_same(src, to)) {
        fs::create_directories(to.parent_path(), ec);
        if (fs::exists(to, ec) && !rep_bin(to)) err = "cannot put away " + path_u8(to);
        else if (!fs::copy_file(src, to, fs::copy_options::overwrite_existing, ec)) err = "cannot write " + path_u8(to);
    }
    if (!err.empty()) {
        status_ = "Replace: " + err;
        return false;
    }
    std::string said;
    for (const FaceChange& c : ch) said += (said.empty() ? "" : "; ") + strfmt("costume %d: ", c.costume) + c.parts;
    rep_after(false, true);
    faces_taken(f->id);   // (S192) the section Faces shows it
    rep_note_ = "Replaced: " + work_label() + "\\characters\\" + folder + "\\" + path_u8(to.filename()) + " (" + said + ")";
    status_ = rep_note_ + ". Listing it for the game (textures\\index.txt)";
    return true;
}

void App::replace_revert() {
    rep_refresh(true);
    const RepTarget t = rep_;
    if (!t.kind || t.have.empty()) return;
    int away = 0;
    std::string err;
    if (t.kind == 1) {   // every model the game could take there and the files they name (the studio's export stays)
        int extra = 0;
        away = rep_drop_models(t.dir, t.id, fs::path(), extra, err);
        away += extra;
    } else
        for (const fs::path& p : t.have) {
            if (rep_bin(p)) away++;
            else { err = "cannot put away " + path_u8(p); break; }
        }
    const std::string msg = err.empty() ? strfmt("Reverted to game: %d file(s) into the Recycle Bin, the game's own %s again", away, t.what.c_str())
                                        : "Revert to game: " + err;
    const bool tex = (t.kind == 2 || t.kind == 9) && away > 0;   // (S146) out of textures\index.txt by the studio itself
    rep_after(t.build && away > 0 && !tex, tex);
    status_ = msg + (tex ? ". Taking it out of textures\\index.txt" : t.build && away > 0 ? ". The mod is being built" : "");
    if (t.build && away > 0) rep_note_ = msg;
    if (!rep_probe_.empty()) rep_log_ += "  " + msg + "\n";
}

// ---------------------------------------------------------------- --replace-probe <dir> (checks)
// With --select <FILE> --item <kind:...> and --mods <a temporary folder>: your file made in <dir>\src, Replace (the box first
// when there is no mod: Create and replace), what the game will take checked (the file in its place, the model the game takes
// there, the build's list, the sound the view plays), a model a second time from another format, then Revert to game (the files
// in <dir>\bin, the game's own again). replace_probe.txt and studio shots in <dir>
void App::replace_probe() {
    if (rep_probe_step_ >= 100) return;
    if (rep_probe_wait_ > 0) { rep_probe_wait_--; return; }
    const fs::path dir = u8path(rep_probe_), src = dir / "src";
    std::error_code ec;
    auto log = [&](const std::string& s) { rep_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) rep_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", rep_probe_fail_ ? "RESULT FAIL" : "RESULT OK", rep_probe_fail_));
        write_text(dir / "replace_probe.txt", rep_log_);
        rep_probe_step_ = 100;
    };
    auto settled = [&] { return !job_ && !tix_busy() && !mod_open_ && mod_after_ == MOD_NONE && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup); };
    auto media_file = [&]() -> fs::path { return mv_media_.sel == sel_ && mv_media_.state == 1 ? mv_media_.file.file : fs::path(); };
    static int waited = 0, conv0 = 0;   // conv0 (S146): Rebuild mod's runs before the replace
    switch (rep_probe_step_) {
    case 0: {   // the selection, its target
        const bool ui_pic = !iface_pic_picked().empty();   // (S140) --select page:ui:map/<id>: an Interface picture, no file picked
        const bool tl_pic = !sel_.f && sel_folder_ == kPageTexLib && texlib_sel().f != nullptr;   // (S142) --item tl:<owner>:<n>
        if ((!sel_.f && !ui_pic && !tl_pic) || !lib_.ready.load() || job_ || (sel_.f && built_ != sel_)) return;
        fs::create_directories(src, ec);
        rep_refresh(true);
        log("selection: " + (sel_.f ? sel_.f->name : sel_folder_) + strfmt(" kind %d a %d b %d", (int)sel_.k, sel_.a, sel_.b));
        log(strfmt("target: kind %d, what \"%s\", folder %s, name \"%s\", id \"%s\", build %d, have %d", rep_.kind, rep_.what.c_str(),
                   path_u8(rep_.dir).c_str(), rep_.name.c_str(), rep_.id.c_str(), rep_.build ? 1 : 0, (int)rep_.have.size()));
        if (!rep_.note.empty()) log("note: " + rep_.note);
        check(rep_.kind != 0, "a target for the selection" + (rep_.kind ? std::string() : ": " + rep_.why));
        check(replace_width() > 0, "Replace... is on the header");
        if (!rep_.kind) { finish(); return; }
        fs::path file;
        if (rep_.kind == 1) {   // an OBJ cube with its material and picture
            std::vector<uint32_t> px(16 * 16);
            for (int i = 0; i < 256; i++) px[(size_t)i] = ((i / 16 + i % 16) & 1) ? 0xFF2040E0u : 0xFFE0E0E0u;
            write_png(src / "cube.png", 16, 16, px.data());
            write_text(src / "cube.mtl", "newmtl skin\nKd 1 1 1\nmap_Kd cube.png\n");
            std::string o = "mtllib cube.mtl\no cube\n";
            for (int i = 0; i < 8; i++) o += strfmt("v %d %d %d\n", (i & 1) ? 100 : -100, (i & 2) ? 200 : 0, (i & 4) ? 100 : -100);
            o += "vt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nusemtl skin\n";
            static const int q[6][4] = {{1, 3, 4, 2}, {5, 6, 8, 7}, {1, 2, 6, 5}, {3, 7, 8, 4}, {1, 5, 7, 3}, {2, 4, 8, 6}};
            for (auto& fc : q) o += strfmt("f %d/1 %d/2 %d/3 %d/4\n", fc[0], fc[1], fc[2], fc[3]);
            write_text(src / "cube.obj", o);
            file = src / "cube.obj";
        } else if (rep_.kind <= 4 || rep_.kind == 9) {   // a picture of its own size: a texture twice as big, a screen 640 x 480, an
            int w = 64, h = 64;                           // item 192 x 128, (S140) an Interface picture twice as big
            if (rep_.kind == 2) { w = std::max(2, rep_.crop.w() * 2); h = std::max(2, rep_.crop.h() * 2); }
            if (rep_.kind == 9) {
                iface_pic_file(fs::path(), iface_pic_picked(), &w, &h);
                w = std::max(2, w * 2);
                h = std::max(2, h * 2);
            }
            if (rep_.kind == 3) { w = 640; h = 480; }
            if (rep_.kind == 4) { w = 192; h = 128; }
            std::vector<uint32_t> px((size_t)w * h);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) px[(size_t)y * w + x] = 0xFF000000u | (uint32_t)(x * 255 / w) | (uint32_t)(y * 255 / h) << 8 | 0x600000u;
            write_png(src / "picture.png", w, h, px.data());
            file = src / "picture.png";
        } else if (rep_.kind <= 7) {   // a WAV: 1 s of 440 Hz, 22050 Hz mono
            std::vector<int16_t> pcm(22050);
            for (size_t i = 0; i < pcm.size(); i++) pcm[i] = (int16_t)(8000 * std::sin(i * 2 * 3.14159265 * 440 / 22050));
            write_wav(src / "sound.wav", pcm.data(), pcm.size(), 1, 22050);
            file = src / "sound.wav";
        } else {   // an MP4: 1 s, 64 x 48, its sound 44100 Hz stereo
            std::vector<int16_t> pcm(44100 * 2);
            for (size_t i = 0; i < pcm.size(); i++) pcm[i] = (int16_t)(6000 * std::sin((i / 2) * 2 * 3.14159265 * 330 / 44100));
            std::string err;
            const bool ok = write_mp4(src / "movie.mp4", 64, 48, 30.0, 30, [](int i, std::vector<uint32_t>& f) {
                f.assign(64 * 48, 0xFF000000u | (uint32_t)(i * 8) << 8);
                return true;
            }, pcm, 2, 44100, err);
            check(ok, "an MP4 made for it" + (ok ? std::string() : ": " + err));
            file = src / "movie.mp4";
        }
        log("file: " + path_u8(file));
        // 15.12.2026 (S140, the audit 15.12 Sh1): as the file dropped on the window - drop_replace checks the pick fits, then Replace...
        conv0 = convert_n_;
        const int dk = drop_kind(file);
        log(strfmt("dropped: drop kind %d", dk));
        drop_replace(path_u8(file), dk);
        if (mod_after_ == MOD_REPLACE) {   // no mod: the box asks the name - Create and replace
            log("the box asks the name of the mod (Create and replace)");
            snprintf(mod_name_, sizeof mod_name_, "%s", "Probe Replace");
            mod_probe_press_ = 1;
        }
        waited = 0;
        rep_probe_step_ = 1;
        rep_probe_wait_ = 4;
        return;
    }
    case 1: {   // replaced: what the game will take
        if (!settled()) return;
        waited++;
        const fs::path want = rep_.kind == 1 ? rep_.dir / u8path(rep_.id + ".obj") : rep_.dir / u8path(rep_.name);
        bool seen = true;
        if (rep_.kind >= 5 && rep_.kind <= 8) seen = rp_same(media_file(), want);   // the view plays it (the folders looked at again)
        if (rep_.kind == 1) seen = mv_leaf_e_ && rp_same(mv_leaf_e_->file, want);   // the status bar names it
        if (!seen && waited < 600) return;
        if (waited == 1) { rep_probe_wait_ = 30; return; }   // the views read it
        check(!set_.work.empty() && rp_under(rep_.dir, mods_root()) && !rp_same(work_root(), mods_root()), "into a mod of its own: " + work_label());
        check(fs::is_regular_file(want, ec), "the file in its place: " + path_u8(want));
        switch (rep_.kind) {
        case 1: {
            check(rp_same(mv_model_in(rep_.dir, rep_.id), want), "the model the game takes there: " + path_u8(mv_model_in(rep_.dir, rep_.id).filename()));
            check(fs::is_regular_file(rep_.dir / "cube.mtl", ec) && fs::is_regular_file(rep_.dir / "cube.png", ec), "its material and picture next to it");
            check(seen && mv_leaf_grey_, "the status bar says the game takes the OBJ and this view shows the game's model: " + mv_leaf_note_);
            break;
        }
        case 2: {
            Bytes b;
            const bool listed = read_file(work_root() / "textures" / "index.txt", b) &&
                                std::string(b.begin(), b.end()).find(rep_.name) != std::string::npos;
            check(listed, "the build lists it (textures\\index.txt)");
            check(convert_n_ == conv0, "no Rebuild after it: the studio listed it itself");
            int w = 0, h = 0;
            std::vector<uint32_t> px;
            std::string e;
            const bool ok = rp_picture(want, w, h, px, e) && w == rep_.crop.w() * 2;
            check(ok, strfmt("a PNG of its size: %dx%d", w, h));
            break;
        }
        case 3: {
            Bytes b;
            const Sel ts = !sel_.f && sel_folder_ == kPageTexLib ? texlib_sel() : sel_;   // (S147) picked on All textures too
            const std::string line = (ts.f ? ts.f->stem : std::string("?")) + "/" + rep_.name;
            check(read_file(work_root() / "screens" / "index.txt", b) && upper(std::string(b.begin(), b.end())).find(upper(line)) != std::string::npos,
                  "the build lists the 640 x 480 picture (screens\\index.txt " + line + ")");
            break;
        }
        case 4: {
            int w = 0, h = 0;
            std::vector<uint32_t> px;
            std::string e;
            const bool ok = rp_picture(want, w, h, px, e) && w == kItemW && h == kItemH;
            check(ok, strfmt("made %dx%d", w, h));
            const Sel ts = !sel_.f && sel_folder_ == kPageTexLib ? texlib_sel() : sel_;   // (S147) picked on All textures too
            const std::string fn = ts.f ? ts.f->name : std::string("?");
            check(fs::is_regular_file(work_root() / "items" / u8path(fn), ec), "the build made items\\" + fn);
            break;
        }
        case 9: {   // (S140) an Interface picture: its PNG as made, the build lists it (textures\index.txt: the game takes it)
            int w = 0, h = 0, gw = 0, gh = 0;
            std::vector<uint32_t> px;
            std::string e;
            iface_pic_file(fs::path(), iface_pic_picked(), &gw, &gh);
            const bool ok = rp_picture(want, w, h, px, e) && w == gw * 2 && h == gh * 2;
            check(ok, strfmt("a PNG of its size: %dx%d (the game's %dx%d)", w, h, gw, gh));
            Bytes b;
            const std::string line = "ui/" + path_u8(rep_.dir.filename()) + "/" + rep_.name;   // (S150) ui/map or ui/icons
            const bool listed = read_file(work_root() / "textures" / "index.txt", b) &&
                                std::string(b.begin(), b.end()).find(line) != std::string::npos;
            check(listed, "the build lists it (textures\\index.txt " + line + ")");
            check(convert_n_ == conv0, "no Rebuild after it: the studio listed it itself");
            break;
        }
        default:
            check(seen, "the view plays it from the mod: " + path_u8(media_file()));
            break;
        }
        check(!rep_.have.empty(), "Revert to game... is offered");
        snap_path = path_u8(dir / "1_replaced.png");
        rep_probe_step_ = rep_.kind == 1 ? 2 : 4;
        rep_probe_wait_ = 2;
        waited = 0;
        return;
    }
    case 2: {   // a model again, from a glTF this time: the OBJ goes, the glTF with its .bin and picture comes
        const float pos[4][3] = {{-100, 0, 0}, {100, 0, 0}, {100, 200, 0}, {-100, 200, 0}};
        const float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
        const uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
        Bytes bin(48 + 32 + 12 + 4, 0);
        memcpy(bin.data(), pos, 48);
        memcpy(bin.data() + 48, uv, 32);
        memcpy(bin.data() + 80, idx, 12);
        write_file(src / "plane.bin", bin.data(), bin.size());
        std::vector<uint32_t> px(8 * 8, 0xFF30C030u);
        write_png(src / "plane_tex.png", 8, 8, px.data());
        json j = {{"asset", {{"version", "2.0"}}},
                  {"scene", 0},
                  {"scenes", json::array({{{"nodes", {0}}}})},
                  {"nodes", json::array({{{"mesh", 0}, {"name", "plane"}}})},
                  {"meshes", json::array({{{"primitives", json::array({{{"attributes", {{"POSITION", 0}, {"TEXCOORD_0", 1}}}, {"indices", 2}, {"material", 0}}})}}})},
                  {"materials", json::array({{{"pbrMetallicRoughness", {{"baseColorTexture", {{"index", 0}}}}}}})},
                  {"textures", json::array({{{"source", 0}}})},
                  {"images", json::array({{{"uri", "plane_tex.png"}}})},
                  {"buffers", json::array({{{"uri", "plane.bin"}, {"byteLength", (int)bin.size()}}})},
                  {"bufferViews", json::array({{{"buffer", 0}, {"byteOffset", 0}, {"byteLength", 48}},
                                               {{"buffer", 0}, {"byteOffset", 48}, {"byteLength", 32}},
                                               {{"buffer", 0}, {"byteOffset", 80}, {"byteLength", 12}}})},
                  {"accessors", json::array({{{"bufferView", 0}, {"componentType", 5126}, {"count", 4}, {"type", "VEC3"}, {"min", {-100, 0, 0}}, {"max", {100, 200, 0}}},
                                             {{"bufferView", 1}, {"componentType", 5126}, {"count", 4}, {"type", "VEC2"}},
                                             {{"bufferView", 2}, {"componentType", 5123}, {"count", 6}, {"type", "SCALAR"}}})}};
        write_text(src / "plane.gltf", j.dump(1));
        log("file: " + path_u8(src / "plane.gltf"));
        replace_start(path_u8(src / "plane.gltf"));
        rep_probe_step_ = 3;
        rep_probe_wait_ = 4;
        return;
    }
    case 3: {
        if (!settled()) return;
        waited++;
        const fs::path want = rep_.dir / u8path(rep_.id + ".gltf");
        const bool drawn = mv_leaf_e_ && !mv_leaf_grey_ && rp_same(mv_leaf_e_->file, want);
        if (!drawn && waited < 600) return;
        check(drawn, "the view draws the glTF of the mod (the status bar names it): " + mv_leaf_note_);
        snap_path = path_u8(dir / "1b_gltf.png");
        check(rp_same(mv_model_in(rep_.dir, rep_.id), want), "the glTF is the model the game takes there now");
        check(!fs::exists(rep_.dir / u8path(rep_.id + ".obj"), ec), "the OBJ before it went to the bin");
        check(!fs::exists(rep_.dir / "cube.mtl", ec) && !fs::exists(rep_.dir / "cube.png", ec), "the OBJ's material and picture with it");
        check(fs::is_regular_file(rep_.dir / "plane.bin", ec) && fs::is_regular_file(rep_.dir / "plane_tex.png", ec), "its .bin and picture next to it");
        rep_probe_step_ = 4;
        rep_probe_wait_ = 3;
        waited = 0;
        return;
    }
    case 4: {   // Revert to game
        if (!settled()) return;
        const std::vector<fs::path> had = rep_.have;
        replace_revert();
        log(strfmt("revert: %d file(s) the package had", (int)had.size()));
        rep_probe_step_ = 5;
        rep_probe_wait_ = 4;
        waited = 0;
        return;
    }
    case 5: {
        if (!settled()) return;
        waited++;
        if (rep_.kind >= 5 && !media_file().empty() && waited < 600) return;   // the view lets go of it
        if (waited == 1) { rep_probe_wait_ = 30; return; }
        rep_refresh(true);
        check(rep_.have.empty(), "nothing of it left in the package");
        if (rep_.kind == 1) {
            check(mv_model_in(rep_.dir, rep_.id).empty(), "no model the game takes there");
            int left = 0;
            for (auto& e : fs::directory_iterator(rep_.dir, ec)) left += e.is_regular_file(ec) ? 1 : 0;
            check(left == 0, strfmt("the files the model named went with it (%d left in its folder)", left));
        }
        if (rep_.kind >= 5 && rep_.kind <= 8) check(media_file().empty(), "the view plays the game's own");
        if (rep_.kind == 2 || rep_.kind == 9) {   // (S140) an Interface picture too
            Bytes b;
            const bool listed = read_file(work_root() / "textures" / "index.txt", b) &&
                                std::string(b.begin(), b.end()).find(rep_.name) != std::string::npos;
            check(!listed, "the build lists it no more");
            check(convert_n_ == conv0, "no Rebuild after Revert either");
        }
        int in_bin = 0;
        for (auto& e : fs::directory_iterator(dir / "bin", ec)) in_bin += e.is_regular_file(ec) ? 1 : 0;
        check(in_bin > 0, strfmt("the files went to the bin (%d there)", in_bin));
        snap_path = path_u8(dir / "2_reverted.png");
        rep_probe_step_ = 6;
        rep_probe_wait_ = 2;
        return;
    }
    default:
        finish();
        return;
    }
}

}  // namespace dc
