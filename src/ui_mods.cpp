// 01.11.2026 (STUDIO_REVIEW_1101 item 20, player: "the editor window should show the applied mods: if I replaced a model, the
// editor shows the replaced model; textures too"). The models of mods in the 3D views as the game draws them: the file the
// game takes for a model (the build's index.txt first, then a model put under its name, names.txt order), the layers of mods
// in the game's order (the last pack that is on wins). Read in their own thread (mods_view.h), drawn in place of the game's model:
// a room's groups and pieces, the items on its floor, its enemies at their places; a model's leaf of the tree in the view's
// pose. Only the view: the build and the files of mods stay as they are.
#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <sstream>

#include "i18n.h"
#include "pieces.h"
#include "script.h"
#include "ui.h"

namespace dc {

// (02.11.2026, item 20, the rest: the layers in the game's order are found in the scanning thread now - mods_scan.cpp)
static std::string mv_rel(const fs::path& f, const fs::path& layer, const std::string& lname) {
    std::string r = path_u8(f.lexically_relative(layer));
    std::replace(r.begin(), r.end(), '/', '\\');
    return lname + "\\" + r;
}

// the triangles of a model of mods for the view: at a place (m: turn by rows, then place, mm) or as they are; a batch per material
static void mv_geo(const MvEntry& e, const float* m, std::vector<View3D::ModVtx>& v, std::vector<View3D::ModBatch>& b) {
    const MvMesh& me = e.mesh;
    const int nt = me.ntris();
    std::map<int, std::vector<int>> by;
    for (int t = 0; t < nt; t++) by[t < (int)me.tmat.size() ? me.tmat[(size_t)t] : -1].push_back(t);
    for (auto& kv : by) {
        View3D::ModBatch bt;
        const MvMat* mat = kv.first >= 0 && kv.first < (int)me.mats.size() ? &me.mats[(size_t)kv.first] : nullptr;
        if (mat) {
            if (mat->pic >= 0 && mat->pic < (int)e.gl.size()) bt.tex = e.gl[(size_t)mat->pic];
            memcpy(bt.col, mat->col, sizeof bt.col);
        }
        bt.first = (int)v.size();
        for (int t : kv.second)
            for (int k = 0; k < 3; k++) {
                const size_t i = me.idx[(size_t)t * 3 + (size_t)k];
                if ((i + 1) * 3 > me.pos.size()) continue;
                View3D::ModVtx x;
                const float* p = &me.pos[i * 3];
                const float zero[3] = {0, 0, 0};
                const float* n = (i + 1) * 3 <= me.nrm.size() ? &me.nrm[i * 3] : zero;
                for (int r = 0; r < 3; r++) {
                    x.p[r] = m ? m[9 + r] + m[r * 3] * p[0] + m[r * 3 + 1] * p[1] + m[r * 3 + 2] * p[2] : p[r];
                    x.n[r] = m ? m[r * 3] * n[0] + m[r * 3 + 1] * n[1] + m[r * 3 + 2] * n[2] : n[r];
                }
                if ((i + 1) * 2 <= me.uv.size()) { x.uv[0] = me.uv[i * 2]; x.uv[1] = me.uv[i * 2 + 1]; }
                if ((i + 1) * 4 <= me.col.size()) {   // COLOR_0 1.0 = the game's 0x80 (the shader doubles it)
                    for (int c = 0; c < 3; c++) x.c[c] = (uint8_t)std::clamp(me.col[i * 4 + (size_t)c] * 127.5f + 0.5f, 0.0f, 255.0f);
                    x.c[3] = (uint8_t)std::clamp(me.col[i * 4 + 3] * 255.0f + 0.5f, 0.0f, 255.0f);
                }
                if ((i + 1) * 4 <= me.jb.size() && (i + 1) * 4 <= me.jw.size())
                    for (int c = 0; c < 4; c++) { x.jb[c] = me.jb[i * 4 + (size_t)c]; x.jw[c] = me.jw[i * 4 + (size_t)c]; }
                v.push_back(x);
            }
        bt.count = (int)v.size() - bt.first;
        if (bt.count) b.push_back(bt);
    }
}

static const char* mv_state_word(const MvEntry& e) {
    switch (e.state.load()) {
    case 0: return "reading";
    case 1: return e.mesh.ntris() ? "drawn" : "drawn (no triangles: the game's model hidden)";
    case 2: return "the same as the game's model (the game's drawn)";
    case 3: return "FBX / OBJ: the game takes it, the view shows the game's model";
    case 4: return "not in this file (the game's drawn)";
    default: return "cannot be read (the game's drawn)";
    }
}

// 02.11.2026 (item 20, the rest; finding #7 of the item 20 review: the folders were read here on the UI thread every 2 s). Every
// frame: the finished look of the scanning thread taken (mods_scan.h: the layers in the game's order, the build's lists, the
// model folders with their stamps, the pictures and sounds) - the models resolved go and are asked again from it (no folder is
// read here; a model read again only when its folder's stamp changed); another look asked about every 2 s while a view shows
// mods (mv_want_frame_). The places of models under their names once per catalog
void App::mods_rescan() {
    const double now = ImGui::GetTime();
    bool fresh = false;
    if (MvScanP s = mv_scanner_.take()) {
        mv_scan_ = s;
        mv_scan_no_++;
        mv_res_.clear();
        // (01.11.2026, item 20 review: the game's order backwards - the last pack that is on wins, its own files last; the work
        // folder has no place of its own, a pack that is off is not drawn, as in the game)
        mv_layers_ = s->layers;
        mv_layer_names_ = s->names;
        fresh = true;
        if (mods_probe_ && sel_.f && sel_.f->cat == "rooms") mods_probe_write();   // 02.11.2026 (b2 fixes): the probe's report with this look's layers and error
    }
    const bool can = view_mods_ && !(set_.mods.empty() && set_.base.empty());
    if (can && frame_no - mv_want_frame_ <= 2 && !mv_scanner_.busy() && now - mv_scan_t_ > 2.0) {
        mv_scan_t_ = now;
        mv_scanner_.request(&disc_, mods_root());
    }
    if (!mv_names_ok_ && lib_.ready.load()) {   // names.txt as the catalog writes it (library.cpp names_text): actors, meshes, rooms
        mv_res_.clear();
        mv_names_.clear();
        for (size_t i = 0; i < lib_.actors.size(); i++) {
            const LibActor& a = lib_.actors[i];
            mv_names_[{0, a.key}].push_back({"characters/" + a.id, a.id, "", 0, (int)i, -1});
        }
        for (size_t i = 0; i < lib_.meshes.size(); i++) {
            const LibMesh& m = lib_.meshes[i];
            for (size_t g = 0; g < m.keys.size(); g++)
                mv_names_[{1, m.keys[g]}].push_back({m.cat + "/" + m.id, m.id, m.keys.size() > 1 ? strfmt("group_%02d", (int)g) : std::string(), 1,
                                                     (int)i, (int)g});
        }
        for (size_t i = 0; i < lib_.rooms.size(); i++) {
            const LibRoom& r = lib_.rooms[i];
            if (!r.f) continue;
            for (size_t g = 0; g < r.keys.size(); g++)
                mv_names_[{1, r.keys[g]}].push_back({"rooms/" + r.f->stem, r.f->stem, r.keys.size() > 1 ? strfmt("group_%02d", (int)g) : std::string(),
                                                     2, (int)i, (int)g});
        }
        mv_names_ok_ = true;
    }
    if (!fresh) return;
    // models not wanted for a while go with their pictures
    for (auto it = mv_cache_.begin(); it != mv_cache_.end();) {
        if (now - it->second.used > 20.0) {
            if (it->second.e) for (unsigned t : it->second.e->gl) glDeleteTextures(1, &t);
            it = mv_cache_.erase(it);
        } else ++it;
    }
}

MvEntryP App::mods_entry(const fs::path& file, const std::string& rel, const std::string& node, bool actor, const DiscFile* cf, int cpart,
                         int cgroup, uint64_t stamp) {
    const std::string ck = path_u8(file) + "|" + node + strfmt("|%p|%d|%d", (const void*)cf, cpart, cgroup);
    MvCached& c = mv_cache_[ck];
    c.used = ImGui::GetTime();
    if (c.e && c.e->stamp == stamp) return c.e;
    if (c.e) for (unsigned t : c.e->gl) glDeleteTextures(1, &t);   // the file changed: read again
    auto e = std::make_shared<MvEntry>();
    e->file = file;
    e->rel = rel;
    e->node = node;
    e->stamp = stamp;
    e->actor = actor;
    e->cf = cf;
    e->cpart = cpart;
    e->cgroup = cgroup;
    c.e = e;
    mv_load_.push(&disc_, e);
    return e;
}

MvEntryP App::mods_model(int kind, uint64_t key) {
    const auto k = std::make_pair(kind, key);
    auto r = mv_res_.find(k);
    if (r != mv_res_.end()) return r->second;
    MvEntryP e;
    const MvScan* s = mv_scan_.get();   // 02.11.2026 (item 20, the rest): what the scanning thread found (no folder read here)
    if (!s) return nullptr;             // (none yet: asked again once it comes, mv_res_ is not kept)
    auto ii = s->idx.find(k);
    if (ii != s->idx.end() && ii->second.exists && ii->second.layer < (int)mv_layers_.size()) {   // the build's list: its decision already
        const fs::path& lay = mv_layers_[(size_t)ii->second.layer];
        const fs::path f = lay / u8path(ii->second.rel);
        e = mods_entry(f, mv_rel(f, lay, mv_layer_names_[(size_t)ii->second.layer]), ii->second.node, kind == 0, nullptr, -1, -1, ii->second.stamp);
    }
    auto ni = e ? mv_names_.end() : mv_names_.find(k);
    if (ni != mv_names_.end())   // under its name: the first place that has a model, the last pack's first
        for (const MvCand& c : ni->second) {
            for (size_t li = 0; li < mv_layers_.size() && !e; li++) {
                auto di = s->dirs.find(strfmt("%d|", (int)li) + upper(c.dir));
                if (di == s->dirs.end() || di->second.model.empty()) continue;
                const fs::path& f = di->second.model;
                const uint64_t st = di->second.stamp;
                const DiscFile* cf = nullptr;
                int cpart = -1;
                if (c.what == 0 && c.lib < (int)lib_.actors.size()) { cf = lib_.actors[(size_t)c.lib].at.f; cpart = lib_.actors[(size_t)c.lib].at.part; }
                else if (c.what == 1 && c.lib < (int)lib_.meshes.size()) { cf = lib_.meshes[(size_t)c.lib].at.f; cpart = lib_.meshes[(size_t)c.lib].at.part; }
                else if (c.what == 2 && c.lib < (int)lib_.rooms.size()) cf = lib_.rooms[(size_t)c.lib].f;
                if (!cf) continue;
                e = mods_entry(f, mv_rel(f, mv_layers_[li], mv_layer_names_[li]), c.node, c.what == 0, cf, cpart, c.gi, st);
            }
            if (e) break;
        }
    mv_res_[k] = e;
    return e;
}

bool App::mods_gl(MvEntry& e) {
    if (e.gl_done) return true;
    if (e.state.load() != 1) return false;
    for (const MvPic& p : e.mesh.pics) {
        unsigned t = 0;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);   // as the pictures of mods (ui_textures.cpp gl_picture)
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, p.repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, p.repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        if (p.w > 0 && p.h > 0 && p.rgba.size() >= (size_t)p.w * (size_t)p.h * 4) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p.w, p.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, p.rgba.data());
            gl::GenerateMipmap(GL_TEXTURE_2D);
        }
        e.gl.push_back(t);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    for (MvPic& p : e.mesh.pics) std::vector<uint8_t>().swap(p.rgba);   // in GL now
    e.gl_done = true;
    return true;
}

void App::mods_free() {
    for (auto& kv : mv_cache_)
        if (kv.second.e) {
            for (unsigned t : kv.second.e->gl) glDeleteTextures(1, &t);
            kv.second.e->gl.clear();
        }
    mv_cache_.clear();
    mv_res_.clear();
    mv_inst_.clear();
    mv_room_keys_.clear();
    mv_drawn_.clear();
    mv_leaf_e_.reset();   // 01.11.2026 (item 20 review)
    mv_leaf_note_.clear();
    mv_off_t_ = -1;
    view_mod_models_ = 0;
    mv_hidden_tris_ = 0;
    mv_inst_ver_++;
    mv_scan_t_ = -100;
}

std::string App::mods_keys_sig(const std::vector<std::pair<int, uint64_t>>& keys) {
    std::string s = "r";
    for (auto& k : keys) {
        const MvEntryP e = mods_model(k.first, k.second);
        s += e ? strfmt(",%p:%d", (const void*)e.get(), e->ready() ? 1 : 0) : std::string(",-");
    }
    return s;
}

// the room view (room_view_tris, after pick_fill): the game's triangles of every model of mods ready go, its model stands in
// their place - a group of the room as it is or where a piece / an item puts it, the common item box at its items, an enemy at
// its place and facing (its rest pose); 01.11.2026 (item 20 review): a click finds the model drawn (pick_tris_ again)
void App::mods_room(Loaded& L, std::vector<MTri>& out, const std::vector<int>& src, size_t n_room, size_t n_box, const json& all,
                    const std::vector<MvActorAt>& actors) {
    mv_inst_.clear();
    mv_room_keys_.clear();
    mv_hidden_tris_ = 0;
    mv_inst_ver_++;
    const bool can = view_mods_ && !(set_.mods.empty() && set_.base.empty());
    if (!can || !lib_.ready.load()) { mv_room_sig_ = can ? "wait" : "off"; return; }
    mv_want_frame_ = frame_no;   // 02.11.2026 (item 20, the rest): the folders looked at in their own thread (mods_rescan)
    std::set<std::pair<int, uint64_t>> seen;
    auto want = [&](int kind, uint64_t key) {
        if (seen.insert({kind, key}).second) mv_room_keys_.push_back({kind, key});
        return mods_model(kind, key);
    };
    std::vector<char> drop(out.size(), 0);
    const MeshPart* mp = nullptr;
    for (auto& m : L.c.meshes) if (m.kind == "room" && m.block >= 0) { mp = &m; break; }
    const int np = (int)L.ed.pieces.size();
    if (mp && mp->block < (int)L.c.blocks.size()) {
        const RamBlock& b = L.c.blocks[(size_t)mp->block];
        std::vector<MvEntryP> ge(mp->hdrs.size());
        std::vector<char> asked(mp->hdrs.size(), 0);
        std::set<std::pair<int, int>> placed;
        for (size_t i = 0; i < n_room && i < out.size(); i++) {
            const int g = out[i].group;
            if (g < 0 || g >= (int)mp->hdrs.size()) continue;
            if (!asked[(size_t)g]) { asked[(size_t)g] = 1; ge[(size_t)g] = want(1, group_key_blk(b.data, b.dest, mp->hdrs[(size_t)g], false)); }
            const MvEntryP& e = ge[(size_t)g];
            if (!e || !e->ready()) continue;
            drop[i] = 1;
            const int s = i < src.size() ? src[i] : -1;
            if (!placed.insert({g, s}).second) continue;
            MvInst in;
            in.e = e;
            const float id[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
            memcpy(in.m, id, sizeof in.m);
            in.how = strfmt("room group %d as it is", g);
            if (i < pick_tris_.size()) { in.pkind = pick_tris_[i].kind; in.powner = pick_tris_[i].owner; in.prec = pick_tris_[i].rec; }
            in.pgroup = (uint16_t)g;
            if (s >= 0 && s < (int)all.size()) {
                const json& p = all[(size_t)s];
                piece_rot(p.value("rx", 0), p.value("ry", 0), p.value("rz", 0), in.m);
                in.m[9] = (float)p.value("x", 0); in.m[10] = (float)p.value("y", 0); in.m[11] = (float)p.value("z", 0);
                in.how = strfmt("%s (group %d) at %d,%d,%d turn %d,%d,%d", s < np ? "piece" : "item model", g, p.value("x", 0), p.value("y", 0),
                                p.value("z", 0), p.value("rx", 0), p.value("ry", 0), p.value("rz", 0));
            }
            mv_inst_.push_back(in);
        }
    }
    if (n_box > n_room) {   // the common item box (CORE): one per item that has it, in the items' order (as pick_fill)
        const uint64_t bk = mods_core_box_key();
        const MvEntryP e = bk ? want(1, bk) : nullptr;
        if (e && e->ready()) {
            for (size_t i = n_room; i < n_box && i < out.size(); i++) drop[i] = 1;
            for (size_t k = (size_t)np; k < all.size(); k++) {
                const json& m = all[k];
                if (!m.value("core_box", false)) continue;
                MvInst in;
                in.e = e;
                piece_rot(m.value("rx", 0), m.value("ry", 0), m.value("rz", 0), in.m);
                in.m[9] = (float)m.value("x", 0); in.m[10] = (float)m.value("y", 0); in.m[11] = (float)m.value("z", 0);
                in.how = strfmt("item box at %d,%d,%d", m.value("x", 0), m.value("y", 0), m.value("z", 0));
                in.pkind = 3;
                in.powner = m.value("index", -1);
                mv_inst_.push_back(in);
            }
        }
    }
    for (const MvActorAt& a : actors) {
        const MvEntryP e = want(0, a.key);
        if (!e || !e->ready()) continue;
        for (size_t i = a.from; i < a.to && i < out.size(); i++) drop[i] = 1;
        MvInst in;
        in.e = e;
        memcpy(in.m, a.m, sizeof in.m);
        in.how = a.how;
        in.pkind = 4;
        mv_inst_.push_back(in);
    }
    // 01.11.2026 (item 20 review): a click finds what is drawn - the hidden game triangles go from pick_tris_ (pick_fill: one per
    // triangle of out, in its order), each model of mods comes in with the whose of what it stands for (no picture: solid)
    if (pick_tris_.size() == out.size()) {
        size_t pw = 0;
        for (size_t i = 0; i < pick_tris_.size(); i++)
            if (!drop[i]) pick_tris_[pw++] = pick_tris_[i];
        pick_tris_.resize(pw);
        for (const MvInst& in : mv_inst_) {
            const MvMesh& me = in.e->mesh;
            for (int t = 0; t < me.ntris(); t++) {
                float v[3][3];
                bool ok = true;
                for (int k = 0; k < 3 && ok; k++) {
                    const size_t vi = me.idx[(size_t)t * 3 + (size_t)k];
                    if ((vi + 1) * 3 > me.pos.size()) { ok = false; break; }
                    const float* p = &me.pos[vi * 3];
                    for (int r = 0; r < 3; r++) v[k][r] = in.m[9 + r] + in.m[r * 3] * p[0] + in.m[r * 3 + 1] * p[1] + in.m[r * 3 + 2] * p[2];
                }
                if (!ok) continue;
                PickTri q{};
                for (int r = 0; r < 3; r++) { q.a[r] = v[0][r]; q.e1[r] = v[1][r] - v[0][r]; q.e2[r] = v[2][r] - v[0][r]; }
                q.tpage = 0xFFFF;
                q.group = in.pgroup;
                q.kind = in.pkind;
                q.owner = in.powner;
                q.rec = in.prec;
                pick_tris_.push_back(q);
            }
        }
    }
    size_t w = 0;
    for (size_t i = 0; i < out.size(); i++)
        if (!drop[i]) out[w++] = out[i];
    mv_hidden_tris_ = (int)(out.size() - w);
    out.resize(w);
    mv_room_sig_ = mods_keys_sig(mv_room_keys_);
}

uint64_t App::mods_core_box_key() {
    const FileContent* core = side_content("CORE.DAT");
    if (!core) return 0;
    for (const MeshPart& mp : core->meshes)
        for (size_t k = 0; k < mp.hdrs.size(); k++)
            if (((mp.block_dest + mp.hdrs[k]) & 0x1FFFFFu) == 0x180000u && mp.block >= 0 && mp.block < (int)core->blocks.size())
                return group_key_blk(core->blocks[(size_t)mp.block].data, core->blocks[(size_t)mp.block].dest, mp.hdrs[k], mp.lit);
    return 0;
}

// 01.11.2026 (item 20 review): only with the catalog ready (mods_model takes its lists; another image builds them again)
MvEntryP App::mods_of_group(Loaded& L, int gi) {
    if (!view_mods_ || !mv_names_ok_ || !lib_.ready.load() || gi < 0) return nullptr;
    for (auto& m : L.c.meshes)
        if (m.kind == "room" && m.block >= 0 && m.block < (int)L.c.blocks.size()) {
            if (gi >= (int)m.hdrs.size()) return nullptr;
            const RamBlock& b = L.c.blocks[(size_t)m.block];
            return mods_model(1, group_key_blk(b.data, b.dest, m.hdrs[(size_t)gi], false));
        }
    return nullptr;
}

MvEntryP App::mods_of_enemy(Loaded& L, const json& e) {
    if (!view_mods_ || !mv_names_ok_ || !lib_.ready.load()) return nullptr;
    try {
        uint32_t addr = (uint32_t)std::stoul(e.value("model", std::string("0")), nullptr, 16);
        const FileContent* src = &L.c;
        if (const FkDraw* d = fk_of(L, e)) { src = d->src; addr = d->model; }
        if (!src) return nullptr;
        for (const ActorPart& a : src->actors)
            if (((a.block_dest + a.model.hdr) & 0x1FFFFFu) == (addr & 0x1FFFFFu) && a.block >= 0 && a.block < (int)src->blocks.size())
                return mods_model(0, actor_key_blk(src->blocks[(size_t)a.block].data, src->blocks[(size_t)a.block].dest, a.model.hdr));
    } catch (...) {
    }
    return nullptr;
}

MvEntryP App::mods_of_item(Loaded& L, const json& e) {
    if (!view_mods_ || !mv_names_ok_ || !lib_.ready.load()) return nullptr;
    try {
        const uint32_t grp = (uint32_t)std::stoul(e.value("model_group", std::string("0")), nullptr, 16);
        if (!grp || e.value("hidden", std::string("00000000")) != "00000000") return nullptr;
        for (auto& m : L.c.meshes)
            if (m.kind == "room" && m.block >= 0) {
                for (size_t k = 0; k < m.hdrs.size(); k++)
                    if (((m.block_dest + m.hdrs[k]) & 0x1FFFFFu) == (grp & 0x1FFFFFu)) return mods_of_group(L, (int)k);
                break;
            }
        if ((grp & 0x1FFFFFu) == 0x180000u) {
            const uint64_t k = mods_core_box_key();
            return k ? mods_model(1, k) : nullptr;
        }
    } catch (...) {
    }
    return nullptr;
}

// 02.11.2026 (item 20, the rest): the door the game shows when she goes through a door line (its 48 bytes): byte 38 - the scene
// (the program's table of 160 scenes at 0x800A87D0, their file numbers at 0x800AA0D0: placement.cpp exe_door_scenes_json),
// the file number - an entry {lba, size, ...} of the game's file table at 0x80099310 (12 bytes each: AAA.BIN is 0, DOOR00.DAT 59),
// the file - DOORnn / UPnn / DOWNnn / WIREnnn. A group of its meshes the game draws from mods - drawn, FBX / OBJ or cannot be
// read before the same-as-the-game's ones (a door of two groups may have one replaced)
MvEntryP App::mods_of_door(const uint8_t* door, std::string* scene_file) {
    if (!view_mods_ || !mv_names_ok_ || !lib_.ready.load() || !door || door[38] >= 160) return nullptr;
    mv_want_frame_ = frame_no;   // the folders looked at again while the panel shows
    const ExeImage& x = exe();
    const uint8_t* fp = x.ptr(0x800AA0D0u + 2u * door[38]);
    if (!fp) return nullptr;
    // 02.11.2026 (b2 fixes, finding 7): the scene's file as the Door scenes table has it now (edited, saved in door_scenes.json or
    // not yet - the build writes it into the program), the program's own without the table
    int fno = le16(fp);
    if (TabState* t = tab_get("door_scenes"))
        if (t->now.is_array() && door[38] < t->now.size() && t->now[door[38]].contains("file") && t->now[door[38]]["file"].is_number())
            fno = t->now[door[38]]["file"].get<int>();
    const uint32_t fe = fno >= 0 ? 0x80099310u + 12u * (uint32_t)fno : 0;
    if (!fe || !x.has(fe, 8)) return nullptr;
    const uint32_t lba = x.u32(fe);
    const DiscFile* df = nullptr;
    for (const DiscFile& f : disc_.files)
        if (f.lba == lba && f.cat == "doors") df = &f;
    if (!df) return nullptr;
    if (scene_file) *scene_file = df->name;
    const FileContent* c = side_content(df->name);
    if (!c) return nullptr;
    MvEntryP any;
    for (const MeshPart& m : c->meshes)
        if (m.block >= 0 && m.block < (int)c->blocks.size())
            for (size_t g = 0; g < m.hdrs.size(); g++) {
                MvEntryP e = mods_model(1, group_key_blk(c->blocks[(size_t)m.block].data, c->blocks[(size_t)m.block].dest, m.hdrs[g], m.lit));
                if (!e) continue;
                const int st = e->state.load();
                if (st == 1 || st == 3 || st == -1) return e;
                if (!any) any = e;
            }
    return any;
}

// one small button in a panel of a picked enemy / item / piece: the game draws a model of mods for it (a click: its folder, the
// tooltip: its path). 01.11.2026 (item 20 review): one per state - drawn (orange), FBX / OBJ not shown here (grey), cannot be
// read (red, the error in the tooltip; the game draws its own then)
void App::mods_mark(const MvEntryP& e) {
    if (!e) return;
    const int st = e->state.load();
    if (st != 1 && st != 3 && st != -1) return;
    const ImVec4 col = st == 1 ? ImVec4(0.91f, 0.50f, 0.19f, 1) : st == 3 ? ImVec4(0.62f, 0.62f, 0.62f, 1) : ImVec4(1, 0.42f, 0.36f, 1);
    // 02.11.2026 (b2 fixes, finding 21): what happens, as the corner of a picture or a sound says it; the corner's look - a line of
    // text (orange on the theme's orange button looked off)
    const char* lbl = st == 1 ? T("Model from mods", "Модель из модов")
                    : st == 3 ? T("Model from mods: FBX / OBJ, not shown", "Модель из модов: FBX / OBJ, не показана")
                              : T("Model from mods: not used (the game's own)", "Модель из модов: не берётся (родная игры)");
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1, 1, 1, 0.10f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1, 1, 1, 0.18f));
    const bool hit = ImGui::SmallButton((std::string(lbl) + "###mvmark").c_str());
    ImGui::PopStyleColor(4);
    if (ImGui::IsItemHovered()) {
        std::string tip = e->rel;
        if (st == 3) tip += T("\nThe game shows it, this view shows the game's model", "\nИгра его покажет, этот вид - родную модель");
        if (st == -1) tip += std::string(T("\nThe game draws its own: ", "\nИгра рисует родную: ")) + e->err;
        tip += T("\nClick: open its folder", "\nЩелчок: открыть его папку");
        ImGui::SetTooltip("%s", tip.c_str());
    }
    if (hit) open_in_explorer(e->file.parent_path());
}

int App::mods_failed() {
    std::set<const MvEntry*> seen;
    int n = 0;
    for (auto& kv : mv_res_)
        if (kv.second && seen.insert(kv.second.get()).second && kv.second->state.load() == -1) n++;
    return n;
}

// 01.11.2026 (item 20 review): the corner toggle's tooltip - the counts, the models from mods one line each (the ones that
// cannot be read first, in red; up to 8), the layers, what the toggle does
void App::mods_corner_tip() {
    if (!ImGui::BeginTooltip()) return;
    const int nfail = view_mods_ ? mods_failed() : 0;
    ImGui::TextUnformatted(strfmt(T("Textures: %d, models: %d", "Текстуры: %d, модели: %d"), view_mods_ ? view_mod_n_ : 0,
                                  view_mods_ ? view_mod_models_ : 0).c_str());
    const ImVec4 red(1, 0.42f, 0.36f, 1), grey(0.62f, 0.62f, 0.62f, 1);
    if (nfail) {
        ImGui::SameLine();
        ImGui::TextColored(red, "%s", strfmt(T("cannot be read: %d", "не читаются: %d"), nfail).c_str());
    }
    if (view_mods_) mods_scan_note();   // 02.11.2026 (b2 fixes, finding 1)
    if (view_mods_) {
        std::vector<std::pair<int, std::string>> rows;   // 0 cannot be read, 1 drawn, 2 FBX / OBJ
        std::set<const MvEntry*> seen;
        for (auto& kv : mv_res_) {
            const MvEntryP& e = kv.second;
            if (!e || !seen.insert(e.get()).second) continue;
            const std::string name = e->rel + (e->node.empty() ? std::string() : "  " + e->node);
            const int st = e->state.load();
            if (st == -1) rows.push_back({0, name + ": " + T("cannot be read", "не читается") + (e->err.empty() ? std::string() : " - " + e->err)});
            else if (st == 1 && e->ready()) rows.push_back({1, name + strfmt("  (%d)", e->mesh.ntris())});
            else if (st == 3) rows.push_back({2, name + ": " + T("FBX / OBJ, not shown here", "FBX / OBJ, здесь не показана")});
        }
        std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < rows.size() && i < 8; i++)
            ImGui::TextColored(rows[i].first == 0 ? red : rows[i].first == 2 ? grey : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s", rows[i].second.c_str());
        if (rows.size() > 8) ImGui::TextColored(grey, "%s", strfmt(T("+%d more", "ещё %d"), (int)rows.size() - 8).c_str());
    }
    std::string layers;
    for (auto& n : mv_layer_names_) layers += (layers.empty() ? "" : ", ") + n;
    if (!layers.empty()) ImGui::TextUnformatted(strfmt(T("From: %s", "Откуда: %s"), layers.c_str()).c_str());
    ImGui::TextColored(grey, "%s", T("As the game shows them. Off - the game's own. M - on / off",
                                     "Как их покажет игра. Выключено - родные модели и текстуры игры. M - вкл. / выкл."));
    ImGui::EndTooltip();
}

// 01.11.2026 (item 20 review): after a leaf's line in the status bar - its model is from mods (the file, its triangles; a
// click: its folder)
void App::mods_leaf_note() {
    if (mv_leaf_note_.empty() || !mv_leaf_e_ || frame_no - mv_leaf_frame_ > 1) return;
    ImGui::SameLine();
    ImGui::TextColored(mv_leaf_grey_ ? ImVec4(0.62f, 0.62f, 0.62f, 1) : ImVec4(0.91f, 0.50f, 0.19f, 1), "%s", mv_leaf_note_.c_str());
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", (path_u8(mv_leaf_e_->file) + T("\nClick: open its folder", "\nЩелчок: открыть его папку")).c_str());
    if (ImGui::IsItemClicked()) open_in_explorer(mv_leaf_e_->file.parent_path());
}

// with the 3D view, every frame: the models of mods it shows come in (their pictures into GL: one model a frame, all at once in a
// checking shot), the view built again when one is ready or its file changed; a model's leaf - the game's model hidden, the
// model of mods on its skeleton (actors) or in place of its groups (meshes); toggle off - the game's own again
void App::mods_tick(Loaded& L) {
    FileContent& c = L.c;
    const bool can = view_mods_ && !(set_.mods.empty() && set_.base.empty());
    const bool on = can && lib_.ready.load();
    if (on) mv_want_frame_ = frame_no;   // 02.11.2026 (item 20, the rest): the folders looked at in their own thread (mods_rescan)
    mv_gl_pending_ = false;
    int budget = !shot_path.empty() && !slow_mods_ ? 1 << 20 : 1;
    auto upload = [&](const MvEntryP& e) {
        if (!e || e->gl_done || e->state.load() != 1) return;
        if (budget > 0) { budget--; mods_gl(*e); }
        else mv_gl_pending_ = true;
    };
    const bool gen_changed = v3d_.gen() != mv_gen_;
    if (gen_changed) { mv_applied_.clear(); mv_fit_done_ = false; }
    // a leaf's view fitted once to what it shows with its model of mods (one bigger than the game's would stand around the camera)
    auto fit_to = [&](const MvMesh& me, const std::vector<MTri>* keep) {
        if (mv_fit_done_ || me.pos.size() < 3) return;
        if (obj_cam_gen_ == v3d_.gen()) return;   // (S144) the player's camera was put back on this view: it stays
        mv_fit_done_ = true;
        float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
        for (size_t i = 0; i + 2 < me.pos.size(); i += 3)
            for (int k = 0; k < 3; k++) { mn[k] = std::min(mn[k], me.pos[i + (size_t)k]); mx[k] = std::max(mx[k], me.pos[i + (size_t)k]); }
        if (keep)
            for (const MTri& t : *keep)
                for (int v = 0; v < 3; v++) {
                    const float q[3] = {(float)t.v[v].x, (float)t.v[v].y, (float)t.v[v].z};
                    for (int k = 0; k < 3; k++) { mn[k] = std::min(mn[k], q[k]); mx[k] = std::max(mx[k], q[k]); }
                }
        v3d_.fit_box(mn, mx);
    };
    const int na = (int)c.actors.size(), nm = (int)c.meshes.size();
    const bool room = sel_.f == c.file && room_view_sel(c);
    int ai = -1, mi = -1;
    if (sel_.f == c.file && !room) {
        if ((sel_.k == K_MODEL || sel_.k == K_MOTION || (sel_.k == K_PTEX && sel_.a < 10000)) && sel_.a >= 0 && sel_.a < na) ai = sel_.a;
        else if (sel_.k == K_MESH && sel_.a >= 0 && sel_.a < nm) mi = sel_.a;
        else if (sel_.k == K_PTEX && sel_.a >= 10000 && sel_.a - 10000 < nm) mi = sel_.a - 10000;
    }
    std::vector<const MvInst*> drawn;
    bool push = false;
    mv_leaf_wait_.reset();   // 08.11.2026 (S23): a leaf's model of mods this view does not draw (FBX / OBJ, cannot be read)
    auto undrawn = [&](const MvEntryP& e) {
        const int st = e ? e->state.load() : 0;
        if (!mv_leaf_wait_ && (st == 3 || st == -1)) mv_leaf_wait_ = e;
    };
    if (room) {
        if (on) for (auto& k : mv_room_keys_) upload(mods_model(k.first, k.second));
        const std::string sig = !can ? "off" : !on ? "wait" : mods_keys_sig(mv_room_keys_);
        if (sig != mv_room_sig_) room_mesh(L, true);   // mods_room: the keys, models and sig again
        if (mv_inst_ver_ != mv_inst_put_ || v3d_.gen() != mv_gen_) {
            std::vector<View3D::ModVtx> v;
            std::vector<View3D::ModBatch> b;
            for (const MvInst& in : mv_inst_) if (in.e && in.e->ready()) mv_geo(*in.e, in.m, v, b);
            v3d_.set_mod_geo(std::move(v), std::move(b));
            mv_inst_put_ = mv_inst_ver_;
            push = true;
        }
        if (push) for (const MvInst& in : mv_inst_) drawn.push_back(&in);
    } else if (ai >= 0) {
        const ActorPart& a = c.actors[(size_t)ai];
        MvEntryP e;
        if (on && a.block >= 0 && a.block < (int)c.blocks.size())
            e = mods_model(0, actor_key_blk(c.blocks[(size_t)a.block].data, c.blocks[(size_t)a.block].dest, a.model.hdr));
        upload(e);
        undrawn(e);
        const std::string sig = strfmt("a%d:%p:%d", ai, (const void*)e.get(), e && e->ready() ? 1 : 0);
        if (sig != mv_applied_) {
            mv_applied_ = sig;
            mv_inst_.clear();
            if (e && e->ready()) {
                View3D::ModSkel sk;
                const size_t nb = a.model.bones.size();
                sk.parent.resize(nb);
                sk.rest.resize(nb);
                for (size_t bi = 0; bi < nb; bi++) {   // the game's joints at rest (as actor_place)
                    const Bone& bo = a.model.bones[bi];
                    const bool par = bo.parent >= 0 && bo.parent < (int)bi;
                    sk.parent[bi] = par ? bo.parent : -1;
                    sk.rest[bi] = {(par ? sk.rest[(size_t)bo.parent][0] : 0.f) + bo.ox, (par ? sk.rest[(size_t)bo.parent][1] : 0.f) + bo.oy,
                                   (par ? sk.rest[(size_t)bo.parent][2] : 0.f) + bo.oz};
                }
                memcpy(sk.jpos, e->mesh.jpos, sizeof sk.jpos);
                memcpy(sk.jhave, e->mesh.jhave, sizeof sk.jhave);
                std::vector<View3D::ModVtx> v;
                std::vector<View3D::ModBatch> b;
                mv_geo(*e, nullptr, v, b);
                v3d_.set_mod_geo(std::move(v), std::move(b), &sk);
                v3d_.hide_game(true);
                fit_to(e->mesh, nullptr);
                if (sel_.k != K_MOTION) {   // a model at rest: as the game would pose it there (a motion poses it every frame)
                    std::vector<BoneXf> bx;
                    rest_bones(a.model, bx);
                    v3d_.pose_actor(bx);
                }
                MvInst in;
                in.e = e;
                in.how = sel_.k == K_MOTION ? "skinned, the motion's pose" : "skinned, rest pose";
                mv_inst_.push_back(in);
            } else {
                v3d_.set_mod_geo({}, {});
                v3d_.hide_game(false);
            }
            push = true;
            for (const MvInst& in : mv_inst_) drawn.push_back(&in);
        }
    } else if (mi >= 0) {
        const MeshPart& m = c.meshes[(size_t)mi];
        std::vector<MvEntryP> ge(m.hdrs.size());
        std::string sig = strfmt("m%d", mi);
        if (on && m.block >= 0 && m.block < (int)c.blocks.size())
            for (size_t g = 0; g < m.hdrs.size(); g++) {
                ge[g] = mods_model(1, group_key_blk(c.blocks[(size_t)m.block].data, c.blocks[(size_t)m.block].dest, m.hdrs[g], m.lit));
                upload(ge[g]);
                undrawn(ge[g]);
                sig += strfmt(",%p:%d", (const void*)ge[g].get(), ge[g] && ge[g]->ready() ? 1 : 0);
            }
        if (sig != mv_applied_) {
            const bool was = mv_applied_.rfind(strfmt("m%d", mi), 0) == 0 && mv_hidden_tris_ > 0;
            mv_applied_ = sig;
            mv_inst_.clear();
            std::vector<MTri> keep;
            keep.reserve(m.tris.size());
            for (const MTri& t : m.tris)
                if (!(t.group < ge.size() && ge[t.group] && ge[t.group]->ready())) keep.push_back(t);
            mv_hidden_tris_ = (int)(m.tris.size() - keep.size());
            if (mv_hidden_tris_ || was) v3d_.set_mesh(keep, c.vram, true);   // the camera stays
            std::vector<View3D::ModVtx> v;
            std::vector<View3D::ModBatch> b;
            for (size_t g = 0; g < ge.size(); g++)
                if (ge[g] && ge[g]->ready() && std::none_of(mv_inst_.begin(), mv_inst_.end(), [&](const MvInst& q) { return q.e == ge[g]; })) {
                    mv_geo(*ge[g], nullptr, v, b);
                    fit_to(ge[g]->mesh, &keep);
                    MvInst in;
                    in.e = ge[g];
                    in.how = strfmt("group %d of the mesh, as it is", (int)g);
                    mv_inst_.push_back(in);
                }
            v3d_.set_mod_geo(std::move(v), std::move(b));
            push = true;
            for (const MvInst& in : mv_inst_) drawn.push_back(&in);
        }
    }
    mv_gen_ = v3d_.gen();
    if (push) {   // what the view draws from mods now (the corner's count, --mods-probe)
        mv_drawn_.clear();
        std::set<const MvEntry*> models;
        for (const MvInst* in : drawn) {
            models.insert(in->e.get());
            mv_drawn_.push_back(strfmt("%s | %s | %s | %d tris | %.1f ms", in->e->rel.c_str(), in->e->node.empty() ? "-" : in->e->node.c_str(),
                                       in->how.c_str(), in->e->mesh.ntris(), in->e->ms));
        }
        view_mod_models_ = (int)models.size();
        if (mods_probe_) mods_probe_write();
    }
    // --mods-probe in Enemies / Items: the first record the game draws from mods picked and opened (the panel shows its mark)
    if (mods_probe_ && room && mv_probe_mark_.empty() && (sel_.k == K_ENEMIES || sel_.k == K_ITEMS) && !mv_inst_.empty()) {
        const bool items = sel_.k == K_ITEMS;
        const json& arr = items ? L.ed.items : L.ed.enemies;
        for (size_t i = 0; i < arr.size(); i++) {
            const MvEntryP e = items ? mods_of_item(L, arr[i]) : mods_of_enemy(L, arr[i]);
            if (!e || e->state.load() != 1) continue;
            edit_file_ = c.file;
            edit_items_ = items ? 1 : 0;
            edit_sel_ = (int)i;
            edit_scroll_ = true;
            mv_probe_mark_ = strfmt("%s %d: Model from mods (%s)", items ? "item" : "enemy", (int)i, e->rel.c_str());
            mods_probe_write();
            break;
        }
    }
    // 01.11.2026 (item 20 review): a leaf's model from mods - the status bar names it (mods_leaf_note)
    mv_leaf_note_.clear();
    mv_leaf_e_.reset();
    if (on && !room && (ai >= 0 || mi >= 0)) {
        int tris = 0, n = 0;
        for (const MvInst& in : mv_inst_)
            if (in.e && in.e->ready()) {
                if (!mv_leaf_e_) mv_leaf_e_ = in.e;
                tris += in.e->mesh.ntris();
                n++;
            }
        mv_leaf_grey_ = false;
        if (mv_leaf_e_) {
            mv_leaf_note_ = std::string("·  ") + T("from mods: ", "из модов: ") + mv_leaf_e_->rel + (n > 1 ? strfmt(" +%d", n - 1) : std::string()) +
                            strfmt("  ·  %d %s", tris, T("triangles", "треугольников"));
            mv_leaf_frame_ = frame_no;
        } else if (mv_leaf_wait_) {   // 08.11.2026 (S23): the game takes it, this view shows the game's model (or the game draws its own)
            mv_leaf_e_ = mv_leaf_wait_;
            mv_leaf_grey_ = true;
            mv_leaf_note_ = "·  from mods: " + mv_leaf_e_->rel +
                            (mv_leaf_e_->state.load() == 3 ? std::string(": FBX / OBJ, the game takes it - this view shows the game's model (it draws glTF, GLB)")
                                                           : ": cannot be read - the game draws its own" + (mv_leaf_e_->err.empty() ? std::string() : " (" + mv_leaf_e_->err + ")"));
            mv_leaf_frame_ = frame_no;
        }
    }
    // toggle off: the models and their pictures stay 30 s (M flips back at once), then go (item 20 review; was at once)
    if (can) mv_off_t_ = -1;
    else if (!mv_cache_.empty()) {
        if (mv_off_t_ < 0) mv_off_t_ = ImGui::GetTime();
        else if (ImGui::GetTime() - mv_off_t_ > 30.0) mods_free();
    }
}

// 02.11.2026 (b2 fixes, finding 1): why the last look at the mods folders ended early or left lines out (red, in a tooltip)
void App::mods_scan_note() {
    if (!mv_scan_) return;
    const ImVec4 red(1, 0.42f, 0.36f, 1);
    if (!mv_scan_->err.empty())
        ImGui::TextColored(red, "%s", strfmt(T("The mods folder could not be read: %s", "Папка mods не читается: %s"), mv_scan_->err.c_str()).c_str());
    if (mv_scan_->skipped)
        ImGui::TextColored(red, "%s", strfmt(T("index.txt: %d line(s) left out (a name not in UTF-8)", "index.txt: пропущено строк: %d (имя не в UTF-8)"),
                                             mv_scan_->skipped).c_str());
}

// --mods-probe (checks, --shot): what the view draws from mods, the models it looked at and why the others are not drawn
void App::mods_probe_write() {
    if (shot_path.empty()) return;
    int pick_mods = 0;   // (item 20 review) the pick triangles of models of mods (a click finds what is drawn)
    for (const PickTri& q : pick_tris_) pick_mods += q.tpage == 0xFFFF ? 1 : 0;
    std::string r = strfmt("mods view: %s, textures %d, models %d, game triangles hidden %d, cannot be read %d, pick triangles %d (of mods %d)\nlayers:",
                           view_mods_ ? "on" : "off", view_mod_n_, view_mod_models_, mv_hidden_tris_, mods_failed(), (int)pick_tris_.size(), pick_mods);
    for (auto& n : mv_layer_names_) r += " " + n;
    if (mv_scan_) r += strfmt("\nlook: error \"%s\", index.txt lines left out %d", mv_scan_->err.c_str(), mv_scan_->skipped);   // 02.11.2026 (b2 fixes)
    r += "\ndrawn (file | node | how | triangles | read and built):\n";
    for (auto& l : mv_drawn_) r += "  " + l + "\n";
    if (!mv_probe_mark_.empty()) r += "panel: " + mv_probe_mark_ + "\n";
    r += "looked at:\n";
    std::set<const MvEntry*> seen;
    for (auto& kv : mv_res_) {
        const MvEntryP& e = kv.second;
        if (!e || !seen.insert(e.get()).second) continue;
        r += strfmt("  %s %016llx %s%s%s: %s%s%s\n", kv.first.first == 0 ? "actor" : "group", (unsigned long long)kv.first.second, e->rel.c_str(),
                    e->node.empty() ? "" : " ", e->node.c_str(), mv_state_word(*e), e->err.empty() ? "" : " - ", e->err.c_str());
    }
    if (r == mv_probe_text_) return;
    mv_probe_text_ = r;
    write_text(u8path(shot_path + ".mods.txt"), r);
}

}  // namespace dc
