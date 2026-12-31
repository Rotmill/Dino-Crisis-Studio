// 25.12.2026 (S192; GitHub issue 43: a modder's HD face goes back to the game's while it blinks and talks): the section Faces. The player:
// "a separate section in the studio, our editor of the faces there. A person can add their HD pictures and set the shapes so that everything
// works... all that is needed is the shapes around the faces, over the texture: to correct these curves and see the result, for every
// character. And when a modder just changes the character's picture with the face, it is simply taken"
//   The tree: faces, the eight people. The page page:faces - every face of every costume as the game takes it; page:faces/<id>:<costume> -
//   one face: its picture, the contours over it, on the right its parts and the face alive (the game's own frames, face_play.h).
//   The picture: Replace... at the top, a PNG dropped on the window, its Revert - as any texture (ui_replace.cpp by faces_sel).
//   The contours (face_shape.h): Save writes characters\<model>\face_<id>.json of the mod (faces.h) and the studio lists it for the game
//   itself (textures\index.txt); their steps are in the one history (ui_history.cpp); a file changed elsewhere is read again
// 25.12.2026 (S196; the player: "cut down, as I said before: just correct these shapes and press the button Bake. Or he just puts his
// texture into his mod - the game picks it up and works it out with the default mask"): the button Bake; the poses by hand folded away;
// Copy across and the game's contours - in the right button's menu only
#include <imgui.h>
#include <imgui_internal.h>   // SetKeyOwner, SetItemKeyOwner: the arrows, Tab and the wheel are the page's, not the focus's

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

#include "export.h"
#include "face_play.h"
#include "faces.h"
#include "gfx.h"
#include "i18n.h"
#include "ui.h"

namespace dc {

struct FacesView {
    struct Face {
        FaceSlot s;
        std::string who, suit;                // "Regina", "Costume 1" (its model's name in the tree)
        std::shared_ptr<const TexCrop> crop;
        FaceShape game, saved, now;           // the mod's own contours of it; as saved last; as shown
        fs::path from;                        // saved: the file of mods it is from (empty - the game's)
        std::string bad;                      // a file of it that does not read, why
        std::string key() const { return strfmt("%s:%d", s.def->id, s.costume); }
        std::string title() const { return who + (s.def->costumes > 1 && suit != "Model" ? ", " + std::string(1, (char)tolower((unsigned char)suit[0])) + suit.substr(1) : std::string()); }
        bool changed() const { return !face_same(now, game); }
        bool unsaved() const { return !face_same(now, saved); }
    };
    // the faces of this disc, read once on a thread
    std::unique_ptr<std::thread> job;
    std::atomic<bool> stop{false}, done{false};
    std::vector<FaceSlot> found;
    bool ready = false;
    std::vector<Face> f;
    // the face files of mods as last read (paths, sizes, times)
    std::string sig;
    bool sig_read = false;
    int polled = -1000;
    // the steps of the one history: the faces a change touched, before and after
    struct Piece { int face; FaceShape was, is; };
    struct Step { uint64_t serial = 0; std::string what, merge; std::vector<Piece> p; double t = 0; };
    std::vector<Step> undo, redo;
    std::vector<FaceShape> mark;              // every face as a change began (faces_mark)
    // the page of a face
    int cur = -1;
    float z = 0, ox = 0, oy = 0;              // screen pixels a texel, where the window's texel (0, 0) is in the canvas
    bool fit = true;
    int part = -1;                            // the part worked on (-1 - all of them)
    bool mirror = true, game_lines = false, live = false;
    bool draw = false;                        // a new contour of `part` drawn
    FaceLine draft;
    std::vector<FaceAt> picks;
    // the mouse
    enum { DR_NONE, DR_PAN, DR_PICKS, DR_FRAME, DR_SCALE, DR_AXIS, DR_CIRCLE, DR_DRAFT };
    int drag = DR_NONE, handle = 0;
    bool moved = false;
    ImVec2 at;                                // where it was pressed
    double tx = 0, ty = 0, side = 0;          // the same in texels; the side of the axis the hand is on
    float pox = 0, poy = 0;
    FaceShape from;                           // the shape as the drag began
    double box[4] = {0, 0, 0, 0};             // the picks' box then
    std::vector<FaceAt> kept;                 // the picks a frame adds to
    std::string did;                          // the step's words
    // the right button's menu: what was under it
    struct Hit { int kind = 0; FaceAt a; int seg = -1; double x = 0, y = 0; };   // 1 point, 2 line, 3 inside, 4 the axis's circle, 5 the frame's handle
    Hit menu;
    // the face alive
    FacePlayer player;
    FacePlayer::Frame frame;
    unsigned pv = 0;
    int pvw = 0, pvh = 0;
    std::shared_ptr<const FacePicture> pv_pic;
    uint64_t pv_key = 0;
    FacePlayer::Rect pv_eyes, pv_mouth;       // where the frame in it is
    bool play = false, hold = false;          // Play; Pose by hand: its sliders
    double play_t = 0;
    float look[2] = {0, 0}, lid = 0, open = 0, strength = 1;
    int emo = 0;
};

namespace {

const ImU32 kPick = IM_COL32(232, 128, 48, 255);   // as the textures' orange
using View = FacesView;

ImTextureRef tref(unsigned t) { return ImTextureRef((ImTextureID)(intptr_t)t); }
ImU32 part_col(int p, int a = 255) { return IM_COL32((kFacePart[p].rgb >> 16) & 255, (kFacePart[p].rgb >> 8) & 255, kFacePart[p].rgb & 255, a); }

// a picture: how - 0 its pixels as they are, 1 smooth, 2 smooth and smaller than it is (the texture's own mipmaps: ImGui's sampler has none)
void put_pic(ImDrawList* dl, unsigned tex, ImVec2 a, ImVec2 b, ImVec2 u0, ImVec2 u1, int how) {
    const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    if (how == 2 && gl::BindSampler) dl->AddCallback([](const ImDrawList*, const ImDrawCmd*) { gl::BindSampler(0, 0); }, nullptr);
    else if (how == 0 && pio.DrawCallback_SetSamplerNearest) dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
    dl->AddImage(tref(tex), a, b, u0, u1);
    if (how != 1 && pio.DrawCallback_SetSamplerLinear) dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
}

void note(const std::string& s) {   // a dim line that wraps in the panel
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", s.c_str());
    ImGui::PopStyleColor();
}
void center_msg(const std::string& s) {
    const ImVec2 av = ImGui::GetContentRegionAvail(), ts = ImGui::CalcTextSize(s.c_str());
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + std::max(0.0f, (av.x - ts.x) * 0.5f), ImGui::GetCursorPosY() + std::max(0.0f, (av.y - ts.y) * 0.5f)));
    ImGui::TextUnformatted(s.c_str());
}
bool on_button(const char* label, bool on) {   // a switch: orange while on
    if (on) push_on_color();
    const bool hit = ImGui::Button(label);
    if (on) ImGui::PopStyleColor();
    return hit;
}
void tip(const std::string& s) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", s.c_str());
}

bool there(const FaceShape& s, const FaceAt& a) {
    return a.part >= 0 && a.part < kFaceParts && a.line >= 0 && a.line < (int)s.part[a.part].size() && a.pt >= 0 &&
           a.pt < (int)s.part[a.part][(size_t)a.line].size();
}
const FacePt& pt_of(const FaceShape& s, const FaceAt& a) { return s.part[a.part][(size_t)a.line][(size_t)a.pt]; }
bool has(const std::vector<FaceAt>& v, const FaceAt& a) { return std::find(v.begin(), v.end(), a) != v.end(); }
void pick_line(const FaceShape& s, std::vector<FaceAt>& v, int part, int line) {
    for (int i = 0; i < (int)s.part[part][(size_t)line].size(); i++)
        if (!has(v, {part, line, i})) v.push_back({part, line, i});
}
bool line_whole(const FaceShape& s, const std::vector<FaceAt>& v, int part, int line) {
    for (int i = 0; i < (int)s.part[part][(size_t)line].size(); i++)
        if (!has(v, {part, line, i})) return false;
    return true;
}
// the contours the picks are in
std::vector<std::pair<int, int>> lines_of(const FaceShape& s, const std::vector<FaceAt>& v) {
    std::set<std::pair<int, int>> o;
    for (const FaceAt& a : v)
        if (there(s, a)) o.insert({a.part, a.line});
    return std::vector<std::pair<int, int>>(o.begin(), o.end());
}
bool box_of(const FaceShape& s, const std::vector<FaceAt>& v, double b[4]) {
    int n = 0;
    for (const FaceAt& a : v) {
        if (!there(s, a)) continue;
        const FacePt& p = pt_of(s, a);
        if (!n++) b[0] = b[2] = p.x, b[1] = b[3] = p.y;
        b[0] = std::min(b[0], p.x);
        b[1] = std::min(b[1], p.y);
        b[2] = std::max(b[2], p.x);
        b[3] = std::max(b[3], p.y);
    }
    return n > 1 && (b[2] - b[0] > 0.01 || b[3] - b[1] > 0.01);
}
// where the face itself is in its window (a texture has the sides of the head beside it): the contours, a little around them; front - without
// the hair, a square so many times larger. false: no contours, the whole window
bool face_area(const FaceDef& D, const FaceShape& s, double front, double b[4]) {
    std::vector<FaceAt> all;
    for (int p = 0; p < kFaceParts; p++)
        for (int l = 0; l < (int)s.part[p].size() && !(front > 0 && !strcmp(kFacePart[p].id, "hair")); l++) pick_line(s, all, p, l);
    if (!box_of(s, all, b)) {
        b[0] = b[1] = 0;
        b[2] = D.w;
        b[3] = D.h;
        return false;
    }
    const double w = b[2] - b[0], h = b[3] - b[1], m = std::max(w, h), gx = front > 0 ? (m * front - w) / 2 : m * 0.08, gy = front > 0 ? (m * front - h) / 2 : m * 0.08;
    b[0] = std::max(0.0, b[0] - gx);
    b[1] = std::max(0.0, b[1] - gy);
    b[2] = std::min((double)D.w, b[2] + gx);
    b[3] = std::min((double)D.h, b[3] + gy);
    return true;
}
// the side the hand is on, for face_move: a contour taken whole that is its own reflection (the mouth) goes along the axis only - 0
double side_of(const FaceShape& s, const std::vector<FaceAt>& v, double x, double y) {
    for (auto& l : lines_of(s, v)) {
        if (!line_whole(s, v, l.first, l.second)) continue;
        for (int i = 0; i < (int)s.part[l.first][(size_t)l.second].size(); i++) {
            FaceAt t;
            const FaceAt a{l.first, l.second, i};
            if (face_twin(s, a, t) && !(t == a) && t.part == a.part && t.line == a.line) return 0;
        }
    }
    const double d = face_axis_dist(s, x, y);
    return std::fabs(d) < 0.05 ? 0 : d;
}
// picks on both sides of the axis: their middle is the axis
bool both_sides(const FaceShape& s, const std::vector<FaceAt>& v) {
    for (const FaceAt& a : v) {
        FaceAt t;
        if (there(s, a) && face_twin(s, a, t) && !(t == a) && has(v, t)) return true;
    }
    return false;
}
std::string words(const FaceShape& s, const std::vector<FaceAt>& v) {   // "Brows", "Brows, Mouth": the parts the picks are of
    std::set<int> p;
    for (const FaceAt& a : v)
        if (there(s, a)) p.insert(a.part);
    std::string o;
    for (int i : p) o += (o.empty() ? "" : ", ") + std::string(kFacePart[i].name);
    return p.size() > 3 ? std::string("Contours") : o;
}
uint64_t hash_of(const FaceShape& s, uint64_t h) {
    auto put = [&](double d) {
        h ^= (uint64_t)(int64_t)std::llround(d * 1000);
        h *= 1099511628211ull;
    };
    for (auto& p : s.part) {
        put((double)p.size());
        for (auto& l : p) {
            put((double)l.size());
            for (const FacePt& q : l) {
                put(q.x);
                put(q.y);
                put(q.corner);
            }
        }
    }
    put(s.ax);
    put(s.ay);
    put(s.aa);
    return h ? h : 1;
}

const char* const kHow =
    "Drag a point; a contour - by its line or from inside. Shift: straight\n"
    "Click picks a point or a line, Shift+click one more; a frame over empty - the points in it\n"
    "Ctrl+click or a double click on a line: a new point\n"
    "The frame around the picked: its handles stretch them, Shift - both ways alike\n"
    "Right click: corner or smooth, delete, a copy to the other side; over empty - the game's contours beside yours\n"
    "Arrows: a tenth of a texel, with Shift - a whole one\n"
    "Del - delete, C - corner or smooth, Ctrl+A - all, Esc - none, Enter - finish a new contour\n"
    "Wheel: zoom. Right or middle button held: move the view. F: the whole face. Tab: as in the game";

}  // namespace

// ---------------------------------------------------------------- the faces of this disc
void App::faces_start() {
    if (!faces_) faces_ = std::make_shared<FacesView>();
    View& v = *faces_;
    if (v.ready || !disc_.is_open() || !lib_.ready.load()) return;
    if (!v.job) {
        v.stop = v.done = false;
        View* p = &v;
        v.job = std::make_unique<std::thread>([this, p] {
            p->found = face_slots(disc_, lib_, &p->stop);
            p->done = true;
        });
        return;
    }
    if (!v.done.load()) return;
    v.job->join();
    v.job.reset();
    std::map<std::string, std::set<const FaceDef*>> same;   // two people of one name: the room beside it
    for (FaceSlot& s : v.found) {
        View::Face f;
        const LibActor& a = lib_.actors[(size_t)s.actor];
        f.who = a.chr >= 0 && a.chr < (int)lib_.chars.size() ? char_title(lib_.chars[(size_t)a.chr], lib_) : std::string(s.def->id);
        f.suit = model_title(a);
        f.crop = std::make_shared<TexCrop>(s.crop);
        f.game = f.saved = f.now = face_game(*s.def);
        same[f.who].insert(s.def);
        f.s = std::move(s);
        v.f.push_back(std::move(f));
    }
    v.found.clear();
    for (View::Face& f : v.f)
        if (same[f.who].size() > 1 && !strncmp(f.s.def->id, "npc", 3)) f.who += " (ST" + upper(f.s.def->id + 3) + ")";
    const auto& defs = face_defs();
    std::stable_sort(v.f.begin(), v.f.end(), [&](const View::Face& a, const View::Face& b) {
        const auto ia = std::find(defs.begin(), defs.end(), a.s.def), ib = std::find(defs.begin(), defs.end(), b.s.def);
        return ia != ib ? ia < ib : a.s.costume < b.s.costume;
    });
    v.ready = true;
    faces_poll(true);
}

void App::faces_stop() {
    if (!faces_) return;
    View& v = *faces_;
    v.stop = true;
    if (v.job && v.job->joinable()) v.job->join();
    v.player.stop();
    if (v.pv) glDeleteTextures(1, &v.pv);
    faces_.reset();
}

bool App::faces_reading() const {
    return faces_ && (faces_->job || (faces_page() && faces_->player.building()));
}

bool App::faces_page() const { return !sel_.f && sel_folder_.rfind(kPageFaces, 0) == 0; }

int App::faces_cur() const {
    const size_t n = strlen(kPageFaces) + 1;
    if (!faces_ || !faces_->ready || !faces_page() || sel_folder_.size() <= n) return -1;
    const std::string k = sel_folder_.substr(n);
    for (size_t i = 0; i < faces_->f.size(); i++)
        if (faces_->f[i].key() == k) return (int)i;
    return -1;
}

// its texture as the grid picks one: Replace..., a PNG dropped on the window
Sel App::faces_sel() const {
    const int i = faces_cur();
    if (i < 0) return Sel();
    const FaceSlot& s = faces_->f[(size_t)i].s;
    return Sel{s.f, K_PTEX, s.part, s.k};
}

void App::faces_show(const std::string& id, int costume) {
    room_tab_ = false;
    pick_folder(std::string(kPageFaces) + "/" + id + ":" + std::to_string(costume));
}

std::string App::faces_title() {
    const int i = faces_cur();
    if (i < 0) return "Faces";
    const View::Face& f = faces_->f[(size_t)i];
    std::string s = f.title() + "  ·  face";
    if (f.unsaved()) s += "  ·  contours not baked";
    else if (f.changed()) s += "  ·  contours of the mod";
    return s;
}

const ExportReq* App::faces_req() {
    const int i = faces_cur();
    if (i < 0) return nullptr;
    const FaceSlot& s = faces_->f[(size_t)i].s;
    faces_req_ = ExportReq();
    faces_req_.label = faces_->f[(size_t)i].title();
    faces_req_.textures.push_back({tex_home(tex_dir(s.f, s.part), s.f, s.crop), s.crop});
    return &faces_req_;
}

// the contours of the mods read again when a file of them changed (looked at about once a second; now - at once). Changes not saved stay
void App::faces_poll(bool now) {
    if (!faces_ || !faces_->ready) return;
    View& v = *faces_;
    if (!now && frame_no - v.polled < 60 && frame_no >= v.polled) return;
    v.polled = frame_no;
    std::string sig;
    std::vector<fs::path> files;
    if (!(set_.mods.empty() && set_.base.empty()))
        for (const fs::path& r : tex_layers())
            for (const fs::path& p : face_file_list(r)) {
                std::error_code e1, e2;
                sig += path_u8(p) + strfmt("|%llu|%lld\n", (unsigned long long)fs::file_size(p, e1), (long long)fs::last_write_time(p, e2).time_since_epoch().count());
                files.push_back(p);
            }
    if (v.sig_read && sig == v.sig) return;
    v.sig = sig;
    v.sig_read = true;
    std::vector<FaceShape> was;
    for (View::Face& f : v.f) {
        was.push_back(f.saved);
        f.saved = f.game;
        f.from.clear();
        f.bad.clear();
    }
    for (const fs::path& p : files) {   // the first one with a costume changed has it (as the game's list: face_index_tail)
        std::map<int, FaceShape> s;
        std::string err;
        const FaceDef* d = face_of_name(p);
        const bool ok = face_file_shapes(p, s, err);
        for (View::Face& f : v.f) {
            if (f.s.def != d || d->still) continue;
            if (!ok) {
                if (f.bad.empty()) f.bad = path_u8(p.lexically_relative(mods_root())) + ": " + err;
                continue;
            }
            const auto it = s.find(f.s.costume);
            if (it == s.end() || !f.from.empty() || face_same(it->second, f.game)) continue;
            f.saved = it->second;
            f.from = p;
        }
    }
    for (size_t i = 0; i < v.f.size(); i++)
        if (face_same(v.f[i].now, was[i])) v.f[i].now = v.f[i].saved;
}

// a face file dropped on the window: it is what the mod has now - shown even over changes not saved (Undo brings them back)
void App::faces_taken(const std::string& id) {
    if (!faces_ || !faces_->ready) return;
    faces_mark();
    faces_->sig_read = false;   // read again even with the size and the time of the file it took the place of
    faces_poll(true);
    for (View::Face& f : faces_->f)
        if (id == f.s.def->id) f.now = f.saved;
    faces_done("Face file of " + id + " taken");
}

// ---------------------------------------------------------------- the one history, Save
void App::faces_mark() {
    if (!faces_) return;
    faces_->mark.clear();
    for (const View::Face& f : faces_->f) faces_->mark.push_back(f.now);
}

void App::faces_done(const std::string& what, const std::string& merge) {
    if (!faces_ || faces_->mark.size() != faces_->f.size()) return;
    View& v = *faces_;
    View::Step s;
    for (size_t i = 0; i < v.f.size(); i++)
        if (!face_same(v.f[i].now, v.mark[i])) s.p.push_back({(int)i, v.mark[i], v.f[i].now});
    v.mark.clear();
    if (s.p.empty()) return;
    const double t = ImGui::GetTime();
    if (!merge.empty() && !v.undo.empty()) {   // an arrow held: one step
        View::Step& b = v.undo.back();
        if (b.merge == merge && b.serial == hist_serial_ && t - b.t < 0.8 && b.p.size() == s.p.size() && b.p[0].face == s.p[0].face) {
            for (size_t i = 0; i < b.p.size(); i++) b.p[i].is = s.p[i].is;
            b.t = t;
            hist_drop_redo();
            return;
        }
    }
    s.what = what;
    s.merge = merge;
    s.t = t;
    s.serial = ++hist_serial_;
    v.undo.push_back(std::move(s));
    if (v.undo.size() > 200) v.undo.erase(v.undo.begin());
    hist_drop_redo();
}

uint64_t App::faces_top(bool redo, std::string* what) const {
    if (!faces_) return 0;
    const auto& st = redo ? faces_->redo : faces_->undo;
    if (st.empty()) return 0;
    if (what) {
        *what = st.back().what;
        const int i = st.back().p[0].face;
        if (faces_cur() != i) *what += "  (" + faces_->f[(size_t)i].title() + ")";
    }
    return st.back().serial;
}

void App::faces_step(bool undo) {
    if (!faces_) return;
    View& v = *faces_;
    auto &from = undo ? v.undo : v.redo, &to = undo ? v.redo : v.undo;
    if (from.empty()) return;
    View::Step s = std::move(from.back());
    from.pop_back();
    bool here = false;
    for (const View::Piece& p : s.p) {
        v.f[(size_t)p.face].now = undo ? p.was : p.is;
        here = here || p.face == faces_cur();
    }
    s.merge.clear();
    if (!here) faces_show(v.f[(size_t)s.p[0].face].s.def->id, v.f[(size_t)s.p[0].face].s.costume);
    const FaceShape& n = v.f[(size_t)s.p[0].face].now;
    v.picks.erase(std::remove_if(v.picks.begin(), v.picks.end(), [&](const FaceAt& a) { return !there(n, a); }), v.picks.end());
    v.drag = View::DR_NONE;
    to.push_back(std::move(s));
}

void App::faces_drop_redo() {
    if (faces_) faces_->redo.clear();
}

void App::faces_rows(std::vector<HistRow>& out) const {
    if (!faces_) return;
    for (int pass = 0; pass < 2; pass++)
        for (const View::Step& s : pass ? faces_->redo : faces_->undo) {
            const View::Face& f = faces_->f[(size_t)s.p[0].face];
            HistRow r;
            r.serial = s.serial;
            r.what = s.what;
            r.room = f.title();
            r.face = f.key();
            r.done = pass == 0;
            out.push_back(std::move(r));
        }
}

int App::faces_unsaved(std::string* names) const {
    int n = 0;
    if (faces_)
        for (const View::Face& f : faces_->f) {
            if (!f.unsaved()) continue;
            n++;
            if (names) *names += (names->empty() ? "" : ", ") + ("Face of " + f.title());
        }
    return n;
}

int App::faces_save(std::string& bad) {
    int n = 0;
    if (!faces_ || !faces_unsaved()) return 0;
    for (View::Face& f : faces_->f) {
        if (!f.unsaved()) continue;
        std::string err;
        fs::path at;
        const bool ok = face_put(work_root(), *f.s.def, f.s.costume, f.now, lib_.actors[(size_t)f.s.actor].id, f.s.crop.file_name(),
                                 [this](const fs::path& p) { return rep_bin(p); }, at, err);
        if (ok) {
            f.saved = f.now;
            f.from = face_same(f.now, f.game) ? fs::path() : at;
            n++;
        } else
            bad += (bad.empty() ? "" : ", ") + ("Face of " + f.title() + " (" + err + ")");
    }
    if (n) {
        faces_->sig_read = false;   // read again: another package may have this face too
        faces_poll(true);
        tix_ask();                  // the studio lists it for the game (textures\index.txt), no Rebuild
        mv_scan_t_ = -100;
    }
    return n;
}

// (S196) Bake: the contours into the mod and into its list for the game (as Save does), the face alive at once. The frames are not files:
// the game makes them by the contours when it takes the picture, at the picture's own size
void App::faces_bake() {
    if (!faces_ || !faces_unsaved()) return;
    if (set_.mods.empty() && shot_path.empty()) choose_mods();
    std::string names, bad;
    faces_unsaved(&names);
    const int n = faces_save(bad);
    if (!bad.empty()) status_ = "Not baked: " + bad;
    else if (n) {
        status_ = "Baked into " + work_label() + ": " + names;
        faces_->play = true;
        faces_->play_t = 0;
    }
}

// ---------------------------------------------------------------- the picture
// as the game takes it (the 3D view's rule): the folders of mods, the first that has one wins - beside the texture's owner, in
// textures\<FILE>, under the owner earlier in the tree
const App::TexPic* App::faces_mod_pic(int i, int* budget, std::string* path) {
    if (set_.mods.empty() && set_.base.empty()) return nullptr;
    const FaceSlot& s = faces_->f[(size_t)i].s;
    const std::string dir = tex_home(tex_dir(s.f, s.part), s.f, s.crop);
    const OwnerWin* ow = owner_win(s.crop.hash);
    for (const fs::path& r : tex_layers()) {
        if (const TexPic* p = tex_mod_pic(r / u8path(dir), r / "textures" / u8path(s.f->stem), s.crop, budget, path)) return p;
        if (!ow || ow->dir.empty() || (ow->dir == dir && ow->name == s.crop.file_name())) continue;
        const fs::path od = r / u8path(ow->dir);
        if (const TexPic* p = tex_mod_pic(od, od, s.crop, budget, path, ow->name)) return p;
    }
    return nullptr;
}

// ---------------------------------------------------------------- the tree
void App::tree_faces() {
    // the people without the disc read: the filter finds them by their names
    if (!fmatch({"faces", "face", "Regina", "Gail", "Rick", "Dr. Kirk", "Tom", "Scientist", "eyes", "brows", "mouth", "лица", "лицо"})) return;
    if (!flt_.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    else if (start_open_.find(",faces,") != std::string::npos || start_select_.rfind(kPageFaces, 0) == 0) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (!sel_.f && sel_folder_ == kPageFaces) fl |= ImGuiTreeNodeFlags_Selected;
    const ImGuiID nid = ImGui::GetID("faces");
    const bool op = ImGui::TreeNodeEx("faces", fl, "faces");
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) {   // a click on the name opens it too
        ImGui::GetStateStorage()->SetInt(nid, op ? 0 : 1);
        pick_folder(kPageFaces);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The faces that blink and talk: your picture of one, the contours the game moves it by");
    if (!op) return;
    faces_start();
    if (!faces_->ready) ImGui::TextDisabled("%s", "Reading the faces...");
    const int cur = faces_cur();
    for (size_t i = 0; i < faces_->f.size(); i++) {
        const View::Face& f = faces_->f[i];
        if (i && faces_->f[i - 1].s.def == f.s.def) continue;   // a row a person: the costumes are on the page
        if (!fmatch({f.who, f.s.def->id, "faces", "лица"})) continue;
        bool ch = false, un = false;
        for (const View::Face& g : faces_->f)
            if (g.s.def == f.s.def) ch = ch || g.changed(), un = un || g.unsaved();
        ImGuiTreeNodeFlags lf = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
        const bool on = cur >= 0 && faces_->f[(size_t)cur].s.def == f.s.def;
        if (on) lf |= ImGuiTreeNodeFlags_Selected;
        ImGui::TreeNodeEx((std::string("face_") + f.s.def->id).c_str(), lf, "%s", f.who.c_str());
        if (ImGui::IsItemClicked() && !on) faces_show(f.s.def->id, f.s.costume);
        if (ch) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", un ? "contours, not baked" : "contours");
        }
    }
    ImGui::TreePop();
}

// ---------------------------------------------------------------- the page
void App::view_faces() {
    faces_start();
    if (!faces_->ready) {
        center_msg(lib_.ready.load() ? "Reading the faces..." : T("Cataloguing the disc...", "Каталог диска..."));
        return;
    }
    if (faces_->f.empty()) {
        center_msg("This disc has none of the faces the mod moves");
        return;
    }
    faces_poll(false);
    const int i = faces_cur();
    if (i < 0) view_faces_all();
    else view_face(i);
}

void App::view_faces_all() {
    View& v = *faces_;
    const float panel_w = 380.0f, sp = ImGui::GetStyle().ItemSpacing.x, lh = ImGui::GetTextLineHeight();
    int budget = shot_path.empty() ? 2 : 1 << 20;
    int npic = 0, nch = 0, nun = 0;
    ExportReq all;
    all.label = "faces";
    mods_switch("The picture of each face");
    const ImVec2 av = ImGui::GetContentRegionAvail();
    ImGui::BeginChild("##facesall", ImVec2(std::max(160.0f, av.x - panel_w - sp), av.y));
    const float cell = 168.0f, th = cell + lh * 2 + 12;
    const int cols = std::max(1, (int)((ImGui::GetContentRegionAvail().x + sp) / (cell + sp)));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (size_t i = 0; i < v.f.size(); i++) {
        const View::Face& f = v.f[i];
        const FaceSlot& s = f.s;
        all.textures.push_back({tex_home(tex_dir(s.f, s.part), s.f, s.crop), s.crop});
        const TexPic* mp = faces_mod_pic((int)i, &budget, nullptr);
        npic += mp != nullptr;
        nch += f.changed();
        nun += f.unsaved();
        if (i % (size_t)cols) ImGui::SameLine();
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton(("###fc_" + f.key()).c_str(), ImVec2(cell, th))) faces_show(s.def->id, s.costume);
        const bool hov = ImGui::IsItemHovered();
        if (!ImGui::IsItemVisible()) continue;
        const TexPic& show = mp && view_mods_ ? *mp : tex_game_pic(s.crop);
        double b[4];
        face_area(*s.def, f.game, 1.7, b);
        const float cw = (float)s.crop.w(), ch = (float)s.crop.h(), bw = (float)(b[2] - b[0]), bh = (float)(b[3] - b[1]);
        const float k = cell / std::max(bw, bh), w = bw * k, h = bh * k;
        const ImVec2 a(p0.x + (cell - w) * 0.5f, p0.y + (cell - h) * 0.5f);
        const ImVec2 u0((float)(s.def->u0 - s.crop.u0 + b[0]) / cw, (float)(s.def->v0 - s.crop.v0 + b[1]) / ch), u1(u0.x + bw / cw, u0.y + bh / ch);
        dl->AddRectFilled(p0, ImVec2(p0.x + cell, p0.y + th), hov ? IM_COL32(58, 60, 64, 255) : IM_COL32(38, 40, 43, 255), 3.0f);
        if (show.tex) put_pic(dl, show.tex, a, ImVec2(a.x + w, a.y + h), u0, u1, mp && view_mods_ ? (show.w > cw * k ? 2 : 1) : 0);
        dl->AddText(ImVec2(p0.x + 6, p0.y + cell + 4), ImGui::GetColorU32(ImGuiCol_Text), f.title().c_str());
        std::string st = mp ? strfmt("%d x %d", mp->w, mp->h) : std::string();
        if (f.changed()) st += (st.empty() ? "" : ", ") + std::string(f.unsaved() ? "contours, not baked" : "contours");
        else if (f.unsaved()) st += (st.empty() ? "" : ", ") + std::string("not baked");
        dl->AddText(ImVec2(p0.x + 6, p0.y + cell + 6 + lh), st.empty() ? ImGui::GetColorU32(ImGuiCol_TextDisabled) : kPick, st.empty() ? "as in the game" : st.c_str());
        if (hov) dl->AddRect(p0, ImVec2(p0.x + cell, p0.y + th), IM_COL32(200, 200, 200, 160), 3.0f);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##facesallpanel", ImVec2(0, av.y), ImGuiChildFlags_Borders);
    ImGui::SeparatorText("Faces");
    ImGui::TextWrapped("%s", "Dino Crisis ME makes these faces blink, look, talk and show feelings. With your picture of a face it does so at your picture's size.");
    ImGui::Spacing();
    ImGui::TextWrapped("%s", "1. Export the game's pictures, paint over them - any size, the same framing.");
    ImGui::TextWrapped("%s", "2. Open a face here, then Replace... at the top (or drop your PNG on the window). That is all: the game makes it blink and talk by its own contours.");
    ImGui::TextWrapped("%s", "3. If its eyes, brows or mouth are not quite where the game's were, move the contours onto them and press Bake.");
    ImGui::Spacing();
    ImGui::BeginDisabled(job_ != nullptr);
    if (ImGui::Button(strfmt("Export all faces (%d)", (int)v.f.size()).c_str()) && (!set_.base.empty() || choose_base())) start_export_req(all);
    ImGui::EndDisabled();
    tip("The game's pictures as PNG into source\\characters, each into its model's folder (a PNG already there is kept)");
    ImGui::Spacing();
    note(strfmt("%d faces. In the mod: %d picture%s, %d with contours of its own%s", (int)v.f.size(), npic, npic == 1 ? "" : "s", nch,
                nun ? strfmt(", %d not baked", nun).c_str() : ""));
    ImGui::EndChild();
}

void App::view_face(int fi) {
    View& v = *faces_;
    View::Face& F = v.f[(size_t)fi];
    const FaceDef& D = *F.s.def;
    ImGuiIO& io = ImGui::GetIO();
    if (v.cur != fi) {   // another face: a costume of the same person keeps the view
        const bool same = v.cur >= 0 && v.cur < (int)v.f.size() && v.f[(size_t)v.cur].s.def == F.s.def;
        v.cur = fi;
        v.picks.clear();
        v.draft.clear();
        v.draw = false;
        v.drag = View::DR_NONE;
        if (!same) v.fit = true;
    }
    int budget = shot_path.empty() ? 1 : 1 << 20;
    std::string file;
    const TexPic* mp = faces_mod_pic(fi, &budget, &file);
    const bool mod_pic = mp && view_mods_;
    const TexPic& show = mod_pic ? *mp : tex_game_pic(F.s.crop);

    revert_saved_decl(F.unsaved(), "The changes of these contours since the last Bake go.", [this, fi] {
        faces_mark();
        faces_->f[(size_t)fi].now = faces_->f[(size_t)fi].saved;
        faces_->picks.clear();
        faces_done("Contours as baked");
    });
    revert_decl("face", F.changed(), "The contours of this face as the game's again", [this, fi] {
        faces_mark();
        faces_->f[(size_t)fi].now = faces_->f[(size_t)fi].game;
        faces_->picks.clear();
        faces_done("Contours as in the game");
    });

    const bool still = D.still, live = v.live && !still;   // still: her picture is all the game takes

    // ---- the row at the top: the way back, the costumes, the switches
    if (ImGui::Button("All faces###faceall")) pick_folder(kPageFaces);
    if (D.costumes > 1)
        for (size_t i = 0; i < v.f.size(); i++) {
            if (v.f[i].s.def != F.s.def) continue;
            ImGui::SameLine();
            if (on_button((v.f[i].suit + "###face_" + v.f[i].key()).c_str(), (int)i == fi)) faces_show(D.id, v.f[i].s.costume);
        }
    ImGui::SameLine(0, 24);
    mods_switch("The picture of the face");
    ImGui::SameLine();
    if (!still) {
        checkbox("Mirror###facemirror", &v.mirror);
        tip("Both halves at once: a point's twin across the dashed line goes with it.\nThe circles of the line move and lean it");
        ImGui::SameLine();
    }
    if (ImGui::Button("Fit###facefit")) v.fit = true;
    tip("The whole face in sight (F)");
    if (FacePlayer::can() && !still) {
        ImGui::SameLine();
        if (on_button("As in the game###facelive", v.live)) v.live = !v.live;
        tip("The face as the game shows it, without the contours (Tab)");
    }

    // ---- the canvas
    const float panel_w = 380.0f, sp = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 av = ImGui::GetContentRegionAvail();
    ImGui::BeginChild("##facepage", ImVec2(std::max(200.0f, av.x - panel_w - sp), av.y), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 C = ImGui::GetCursorScreenPos(), cs(std::max(64.0f, ImGui::GetContentRegionAvail().x), std::max(64.0f, ImGui::GetContentRegionAvail().y));
    ImGui::InvisibleButton("##facecanvas", cs, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const ImGuiID cid = ImGui::GetItemID();
    const bool hov = ImGui::IsItemHovered();
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    if (v.fit) {
        v.fit = false;
        double b[4];
        face_area(D, F.now, 0, b);
        const float ch = cs.y - 24;   // over the line at the bottom
        v.z = std::clamp((float)std::min(cs.x / (b[2] - b[0]), ch / (b[3] - b[1])), 1.0f, 60.0f);
        v.ox = (cs.x - (float)(b[0] + b[2]) * v.z) * 0.5f;
        v.oy = (ch - (float)(b[1] + b[3]) * v.z) * 0.5f;
    }
    auto S = [&](double x, double y) { return ImVec2(C.x + v.ox + (float)x * v.z, C.y + v.oy + (float)y * v.z); };
    const ImVec2 M = io.MousePos;
    const double mx = (M.x - C.x - v.ox) / v.z, my = (M.y - C.y - v.oy) / v.z;
    const bool edit = !live && !still;
    const float R = 8.0f;   // how near the mouse is "on it"

    // ---- what is under the mouse
    std::vector<std::vector<std::vector<FaceXY>>> curves(kFaceParts);
    auto recurve = [&] {
        for (int p = 0; p < kFaceParts; p++) {
            curves[(size_t)p].clear();
            for (const FaceLine& l : F.now.part[p]) curves[(size_t)p].push_back(face_curve(l, !kFacePart[p].line));
        }
    };
    recurve();
    auto touch = [&](int p) { return v.part < 0 || v.part == p; };
    double box[4];
    const bool framed = edit && !v.draw && box_of(F.now, v.picks, box);
    ImVec2 fr0, fr1;
    if (framed) {
        fr0 = S(box[0], box[1]), fr1 = S(box[2], box[3]);
        fr0.x -= 14, fr0.y -= 14, fr1.x += 14, fr1.y += 14;
    }
    auto handle_at = [&](int h) {   // 0..7 from the top left corner on, clockwise
        const float x[3] = {fr0.x, (fr0.x + fr1.x) * 0.5f, fr1.x}, y[3] = {fr0.y, (fr0.y + fr1.y) * 0.5f, fr1.y};
        static const int hx[8] = {0, 1, 2, 2, 2, 1, 0, 0}, hy[8] = {0, 0, 0, 1, 2, 2, 2, 1};
        return ImVec2(x[hx[h]], y[hy[h]]);
    };
    auto axis_at = [&](int k) {   // its circles: the middle, the upper, the lower
        const double l = k == 0 ? 0 : (k == 1 ? -1 : 1) * std::max(3.0, std::min(22.0, 0.3 * cs.y / v.z));
        return S(F.now.ax + std::sin(F.now.aa) * l, F.now.ay + std::cos(F.now.aa) * l);
    };
    auto dist = [](ImVec2 a, ImVec2 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    auto hit_at = [&](ImVec2 m) {
        View::Hit h;
        if (!edit) return h;
        if (framed)
            for (int i = 0; i < 8; i++)
                if (dist(handle_at(i), m) <= 7) {
                    h.kind = 5;
                    h.seg = i;
                    return h;
                }
        float best = R;
        for (int p = kFaceParts; p-- > 0;) {
            if (!touch(p)) continue;
            for (int l = 0; l < (int)F.now.part[p].size(); l++)
                for (int i = 0; i < (int)F.now.part[p][(size_t)l].size(); i++) {
                    const FaceAt a{p, l, i};
                    const FacePt& q = pt_of(F.now, a);
                    const float d = dist(S(q.x, q.y), m) - (has(v.picks, a) ? 1.5f : 0.0f);   // of two in one place the picked one
                    if (d < best) {
                        best = d;
                        h.kind = 1;
                        h.a = a;
                        h.x = q.x;
                        h.y = q.y;
                    }
                }
        }
        if (h.kind) return h;
        if (v.mirror)
            for (int k = 0; k < 3; k++)
                if (dist(axis_at(k), m) <= 9) {
                    h.kind = 4;
                    h.seg = k;
                    return h;
                }
        best = 6;
        for (int p = 0; p < kFaceParts; p++) {
            if (!touch(p)) continue;
            for (int l = 0; l < (int)curves[(size_t)p].size(); l++) {
                const auto& c = curves[(size_t)p][(size_t)l];
                for (size_t i = 0; i + 1 < c.size(); i++) {
                    const ImVec2 a = S(c[i][0], c[i][1]), b = S(c[i + 1][0], c[i + 1][1]);
                    const float vx = b.x - a.x, vy = b.y - a.y, n = vx * vx + vy * vy;
                    const float t = n > 0 ? std::clamp(((m.x - a.x) * vx + (m.y - a.y) * vy) / n, 0.0f, 1.0f) : 0.0f;
                    const float d = dist(ImVec2(a.x + vx * t, a.y + vy * t), m);
                    if (d < best) {
                        best = d;
                        h.kind = 2;
                        h.a = {p, l, -1};
                        h.seg = F.now.part[p][(size_t)l].size() < 3 ? 0 : (int)(i / 10);
                        h.x = c[i][0] + (c[i + 1][0] - c[i][0]) * t;
                        h.y = c[i][1] + (c[i + 1][1] - c[i][1]) * t;
                    }
                }
            }
        }
        if (h.kind) return h;
        const double x = (m.x - C.x - v.ox) / v.z, y = (m.y - C.y - v.oy) / v.z;
        double small = 1e30;   // of contours one in another the inner one
        for (int p = 0; p < kFaceParts; p++) {
            if (!touch(p) || kFacePart[p].line) continue;
            for (int l = 0; l < (int)curves[(size_t)p].size(); l++) {
                const auto& c = curves[(size_t)p][(size_t)l];
                if (!face_inside(c, x, y)) continue;
                double ar = 0;
                for (size_t i = 0; i + 1 < c.size(); i++) ar += c[i][0] * c[i + 1][1] - c[i + 1][0] * c[i][1];
                if (std::fabs(ar) < small) {
                    small = std::fabs(ar);
                    h.kind = 3;
                    h.a = {p, l, -1};
                    h.x = x;
                    h.y = y;
                }
            }
        }
        return h;
    };
    const View::Hit H = hov && v.drag == View::DR_NONE ? hit_at(M) : View::Hit();

    // ---- the changes the keys, the menu and the panel make
    auto step = [&](const std::string& what, const std::function<void()>& fn, const std::string& merge = std::string()) {
        faces_mark();
        fn();
        faces_done(what, merge);
        recurve();
    };
    auto del_picks = [&] {
        if (v.picks.empty()) return;
        const std::string w = words(F.now, v.picks);
        step(w + ": points deleted", [&] { face_delete(F.now, v.picks, v.mirror); });
        v.picks.clear();
    };
    auto corner_picks = [&](int to) {   // to: -1 - all corners are made smooth, else corners
        if (v.picks.empty()) return;
        bool all = true;
        for (const FaceAt& a : v.picks) all = all && there(F.now, a) && pt_of(F.now, a).corner;
        const int c = to < 0 ? !all : to;
        step(words(F.now, v.picks) + (c ? ": corner" : ": smooth"), [&] { face_corner(F.now, v.picks, c, v.mirror); });
    };
    auto across_lines = [&](const std::vector<std::pair<int, int>>& ls) {
        if (ls.empty()) return;
        std::vector<FaceAt> of;
        for (auto& l : ls) of.push_back({l.first, l.second, 0});
        step(words(F.now, of) + ": copied to the other side", [&] {
            for (auto& l : ls) face_copy_across(F.now, l.first, l.second);
        });
    };
    auto pick_all = [&] {
        v.picks.clear();
        for (int p = 0; p < kFaceParts; p++)
            if (touch(p))
                for (int l = 0; l < (int)F.now.part[p].size(); l++) pick_line(F.now, v.picks, p, l);
    };
    auto draw_on = [&](int p) {
        v.part = p;
        v.draw = true;
        v.live = false;
        v.draft.clear();
        v.picks.clear();
    };
    auto draw_end = [&](bool take) {
        if (take && v.draft.size() >= (kFacePart[v.part].line ? 2u : 3u)) {
            int n = -1;
            const FaceLine pts = v.draft;
            step(std::string(kFacePart[v.part].name) + ": new contour", [&] { n = face_add(F.now, v.part, pts, v.mirror); });
            v.picks.clear();
            if (n >= 0) pick_line(F.now, v.picks, v.part, n);
            v.draw = false;
        }
        v.draft.clear();
    };

    // ---- the mouse
    if (hov && io.MouseWheel != 0) {
        const float z = std::clamp(v.z * powf(1.15f, io.MouseWheel), 1.0f, 60.0f);
        v.ox = M.x - C.x - (float)mx * z;
        v.oy = M.y - C.y - (float)my * z;
        v.z = z;
    }
    if (hov && v.drag == View::DR_NONE && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
        v.drag = View::DR_PAN;
        v.at = M;
        v.pox = v.ox;
        v.poy = v.oy;
        v.moved = false;
        v.menu = H;
    } else if (hov && v.drag == View::DR_NONE && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const bool twice = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        v.at = M;
        v.tx = mx;
        v.ty = my;
        v.moved = false;
        v.from = F.now;
        if (!edit) {
            v.drag = View::DR_PAN;
            v.pox = v.ox;
            v.poy = v.oy;
        } else if (v.draw) {
            const bool line = kFacePart[v.part].line;
            int on = -1;
            for (size_t i = 0; i < v.draft.size(); i++)
                if (dist(S(v.draft[i].x, v.draft[i].y), M) <= R) on = (int)i;
            const int n = (int)v.draft.size();
            if ((twice || (on == 0 && !line) || (on == n - 1 && line)) && n >= (line ? 2 : 3)) draw_end(true);
            else if (on >= 0) {
                v.drag = View::DR_DRAFT;
                v.handle = on;
            } else if (n == 0 && !line) v.drag = View::DR_CIRCLE;   // held and pulled: a circle; let go at once: the first point
            else {
                FacePt q{mx, my, 0};
                if (v.mirror && std::fabs(face_axis_dist(F.now, mx, my)) * v.z <= 7) {
                    const FaceXY s = face_on_axis(F.now, mx, my);
                    q.x = s[0];
                    q.y = s[1];
                }
                v.draft.push_back(q);
                v.drag = View::DR_DRAFT;
                v.handle = n;
            }
        } else if (H.kind == 5) {
            v.drag = View::DR_SCALE;
            v.handle = H.seg;
            memcpy(v.box, box, sizeof v.box);
            v.did = words(F.now, v.picks) + ": stretched";
            faces_mark();
        } else if (H.kind == 4) {
            v.drag = View::DR_AXIS;
            v.handle = H.seg;
            v.did = "Axis moved";
            faces_mark();
        } else if (H.kind == 1 && (io.KeyShift || io.KeyCtrl)) {   // one more, one less
            if (has(v.picks, H.a)) v.picks.erase(std::find(v.picks.begin(), v.picks.end(), H.a));
            else v.picks.push_back(H.a);
        } else if (H.kind == 2 && (io.KeyCtrl || twice)) {   // a new point on the line, taken along
            FaceAt a;
            step(std::string(kFacePart[H.a.part].name) + ": point added", [&] { a = face_insert(F.now, H.a.part, H.a.line, H.seg, H.x, H.y, v.mirror); });
            v.picks.clear();
            if (a.part >= 0) v.picks.push_back(a);
            v.from = F.now;
            v.side = side_of(F.now, v.picks, H.x, H.y);
            v.did = std::string(kFacePart[H.a.part].name) + ": point moved";
            v.drag = View::DR_PICKS;
            faces_mark();
        } else if (H.kind >= 1 && H.kind <= 3) {
            if (H.kind == 1) {
                if (!has(v.picks, H.a)) v.picks.assign(1, H.a);
            } else {
                const bool whole = line_whole(F.now, v.picks, H.a.part, H.a.line);
                if (!whole && !io.KeyShift) v.picks.clear();
                pick_line(F.now, v.picks, H.a.part, H.a.line);
            }
            v.side = side_of(F.now, v.picks, H.x, H.y);
            v.did = words(F.now, v.picks) + ": moved";
            v.drag = View::DR_PICKS;
            faces_mark();
        } else {
            v.drag = View::DR_FRAME;
            v.kept = io.KeyShift ? v.picks : std::vector<FaceAt>();
            if (!io.KeyShift) v.picks.clear();
        }
    }
    const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left), pan = ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle) || (down && !edit);
    if (v.drag != View::DR_NONE && dist(M, v.at) > 3) v.moved = true;   // a click lets the hand shake
    if (v.drag == View::DR_PAN) {
        if (v.moved) {
            v.ox = v.pox + M.x - v.at.x;
            v.oy = v.poy + M.y - v.at.y;
        }
        if (!pan) {
            v.drag = View::DR_NONE;
            if (!v.moved && edit && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
                if (v.draw) {   // the last point back; none - no new contour
                    if (v.draft.empty()) v.draw = false;
                    else v.draft.pop_back();
                } else {
                    if (v.menu.kind == 1 && !has(v.picks, v.menu.a)) v.picks.assign(1, v.menu.a);
                    if ((v.menu.kind == 2 || v.menu.kind == 3) && !line_whole(F.now, v.picks, v.menu.a.part, v.menu.a.line)) {
                        v.picks.clear();
                        pick_line(F.now, v.picks, v.menu.a.part, v.menu.a.line);
                    }
                    ImGui::OpenPopup("facemenu");
                }
            }
        }
    } else if (v.drag != View::DR_NONE) {
        double dx = mx - v.tx, dy = my - v.ty;
        if (v.moved) switch (v.drag) {
        case View::DR_PICKS:
            if (io.KeyShift) (std::fabs(dx) > std::fabs(dy) ? dy : dx) = 0;
            face_move(F.now, v.from, v.picks, dx, dy, v.mirror, v.side);
            recurve();
            break;
        case View::DR_SCALE: {
            static const int hx[8] = {-1, 0, 1, 1, 1, 0, -1, -1}, hy[8] = {-1, -1, -1, 0, 1, 1, 1, 0};
            const int sx = hx[v.handle], sy = hy[v.handle];
            const double w = std::max(0.01, v.box[2] - v.box[0]), h = std::max(0.01, v.box[3] - v.box[1]);
            double cx = sx > 0 ? v.box[0] : v.box[2], cy = sy > 0 ? v.box[1] : v.box[3], kx = 1, ky = 1;   // the side across stays
            const bool both = v.mirror && both_sides(v.from, v.picks);
            if (both) cx = face_on_axis(v.from, 0, (v.box[1] + v.box[3]) * 0.5)[0];   // the two halves: about the axis
            if (sx) kx = both ? std::max(0.02, 1 + sx * dx / std::max(0.01, sx > 0 ? v.box[2] - cx : cx - v.box[0])) : std::max(0.02, 1 + sx * dx / w);
            if (sy) ky = std::max(0.02, 1 + sy * dy / h);
            if (io.KeyShift && sx && sy) kx = ky = std::max(kx, ky);
            face_scale(F.now, v.from, v.picks, cx, cy, kx, ky, v.mirror);
            recurve();
            break;
        }
        case View::DR_AXIS:
            if (v.handle == 0) {
                F.now.ax = v.from.ax + dx;
                F.now.ay = v.from.ay + dy;
            } else {
                double ax = mx - F.now.ax, ay = my - F.now.ay;
                if (v.handle == 1) ax = -ax, ay = -ay;
                if (std::hypot(ax, ay) > 0.5) {
                    const double a = std::atan2(ax, ay);
                    F.now.aa = std::fabs(a) < 0.02 ? 0 : std::clamp(a, -0.8, 0.8);
                }
            }
            break;
        case View::DR_FRAME: {
            const ImVec2 a(std::min(M.x, v.at.x), std::min(M.y, v.at.y)), b(std::max(M.x, v.at.x), std::max(M.y, v.at.y));
            v.picks = v.kept;
            for (int p = 0; p < kFaceParts; p++)
                if (touch(p))
                    for (int l = 0; l < (int)F.now.part[p].size(); l++)
                        for (int i = 0; i < (int)F.now.part[p][(size_t)l].size(); i++) {
                            const FacePt& q = F.now.part[p][(size_t)l][(size_t)i];
                            const ImVec2 s = S(q.x, q.y);
                            if (s.x >= a.x && s.x <= b.x && s.y >= a.y && s.y <= b.y && !has(v.picks, {p, l, i})) v.picks.push_back({p, l, i});
                        }
            break;
        }
        case View::DR_DRAFT:
            if (v.handle >= 0 && v.handle < (int)v.draft.size()) {
                FacePt& q = v.draft[(size_t)v.handle];
                q.x = mx;
                q.y = my;
                if (v.mirror && std::fabs(face_axis_dist(F.now, mx, my)) * v.z <= 7) {
                    const FaceXY s = face_on_axis(F.now, mx, my);
                    q.x = s[0];
                    q.y = s[1];
                }
            }
            break;
        default:
            break;
        }
        if (!down) {
            const int was = v.drag;
            v.drag = View::DR_NONE;
            if (was == View::DR_PICKS || was == View::DR_SCALE || was == View::DR_AXIS) faces_done(v.did);
            else if (was == View::DR_CIRCLE) {
                if (v.moved) {
                    const double r = std::hypot(dx, dy);
                    int n = -1;
                    step(std::string(kFacePart[v.part].name) + ": new contour", [&] { n = face_add_circle(F.now, v.part, v.tx, v.ty, r, v.mirror); });
                    v.picks.clear();
                    if (n >= 0) pick_line(F.now, v.picks, v.part, n);
                    v.draw = false;
                } else {
                    FacePt q{v.tx, v.ty, 0};
                    if (v.mirror && std::fabs(face_axis_dist(F.now, q.x, q.y)) * v.z <= 7) {
                        const FaceXY s = face_on_axis(F.now, q.x, q.y);
                        q.x = s[0];
                        q.y = s[1];
                    }
                    v.draft.push_back(q);
                }
            }
        }
    }

    // ---- the keys (the mouse over the face, or the page in focus) and the Edit menu's
    // the mouse over the face, or the last click anywhere on this page - its panel too (a part picked there, then Ctrl+A, Del); in the tree
    // the arrows are the tree's
    ImGuiWindow* const nw = ImGui::GetCurrentContext()->NavWindow;
    const bool keys = !io.WantTextInput && !popup_was_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) && editor_keys() &&
                      (hov || (nw && ImGui::IsWindowChildOf(nw, ImGui::GetCurrentWindow()->ParentWindow, false, false))) && (!ImGui::IsAnyItemActive() || ImGui::GetActiveID() == cid);
    char act = act_req_;
    if (act == 'X' || act == 'N' || act == 'A') act_req_ = 0;
    else act = 0;
    if (keys) {
        for (ImGuiKey k : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_Tab, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space, ImGuiKey_Escape})
            ImGui::SetKeyOwner(k, cid);
        if (v.drag == View::DR_NONE) {
            if (ImGui::IsKeyPressed(ImGuiKey_F, false) && !io.KeyCtrl) v.fit = true;
            if (ImGui::IsKeyPressed(ImGuiKey_Tab, false) && !io.KeyCtrl && FacePlayer::can() && !still) v.live = !v.live;
            if (edit) {
                if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) act = 'X';
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) act = 'N';
                if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) act = 'A';
                if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) corner_picks(-1);
                if ((ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && v.draw) draw_end(true);
                const int kx = (int)ImGui::IsKeyPressed(ImGuiKey_RightArrow) - (int)ImGui::IsKeyPressed(ImGuiKey_LeftArrow);
                const int ky = (int)ImGui::IsKeyPressed(ImGuiKey_DownArrow) - (int)ImGui::IsKeyPressed(ImGuiKey_UpArrow);
                if ((kx || ky) && !v.picks.empty() && !io.KeyCtrl && there(F.now, v.picks[0])) {
                    const double k = io.KeyShift ? 1.0 : 0.1;
                    const FacePt q = pt_of(F.now, v.picks[0]);
                    const FaceShape from = F.now;
                    step(words(F.now, v.picks) + ": moved",
                         [&] { face_move(F.now, from, v.picks, kx * k, ky * k, v.mirror, side_of(from, v.picks, q.x, q.y)); }, "arrows");
                }
            }
        }
    }
    if (v.drag == View::DR_NONE && act && !still) {
        if (act == 'X') del_picks();
        else if (act == 'A') pick_all();
        else if (v.draw) {
            if (v.draft.empty()) v.draw = false;
            v.draft.clear();
        } else if (!v.picks.empty()) v.picks.clear();
        else v.part = -1;
    }

    // ---- the face alive: the frames of the picture shown and the contours as they are now
    if (FacePlayer::can() && !still) {
        FaceSource src;
        src.crop = F.crop;
        src.u0 = D.u0;
        src.v0 = D.v0;
        src.w = D.w;
        src.h = D.h;
        src.id = 14695981039346656037ull;
        for (char ch : F.key()) src.id = (src.id ^ (uint8_t)ch) * 1099511628211ull;
        if (mod_pic) {
            src.file = u8path(file);
            for (char ch : file) src.id = (src.id ^ (uint8_t)ch) * 1099511628211ull;
            src.id = (src.id ^ (uint64_t)mp->t.time_since_epoch().count()) * 1099511628211ull;
        }
        v.player.set(hash_of(F.now, src.id), src, F.now);
        int emo = v.emo;
        float strength = v.strength;
        if (v.play) {
            v.play_t += io.DeltaTime;
            if (!emo) {   // none picked: each by turns, the calm face between them - all that the face does in the game
                const double turn = 4.0, hold = 2.4, u = std::fmod(v.play_t, turn * (kFaceEmotions - 1)), w = std::fmod(u, turn) - (turn - hold);
                emo = 1 + std::min((int)(u / turn), kFaceEmotions - 2);
                strength = (float)std::clamp(std::min(w, hold - w) / 0.3, 0.0, 1.0);
            }
        }
        v.player.pose(v.play ? face_live(D, v.play_t, true, emo, strength) : face_pose(D, v.look[0], v.look[1], v.lid, v.open, emo, strength));
        if (v.player.take(v.frame) && v.frame.pic) {
            const FacePicture& p = *v.frame.pic;
            if (!v.pv) glGenTextures(1, &v.pv);
            glBindTexture(GL_TEXTURE_2D, v.pv);
            auto put = [&](const FacePlayer::Rect& r) {   // the picture's own pixels again
                if (r.w <= 0 || r.h <= 0) return;
                glPixelStorei(GL_UNPACK_ROW_LENGTH, p.w);
                glTexSubImage2D(GL_TEXTURE_2D, 0, r.x, r.y, r.w, r.h, GL_RGBA, GL_UNSIGNED_BYTE, p.rgba.data() + ((size_t)r.y * p.w + r.x) * 4);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            };
            if (v.pv_pic != v.frame.pic) {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, p.w, p.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, p.rgba.data());
                v.pvw = p.w;
                v.pvh = p.h;
                v.pv_pic = v.frame.pic;
            } else if (v.pv_key != v.frame.key) {   // other contours: what moved by the former ones stands still
                put(v.pv_eyes);
                put(v.pv_mouth);
            }
            v.pv_key = v.frame.key;
            v.pv_eyes = v.frame.eyes;
            v.pv_mouth = v.frame.mouth;
            const FacePlayer::Rect &e = v.frame.eyes, &m = v.frame.mouth;
            if (v.frame.ok && !v.frame.e.empty()) glTexSubImage2D(GL_TEXTURE_2D, 0, e.x, e.y, e.w, e.h, GL_RGBA, GL_UNSIGNED_BYTE, v.frame.e.data());
            if (v.frame.ok && !v.frame.m.empty()) glTexSubImage2D(GL_TEXTURE_2D, 0, m.x, m.y, m.w, m.h, GL_RGBA, GL_UNSIGNED_BYTE, v.frame.m.data());
            gl::GenerateMipmap(GL_TEXTURE_2D);
        }
    }
    const bool alive = v.pv && v.pv_pic && !still;

    // ---- drawn
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(C, ImVec2(C.x + cs.x, C.y + cs.y), true);
    dl->AddRectFilled(C, ImVec2(C.x + cs.x, C.y + cs.y), IM_COL32(30, 32, 35, 255));
    {
        const TexCrop& c = F.s.crop;
        const ImVec2 a = S(c.u0 - D.u0, c.v0 - D.v0), b = S(c.u1 + 1 - D.u0, c.v1 + 1 - D.v0);
        const bool big = live && alive ? v.pvw > c.w() : mod_pic;
        const int pw = live && alive ? v.pvw : show.w;
        const unsigned t = live && alive ? v.pv : show.tex;
        if (t) put_pic(dl, t, a, b, ImVec2(0, 0), ImVec2(1, 1), !big ? 0 : pw > b.x - a.x ? 2 : 1);
        const ImVec2 w0 = S(0, 0), w1 = S(D.w, D.h);   // the rest of the texture darker: the face's window is the part the contours are in
        const ImU32 dim = IM_COL32(20, 22, 25, 150);
        dl->AddRectFilled(C, ImVec2(C.x + cs.x, w0.y), dim);
        dl->AddRectFilled(ImVec2(C.x, w1.y), ImVec2(C.x + cs.x, C.y + cs.y), dim);
        dl->AddRectFilled(ImVec2(C.x, w0.y), ImVec2(w0.x, w1.y), dim);
        dl->AddRectFilled(ImVec2(w1.x, w0.y), ImVec2(C.x + cs.x, w1.y), dim);
    }
    std::vector<ImVec2> pl;
    auto polyline = [&](const std::vector<FaceXY>& c, ImU32 col, float w) {
        pl.clear();
        for (auto& q : c) pl.push_back(S(q[0], q[1]));
        if (pl.size() > 1) dl->AddPolyline(pl.data(), (int)pl.size(), col, 0, w);
    };
    if (edit) {
        if (v.game_lines)
            for (int p = 0; p < kFaceParts; p++)
                if (touch(p))
                    for (const FaceLine& l : F.game.part[p]) polyline(face_curve(l, !kFacePart[p].line), IM_COL32(255, 255, 255, 130), 1.0f);
        if (v.mirror) {   // the axis: dashed, its circles
            const double l = 0.75 * std::max(D.w, D.h);
            const ImVec2 a = S(F.now.ax - std::sin(F.now.aa) * l, F.now.ay - std::cos(F.now.aa) * l), b = S(F.now.ax + std::sin(F.now.aa) * l, F.now.ay + std::cos(F.now.aa) * l);
            const float n = dist(a, b);
            for (float t = 0; t < n; t += 12)
                dl->AddLine(ImVec2(a.x + (b.x - a.x) * t / n, a.y + (b.y - a.y) * t / n),
                            ImVec2(a.x + (b.x - a.x) * std::min(n, t + 6) / n, a.y + (b.y - a.y) * std::min(n, t + 6) / n), IM_COL32(255, 255, 255, 90));
            for (int k = 0; k < 3; k++) {
                const bool on = (H.kind == 4 && H.seg == k) || (v.drag == View::DR_AXIS && v.handle == k);
                dl->AddCircle(axis_at(k), k ? 5.0f : 6.0f, on ? kPick : IM_COL32(255, 255, 255, 170), 0, on ? 2.5f : 1.5f);
            }
        }
        for (int pass = 0; pass < 2; pass++)   // the part worked on over the others
            for (int p = 0; p < kFaceParts; p++) {
                if (touch(p) != (pass == 1)) continue;
                for (int l = 0; l < (int)F.now.part[p].size(); l++) {
                    const auto& c = curves[(size_t)p][(size_t)l];
                    const bool hot = pass && (H.kind == 1 || H.kind == 2 || H.kind == 3) && H.a.part == p && H.a.line == l;
                    if (!pass) {
                        polyline(c, part_col(p, 90), 1.0f);
                        continue;
                    }
                    polyline(c, IM_COL32(0, 0, 0, 120), hot ? 5.0f : 3.5f);
                    polyline(c, part_col(p), hot ? 2.6f : 1.6f);
                }
            }
        for (int p = 0; p < kFaceParts && v.z >= 2.5f; p++) {
            if (!touch(p)) continue;
            for (int l = 0; l < (int)F.now.part[p].size(); l++)
                for (int i = 0; i < (int)F.now.part[p][(size_t)l].size(); i++) {
                    const FaceAt a{p, l, i};
                    const FacePt& q = pt_of(F.now, a);
                    const ImVec2 s = S(q.x, q.y);
                    const bool on = has(v.picks, a), hot = H.kind == 1 && H.a == a;
                    const float r = (on || hot ? 5.0f : 3.4f) * (v.z < 5 ? 0.75f : 1.0f);
                    const ImU32 in = on ? kPick : part_col(p), out = on || hot ? IM_COL32(255, 255, 255, 255) : IM_COL32(0, 0, 0, 200);
                    if (q.corner) {
                        dl->AddRectFilled(ImVec2(s.x - r, s.y - r), ImVec2(s.x + r, s.y + r), in);
                        dl->AddRect(ImVec2(s.x - r, s.y - r), ImVec2(s.x + r, s.y + r), out);
                    } else {
                        dl->AddCircleFilled(s, r, in);
                        dl->AddCircle(s, r, out);
                    }
                }
        }
        if (framed && v.drag != View::DR_PICKS) {
            dl->AddRect(fr0, fr1, IM_COL32(255, 255, 255, 110));
            for (int h = 0; h < 8; h++) {
                const ImVec2 s = handle_at(h);
                const bool on = H.kind == 5 && H.seg == h;
                dl->AddRectFilled(ImVec2(s.x - 4, s.y - 4), ImVec2(s.x + 4, s.y + 4), on ? kPick : IM_COL32(235, 235, 235, 255));
                dl->AddRect(ImVec2(s.x - 4, s.y - 4), ImVec2(s.x + 4, s.y + 4), IM_COL32(0, 0, 0, 200));
            }
        }
        if (v.drag == View::DR_FRAME && v.moved) {
            dl->AddRectFilled(v.at, M, IM_COL32(232, 128, 48, 40));
            dl->AddRect(ImVec2(std::min(v.at.x, M.x), std::min(v.at.y, M.y)), ImVec2(std::max(v.at.x, M.x), std::max(v.at.y, M.y)), kPick);
        }
        if (v.drag == View::DR_CIRCLE && v.moved) {
            const float r = dist(v.at, M);
            dl->AddCircle(S(v.tx, v.ty), r, part_col(v.part), 0, 2.0f);
        }
        if (v.draw && !v.draft.empty()) {
            FaceLine d = v.draft;
            if (hov && v.drag == View::DR_NONE) d.push_back({mx, my, 0});
            const auto c = face_curve(d, false);
            polyline(c, IM_COL32(0, 0, 0, 130), 3.5f);
            polyline(c, part_col(v.part), 1.8f);
            if (v.mirror) {
                std::vector<FaceXY> m;
                for (auto& q : c) m.push_back(face_refl(F.now, q[0], q[1]));
                polyline(m, part_col(v.part, 110), 1.2f);
            }
            for (size_t i = 0; i < v.draft.size(); i++) {
                const ImVec2 s = S(v.draft[i].x, v.draft[i].y);
                dl->AddCircleFilled(s, i ? 4.0f : 5.5f, i ? part_col(v.part) : kPick);
                dl->AddCircle(s, i ? 4.0f : 5.5f, IM_COL32(255, 255, 255, 255));
            }
        }
    }
    {   // a line at the bottom: what is under the mouse, how large it is shown
        std::string s;
        if (still) s = "This face stands still in the game";
        else if (v.live) s = v.frame.key && !v.frame.ok && !v.player.building() ? "These contours move nothing: the game draws its own eyes and mouth here" : "As in the game";
        else if (v.draw) {
            const char* nm = kFacePart[v.part].name;
            s = std::string("New contour, ") + nm + (kFacePart[v.part].line ? ": click point by point, Enter or a double click ends it" : ": click point by point, the first point closes it; or press and pull a circle") +
                ". Right click: a point back. Esc: none";
        } else if (H.kind == 1) {
            const FacePt& q = pt_of(F.now, H.a);
            s = strfmt("%s: point %d of %d, %s  %.2f, %.2f", kFacePart[H.a.part].name, H.a.pt + 1, (int)F.now.part[H.a.part][(size_t)H.a.line].size(), q.corner ? "corner" : "smooth", q.x, q.y);
        } else if (H.kind == 2 || H.kind == 3) s = kFacePart[H.a.part].name;
        else if (H.kind == 4) s = H.seg ? "Axis: lean it" : "Axis: move it";
        else if (v.picks.size() > 1) s = strfmt("%d points picked", (int)v.picks.size());
        const std::string zs = strfmt("x%.1f", v.z);
        const float ty = C.y + cs.y - ImGui::GetTextLineHeight() - 6;
        dl->AddRectFilled(ImVec2(C.x, ty - 4), ImVec2(C.x + cs.x, C.y + cs.y), IM_COL32(20, 22, 25, 170));
        dl->AddText(ImVec2(C.x + 8, ty), IM_COL32(225, 225, 225, 255), s.c_str());
        dl->AddText(ImVec2(C.x + cs.x - ImGui::CalcTextSize(zs.c_str()).x - 8, ty), IM_COL32(170, 170, 170, 255), zs.c_str());
    }
    dl->PopClipRect();

    // ---- the right button's menu
    if (ImGui::BeginPopup("facemenu")) {
        const auto ls = lines_of(F.now, v.picks);
        if (!v.picks.empty()) {
            bool all = true;
            for (const FaceAt& a : v.picks) all = all && there(F.now, a) && pt_of(F.now, a).corner;
            if (ImGui::MenuItem("Corner", "C", all)) corner_picks(all ? 0 : 1);
            if (v.menu.kind == 2 && ImGui::MenuItem("Add a point here", "Ctrl+click")) {
                FaceAt a;
                step(std::string(kFacePart[v.menu.a.part].name) + ": point added",
                     [&] { a = face_insert(F.now, v.menu.a.part, v.menu.a.line, v.menu.seg, v.menu.x, v.menu.y, v.mirror); });
                v.picks.clear();
                if (a.part >= 0) v.picks.push_back(a);
            }
            if (ImGui::MenuItem(ls.size() == 1 ? "Copy to the other side" : "Copy them to the other side")) across_lines(ls);
            tip("Its exact reflection across the axis, in place of the contour that is there");
            ImGui::Separator();
            if (ImGui::MenuItem(v.picks.size() == 1 ? "Delete the point" : strfmt("Delete %d points", (int)v.picks.size()).c_str(), "Del")) del_picks();
            if (v.picks.size() == 1 && ls.size() == 1 && ImGui::MenuItem("Delete the contour")) {
                v.picks.clear();
                pick_line(F.now, v.picks, ls[0].first, ls[0].second);
                del_picks();
            }
        }
        if (v.menu.kind == 4) {
            if (ImGui::MenuItem("Axis between the eyes", nullptr, false, F.now.part[0].size() > 1))
                step("Axis between the eyes", [&] { face_axis_between(F.now); });
            if (ImGui::MenuItem("Axis upright", nullptr, false, F.now.aa != 0)) step("Axis upright", [&] { F.now.aa = 0; });
        }
        if (v.picks.empty() && v.menu.kind != 4) {
            if (ImGui::MenuItem("Pick all", "Ctrl+A")) pick_all();
            if (ImGui::MenuItem("Fit", "F")) v.fit = true;
            ImGui::MenuItem("The game's contours", nullptr, &v.game_lines);
            tip("The game's own contours beside yours, white");
        }
        ImGui::EndPopup();
    }
    ImGui::EndChild();

    // ---- the panel
    ImGui::SameLine();
    ImGui::BeginChild("##facepanel", ImVec2(0, av.y), ImGuiChildFlags_Borders);
    const float pw = ImGui::GetContentRegionAvail().x;
    ImGui::SeparatorText("Picture");
    if (mp) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(strfmt("The mod's, %d x %d", mp->w, mp->h).c_str());
        tip(file);
        const bool mine = rep_.kind == 2 && !rep_.have.empty();
        if (mine && reset_dot("Revert: the game's picture (yours goes to the Recycle Bin)") && !job_) replace_revert();
        if (!mine) note("From " + path_u8(u8path(file).lexically_relative(mods_root())));
    } else
        ImGui::TextUnformatted(strfmt("The game's, %d x %d", F.s.crop.w(), F.s.crop.h()).c_str());
    hint_line("Yours: Replace... at the top, or drop a PNG on the window",
              still ? "Any size, framed as the game's picture (Export at the top gives it to paint over)"
                    : "Any size, framed as the game's picture (Export at the top gives it to paint over).\n"
                      "The eyes, the brows and the mouth move at your picture's size: nothing else to do\n"
                      "while they are where the game's were. Else - the contours below, then Bake");
    if (!F.bad.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.62f, 0.30f, 1));
        ImGui::TextWrapped("%s", ("Does not read: " + F.bad).c_str());
        ImGui::PopStyleColor();
    }

    if (still) {
        ImGui::Spacing();
        note("Nothing on this face moves in the game: her eyes are shut and she never speaks. Your picture is shown whole, so there are no contours to set.");
        ImGui::EndChild();
        return;
    }

    ImGui::Spacing();
    ImGui::SeparatorText("Contours");
    hint_line("Drag points and lines. Right click: menu", kHow);
    const float fh = ImGui::GetFrameHeight();
    auto row = [&](int p) {   // -1: every part
        ImGui::PushID(p + 1);
        const ImVec2 a = ImGui::GetCursorScreenPos();
        const bool ch = p >= 0 && !face_same_part(F.now, F.game, p);
        ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0, 0.5f));
        const std::string label = std::string(7, ' ') + (p < 0 ? "All parts" : kFacePart[p].name) + "###facepart";
        if (ImGui::Selectable(label.c_str(), v.part == p, 0, ImVec2(pw - 26, fh))) {
            v.part = v.part == p ? -1 : p;
            v.picks.clear();
            v.draft.clear();
            v.draw = false;
            v.live = false;
        }
        ImGui::PopStyleVar();
        if (p >= 0) {
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", kFacePart[p].tip);
            ImDrawList* d = ImGui::GetWindowDrawList();
            d->AddRectFilled(ImVec2(a.x + 4, a.y + fh * 0.5f - 5), ImVec2(a.x + 14, a.y + fh * 0.5f + 5), part_col(p));
            const std::string n = F.now.part[p].empty() ? std::string("none") : strfmt("%d", (int)F.now.part[p].size());
            d->AddText(ImVec2(a.x + pw - 34 - ImGui::CalcTextSize(n.c_str()).x, a.y + (fh - ImGui::GetTextLineHeight()) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), n.c_str());
            if (ch && reset_dot("Revert: the game's contours of this part")) {
                step(std::string(kFacePart[p].name) + ": as in the game", [&] { F.now.part[p] = F.game.part[p]; });
                v.picks.clear();
            }
        }
        ImGui::PopID();
    };
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(sp, 1));
    for (int p = -1; p < kFaceParts; p++) row(p);
    ImGui::PopStyleVar();
    if (std::fabs(F.now.ax - F.game.ax) > 0.002 || std::fabs(F.now.ay - F.game.ay) > 0.002 || std::fabs(F.now.aa - F.game.aa) > 0.002) {
        ImGui::PushID("axis");
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("       Axis moved");
        if (reset_dot("Revert: the game's axis"))
            step("Axis as in the game", [&] {
                F.now.ax = F.game.ax;
                F.now.ay = F.game.ay;
                F.now.aa = F.game.aa;
            });
        ImGui::PopID();
    }
    ImGui::Spacing();
    if (on_button("New contour...###facenew", v.draw)) {
        if (v.draw) v.draw = false, v.draft.clear();
        else if (v.part >= 0) draw_on(v.part);
        else ImGui::OpenPopup("facenewmenu");
    }
    tip(v.part >= 0 ? "One more contour of the part picked, over the picture" : "Of which part - then point by point over the picture");
    if (ImGui::BeginPopup("facenewmenu")) {
        for (int p = 0; p < kFaceParts; p++)
            if (ImGui::MenuItem(kFacePart[p].name)) draw_on(p);
        ImGui::EndPopup();
    }
    if (D.costumes > 1) {
        ImGui::SameLine();
        ImGui::BeginDisabled(!F.changed());
        if (ImGui::Button("To every costume###faceevery")) {
            const FaceShape now = F.now;
            step("Contours to every costume", [&] {
                for (View::Face& g : v.f)
                    if (g.s.def == F.s.def) g.now = now;
            });
        }
        ImGui::EndDisabled();
        tip(F.changed() ? "These contours to the other costumes of " + F.who + " too" : "The contours are the game's: every costume has them");
    }
    // Bake: every face with changes (To every costume changes the others too)
    {
        std::string names;
        const int un = faces_unsaved(&names);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x * 3.5f, ImGui::GetStyle().FramePadding.y));   // the page's one act
        const bool go = primary_button("Bake###facebake", un > 0);
        ImGui::PopStyleVar();
        if (go) faces_bake();
        tip(un ? "Writes these contours into the mod: by them the game makes your picture blink, look and talk" +
                     (un > 1 || !F.unsaved() ? "\nNow: " + names : std::string())
               : F.changed() ? "In the mod: " + path_u8(F.from.lexically_relative(mods_root()))
               : mp ? std::string("The game makes your picture blink and talk by its own contours: nothing else to do.\n"
                                  "Move a contour if something on your face is elsewhere")
                    : std::string("The contours are for your picture: the game's own face stays as it is"));
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        const char* st = un ? "Not baked yet" : F.changed() ? (mp ? "Baked" : "Baked. Now your picture: Replace...")
                       : mp ? "The game's contours: nothing to bake" : "Your picture first: Replace...";
        if (un) ImGui::TextUnformatted(st);
        else ImGui::TextDisabled("%s", st);
    }

    if (FacePlayer::can()) {
        ImGui::Spacing();
        ImGui::SeparatorText("As in the game");
        // the front of the face: what moves and a little around it (by the contours of the game and the saved ones: the view stands still
        // while they are edited); the sliders under it stay in sight
        const float ph = std::clamp(ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * (v.hold ? 6 : 1) - 4, 120.0f, pw * (v.hold ? 0.8f : 1.0f));
        const ImVec2 a = ImGui::GetCursorScreenPos();
        ImDrawList* d = ImGui::GetWindowDrawList();
        ImGui::InvisibleButton("##facealive", ImVec2(pw, ph));
        if (ImGui::IsItemClicked()) v.live = !v.live;
        tip("Click: large, in place of the contours (Tab)");
        d->AddRectFilled(a, ImVec2(a.x + pw, a.y + ph), IM_COL32(30, 32, 35, 255));
        if (alive) {
            const FacePicture& p = *v.pv_pic;
            double b[4], s[4];
            face_area(D, F.game, 1.45, b);
            if (face_area(D, F.saved, 1.45, s)) b[0] = std::min(b[0], s[0]), b[1] = std::min(b[1], s[1]), b[2] = std::max(b[2], s[2]), b[3] = std::max(b[3], s[3]);
            const double x0 = std::max(0.0, (p.ox + b[0]) * p.sx), y0 = std::max(0.0, (p.oy + b[1]) * p.sy), x1 = std::min((double)p.w, (p.ox + b[2]) * p.sx), y1 = std::min((double)p.h, (p.oy + b[3]) * p.sy);
            const float k = (float)std::min(pw / std::max(1.0, x1 - x0), ph / std::max(1.0, y1 - y0)), w = (float)(x1 - x0) * k, h = (float)(y1 - y0) * k;
            const ImVec2 q(a.x + (pw - w) * 0.5f, a.y + (ph - h) * 0.5f);
            put_pic(d, v.pv, q, ImVec2(q.x + w, q.y + h), ImVec2((float)(x0 / p.w), (float)(y0 / p.h)), ImVec2((float)(x1 / p.w), (float)(y1 / p.h)),
                    p.w <= F.s.crop.w() ? 0 : k < 1 ? 2 : 1);
        }
        // no contours, or none on the picture: the game keeps its own frames of the eyes and of the mouth, at its own size (gpu_vk_facehd.inl)
        const bool none = !v.player.building() && v.frame.key && !v.frame.ok;
        if (none || v.player.building()) {
            const char* w = none ? "Nothing to move: the game's own eyes and mouth" : "Preparing...";
            const ImVec2 ts = ImGui::CalcTextSize(w);
            d->AddRectFilled(a, ImVec2(a.x + ts.x + 12, a.y + ts.y + 8), IM_COL32(20, 22, 25, 200));
            d->AddText(ImVec2(a.x + 6, a.y + 4), none ? kPick : IM_COL32(230, 230, 230, 255), w);
        }
        if (on_button(v.play ? "Stop###faceplay" : "Play###faceplay", v.play)) {
            v.play = !v.play;
            v.play_t = 0;
        }
        tip("The face alive: it looks about, blinks, talks, its emotions by turns");
        auto rest = [&] {
            v.look[0] = v.look[1] = v.lid = v.open = 0;
            v.emo = 0;
            v.strength = 1;
        };
        ImGui::SameLine();
        if (on_button("Pose by hand###facehold", v.hold)) {
            v.hold = !v.hold;
            if (v.hold) v.play = false;
            else rest();   // no pose held by sliders not in sight
        }
        tip("Hold it: where it looks, the lids, the mouth, an emotion");
        if (!v.hold) {
            ImGui::EndChild();
            return;
        }
        ImGui::SameLine();
        if (ImGui::Button("At rest###facerest")) {
            v.play = false;
            rest();
        }
        const float lw = 92, sw = std::max(80.0f, pw - lw);
        auto slider = [&](const char* id, const char* label, float* x, float lo, float hi, int needs, const char* why) {   // needs: the part that moves
            ImGui::BeginDisabled(F.now.part[needs].empty());
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(lw);
            ImGui::SetNextItemWidth(sw);
            if (ImGui::SliderFloat(id, x, lo, hi, "%.2f")) v.play = false;
            ImGui::EndDisabled();
            if (F.now.part[needs].empty()) tip(why);
        };
        slider("###facelx", "Look aside", &v.look[0], -1.6f, 1.6f, 0, "No contour of an iris: these eyes do not look about");
        slider("###facely", "Look down", &v.look[1], -0.8f, 0.8f, 0, "No contour of an iris: these eyes do not look about");
        slider("###facelid", "Eyes shut", &v.lid, 0, 1, 1, "No contour of an eye opening: these lids do not move");
        slider("###faceopen", "Mouth open", &v.open, 0, 1, 5, "No contour of the mouth: it does not open");
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Emotion");
        ImGui::SameLine(lw);
        ImGui::SetNextItemWidth(sw * 0.5f - sp * 0.5f);
        if (ImGui::BeginCombo("###faceemo", face_emotion(v.emo), ImGuiComboFlags_HeightLargest)) {
            for (int e = 0; e < kFaceEmotions; e++)
                if (ImGui::Selectable(face_emotion(e), v.emo == e)) v.emo = e;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(sw * 0.5f - sp * 0.5f);
        ImGui::BeginDisabled(v.emo == 0);
        ImGui::SliderFloat("###facestr", &v.strength, 0, 1, "strength %.2f");
        ImGui::EndDisabled();
    }
    ImGui::EndChild();
}

// the Edit menu's items on the page of a face
bool App::faces_can(EditCan& c) const {
    const int i = faces_cur();
    if (i < 0) return false;
    const int n = (int)faces_->picks.size();
    c.none = c.del = n > 0;
    c.all = !faces_->f[(size_t)i].s.def->still;
    if (n) c.del_name = strfmt("Delete %d point%s", n, n == 1 ? "" : "s");
    else c.del_note = "Pick points first";
    c.copy_note = c.paste_note = c.dup_note = "Not for contours: right click one - Copy to the other side; To every costume in the panel";
    return true;
}

}  // namespace dc
