// 08.11.2026 (S22f; player: "did you run an agent to test it? ... the errors come up at once"): --ui-crawl <dir> (checks;
// --select <room> --item room): real clicks of the mouse, as the player's hand, on the Room tab - every kind's eye on the page the
// room opens with and on Script, Ctrl+click of an eye, every kind's name and arrow, the "+", the first row of each list, the
// sheets, the cameras (rows, the Cameras page, the view's drop-down, another page, a scene), the Timeline at the bottom (Pop out,
// Back in its own window). ImGui's test engine hooks (IMGUI_ENABLE_TEST_ENGINE; on only while it runs) say where each thing was drawn and what it
// is: its label, checked, open. The run has the studio's own windows on, as the player's (the other checks run without them).
// crawl.txt in <dir>: OK or BAD per click; for a BAD one what was under the mouse (the hovered and the active item, the window)
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <deque>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "i18n.h"
#include "ui.h"

namespace {
struct CItem {
    ImGuiID id = 0, vp = 0;   // (vp: the OS window it is in - a window of its own has its own)
    ImRect bb, clip;
    std::string win, label;
    int status = 0;
    bool info = false;
};
std::vector<CItem> g_cur, g_last;   // the items of this frame, of the last one
bool g_on = false;
}  // namespace

// the hooks ImGui calls (imgui_internal.h): every item with its rectangle; a widget's label and status
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* ctx, ImGuiID id, const ImRect& bb, const ImGuiLastItemData*) {
    if (!g_on) return;
    ImGuiWindow* w = ctx->CurrentWindow;
    CItem it;
    it.id = id;
    it.bb = bb;
    if (w) {
        it.win = w->Name;
        it.clip = w->ClipRect;
        it.vp = w->Viewport ? w->Viewport->ID : 0;
    }
    g_cur.push_back(std::move(it));
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID id, const char* label, ImGuiItemStatusFlags flags) {
    if (!g_on) return;
    for (int i = (int)g_cur.size() - 1, e = std::max(0, (int)g_cur.size() - 24); i >= e; i--)
        if (g_cur[i].id == id) {
            g_cur[i].label = label ? label : "";
            g_cur[i].status = flags;
            g_cur[i].info = true;
            return;
        }
}
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID id) {
    for (const CItem& it : g_last)
        if (it.id == id && !it.label.empty()) return it.label.c_str();
    return nullptr;
}

namespace dc {

namespace {
struct CStep {
    std::string what;
    int kind = -1;                          // the kind it is about (its head absent: the step is no fault)
    std::function<const CItem*()> target;   // where to click (nullptr: not there)
    float dx = -1;                          // pixels from its left (-1: its middle)
    bool ctrl = false, hover = false, esc = false;   // Ctrl held; only the mouse over it (no click); a list opens, Esc shuts it
    bool quiet = false;                     // its target may be missing (an "only if" step)
    std::function<std::string()> snap;      // the state the click changes (or keeps)
    bool keep = false;                      // the state must stay
    std::function<bool()> keep_fn;         // or: whether it must stay, asked at the click
};
std::vector<CStep> g_steps;
int g_i = 0, g_f = 0, g_bad = 0, g_ok = 0, g_skip = 0;
float g_x = 0, g_y = 0;
ImGuiID g_vp = 0;   // the OS window the click is in (0: the studio's)
bool g_ctrl = false, g_hover = false, g_esc = false, g_keep = false;
std::string g_before, g_mid, g_diag;
const std::string kW = "/routl_";   // the Room tab's list (ui_tree.cpp: BeginChild("routl"))

const char* kKindName[12] = {"Actors", "Items", "Placed pieces", "Doors", "Zones", "Light moves (script)", "Effects and sounds", "Cameras", "Collision",
                             "Footsteps", "Camera collision", "Light sources"};

const CItem* find_in(const std::string& win_part, const std::function<bool(const CItem&)>& ok) {
    for (const CItem& it : g_last)
        if (it.win.find(win_part) != std::string::npos && ok(it)) return &it;
    return nullptr;
}
const CItem* head_of(int k) {
    return find_in(kW, [k](const CItem& it) { return it.info && it.label == kKindName[k]; });
}
std::string label_of(ImGuiID id) {
    if (!id) return "none";
    for (const CItem& it : g_last)
        if (it.id == id) return "\"" + (it.label.empty() ? std::string("(no label)") : it.label) + "\" in " + it.win;
    return "an item not drawn last frame";
}
}  // namespace

// the mouse and the keys of the click under way (main.cpp: after the backend's own mouse, before ImGui::NewFrame)
void App::crawl_feed() {
    if (crawl_dir_.empty() || !g_on || g_f <= 0) return;
    ImGuiIO& io = ImGui::GetIO();
    io.AddMouseViewportEvent(g_vp ? g_vp : ImGui::GetMainViewport()->ID);
    if (g_f >= 1 && g_f <= 6) io.AddMousePosEvent(g_x, g_y);
    if (g_hover) return;
    if (g_f == 3 && g_ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
    if (g_f == 4) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (g_f == 5) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    if (g_f == 6 && g_ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
    if (g_esc && g_f == 10) io.AddKeyEvent(ImGuiKey_Escape, true);
    if (g_esc && g_f == 11) io.AddKeyEvent(ImGuiKey_Escape, false);
}

void App::crawl_tick() {
    const fs::path dir = u8path(crawl_dir_);
    const int n = ++crawl_n_;
    auto line = [&](const std::string& s) { crawl_log_ += s + "\n"; };
    auto finish = [&]() {
        line(strfmt("\n%d clicks: %d OK, %d BAD; %d not there", g_ok + g_bad, g_ok, g_bad, g_skip));
        if (FILE* t = fopen(path_u8(dir / "crawl.txt").c_str(), "w")) {
            fputs(crawl_log_.c_str(), t);
            fclose(t);
        }
        g_on = false;
        GImGui->TestEngineHookItems = false;
        crawl_n_ = -1000;
    };
    // this frame's items: the last frame's from now on
    g_last.swap(g_cur);
    g_cur.clear();
    if (n == 1) {
        std::error_code ec;
        fs::create_directories(dir, ec);
        g_on = true;
        GImGui->TestEngineHookItems = true;
        return;
    }
    if (n < 45) return;   // the room read, the Room tab up
    static const DiscFile* f = nullptr;
    static const Kind kinds[12] = {K_ENEMIES, K_ITEMS, K_PIECES, K_DOORS, K_ZONES, K_SCRIPT, K_SCRIPT, K_CAMS, K_COLL, K_TRIGS, K_CCOLL, K_LIGHTS};
    const float fs = ImGui::GetFontSize(), padx = ImGui::GetStyle().FramePadding.x;
    if (n == 45) {
        f = room_tab_f_;
        Loaded* L0 = f ? load(f) : nullptr;
        if (!L0 || !L0->c.is_room || !room_tab_) {
            line("no room in the Room tab (--select <room> --item room)");
            finish();
            return;
        }
        line("room " + f->stem + ", the studio's own windows " +
             ((ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) ? "on (as the player's)" : "off"));
        auto by_label = [](const std::string& lab) {
            return [lab]() { return find_in(kW, [lab](const CItem& it) { return it.info && it.label == lab; }); };
        };
        auto eye = [this](int k) { return [this, k]() { return std::string(room_layer_[k] ? "on" : "off"); }; };
        auto eyes_all = [this]() {
            std::string s;
            for (int k = 0; k < 12; k++) s += room_layer_[k] ? '1' : '0';
            return s;
        };
        auto page = [this]() {
            return strfmt("page %d of %s, folder %s", (int)sel_.k, sel_.f ? sel_.f->stem.c_str() : "none", sel_folder_.c_str());
        };
        auto any = [this, page]() {
            std::string s = page() + strfmt(" a%d b%d pick %d/%d dz %s seen %s", sel_.a, sel_.b, edit_items_, edit_sel_, dz_key_.c_str(),
                                            room_seen_.c_str());
            if (sel_.f)
                if (Loaded* L = load(sel_.f)) s += " line " + L->ed.scn_sel;
            return s;
        };
        auto opened = [](int k) {
            return [k]() {
                const CItem* h = head_of(k);
                return std::string(!h ? "none" : (h->status & ImGuiItemStatusFlags_Opened) ? "open" : "shut");
            };
        };
        auto arrow = [&](int k, const std::string& what) {
            CStep s;
            s.what = what;
            s.kind = k;
            s.target = by_label(kKindName[k]);
            s.dx = padx + fs * 0.5f;
            s.snap = opened(k);
            return s;
        };
        auto eyes_pass = [&](const char* where, int own) {
            for (int k = 0; k < 12; k++) {
                CStep s;
                s.what = strfmt("the eye of %s (%s)", kKindName[k], where);
                s.kind = k;
                s.target = by_label(strfmt("##rke%d", k));
                s.snap = eye(k);
                s.keep = k == own;   // its own page: the eye shows on, can't be clicked
                g_steps.push_back(s);
                if (k == own) continue;
                s.what += ", again";
                g_steps.push_back(s);
            }
        };
        auto click_label = [&](const std::string& what, const std::string& lab, std::function<std::string()> snap, int kind = -1) {
            CStep s;
            s.what = what;
            s.kind = kind;
            s.target = by_label(lab);
            s.dx = padx * 2 + fs + 12;   // on its text (left of the row)
            s.snap = snap;
            g_steps.push_back(s);
            return &g_steps.back();
        };
        // 1. the eyes on the page the room opens with
        eyes_pass("the page Actors", 0);
        // 2. Script by its row (the player's picture: the eyes did not take a click there), its eyes
        click_label("the row Script", "Script", page);
        eyes_pass("the page Script", -1);
        // 3. Ctrl+click of an eye: that layer alone; again - as they were
        for (int r = 0; r < 2; r++) {
            CStep s;
            s.what = r ? "Ctrl+click the eye of Doors again (the eyes as they were)" : "Ctrl+click the eye of Doors (Doors alone)";
            s.kind = 3;
            s.target = by_label("##rke3");
            s.ctrl = true;
            s.snap = eyes_all;
            g_steps.push_back(s);
        }
        // 4. a kind's name opens its page (stays: its page up already), its arrow its list (twice: as it was)
        for (int k = 0; k < 12; k++) {
            CStep* s = click_label(strfmt("the name of %s", kKindName[k]), kKindName[k], page, k);
            s->keep_fn = [this, k]() { return sel_.f == room_tab_f_ && sel_.k == kinds[k]; };
            g_steps.push_back(arrow(k, strfmt("the arrow of %s", kKindName[k])));
            g_steps.push_back(arrow(k, strfmt("the arrow of %s, again", kKindName[k])));
        }
        // 5. the "+" of Actors: the mouse on its row shows it, a click opens its list, Esc shuts it
        {
            CStep s;
            s.what = "the mouse on the row of Actors (its \"+\" shows)";
            s.kind = 0;
            s.target = by_label(kKindName[0]);
            s.hover = true;
            s.snap = []() { return std::string(find_in(kW, [](const CItem& it) { return it.info && it.label == "+##rka0"; }) ? "shown" : "none"); };
            g_steps.push_back(s);
            CStep p;
            p.what = "the \"+\" of Actors (its list, then Esc)";
            p.kind = 0;
            p.target = by_label("+##rka0");
            p.esc = true;
            p.snap = []() { return std::string(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) ? "a list open" : "none"); };
            g_steps.push_back(p);
        }
        // 6. the first row of each kind's list (a shut list opened by its arrow first and shut again after)
        for (int k = 0; k < 12; k++) {
            auto ours = std::make_shared<bool>(false);
            CStep o = arrow(k, strfmt("the arrow of %s (open: its rows)", kKindName[k]));
            o.quiet = true;
            o.target = [k, ours]() -> const CItem* {
                const CItem* h = head_of(k);
                *ours = h && !(h->status & ImGuiItemStatusFlags_Opened);
                return *ours ? h : nullptr;   // open already: no click
            };
            g_steps.push_back(o);
            CStep r;
            r.what = strfmt("the first row of %s", kKindName[k]);
            r.kind = k;
            r.target = [k]() -> const CItem* {
                int at = -1;
                for (int i = 0; i < (int)g_last.size(); i++)
                    if (g_last[i].win.find(kW) != std::string::npos && g_last[i].info && g_last[i].label == kKindName[k]) at = i;
                if (at < 0 || !(g_last[at].status & ImGuiItemStatusFlags_Opened)) return nullptr;
                for (int i = at + 1; i < (int)g_last.size(); i++) {
                    const CItem& it = g_last[i];
                    if (it.win.find(kW) == std::string::npos || !it.info || it.label.empty() || it.label[0] == '#' || it.label[0] == '+') continue;
                    for (const char* nm : kKindName)
                        if (it.label == nm) return nullptr;   // the next kind: no rows
                    return &it;
                }
                return nullptr;
            };
            r.dx = padx * 2 + fs + 12;
            r.snap = any;
            g_steps.push_back(r);
            CStep c = arrow(k, strfmt("the arrow of %s (shut again)", kKindName[k]));
            c.quiet = true;
            c.target = [k, ours]() -> const CItem* { return *ours ? head_of(k) : nullptr; };
            g_steps.push_back(c);
        }
        // 7. the sheets
        click_label("the row Edit Mesh", "Edit Mesh", page);
        click_label("the row Textures", "Textures", page);   // (S141: Room body went)
        click_label("the row Texts", "Texts", page);
        // 8. the cameras (the player: "I pick other cameras, nothing changes in the viewport"): a row of Cameras looks through
        // its camera (the second, then the first), so do the rows of the Cameras page and the view's drop-down; another page keeps
        // the camera and the eye; the first scene opens Script with its Timeline
        {
            auto cam = [this]() {
                float e[3];
                v3d_.eye_mm(e);
                return strfmt("camera %d, eye %.0f %.0f %.0f", view_cam_, e[0], e[1], e[2]);
            };
            auto ours = std::make_shared<bool>(false);
            CStep o = arrow(7, "the arrow of Cameras (open: its rows)");
            o.quiet = true;
            o.target = [ours]() -> const CItem* {
                const CItem* h = head_of(7);
                *ours = h && !(h->status & ImGuiItemStatusFlags_Opened);
                return *ours ? h : nullptr;   // open already: no click
            };
            g_steps.push_back(o);
            // the nth row (0: the first) of the list of Cameras before its Scenes; scenes: of Scenes
            auto row = [](int nth, bool scenes) {
                return [nth, scenes]() -> const CItem* {
                    const char* head = scenes ? "Scenes###rkscn" : kKindName[7];
                    int at = -1;
                    for (int i = 0; i < (int)g_last.size(); i++)
                        if (g_last[i].win.find(kW) != std::string::npos && g_last[i].info && g_last[i].label == head) at = i;
                    if (at < 0 || !(g_last[at].status & ImGuiItemStatusFlags_Opened)) return nullptr;
                    int n = 0;
                    for (int i = at + 1; i < (int)g_last.size(); i++) {
                        const CItem& it = g_last[i];
                        if (it.win.find(kW) == std::string::npos || !it.info || it.label.empty() || it.label[0] == '#' || it.label[0] == '+') continue;
                        if (it.label == "Scenes###rkscn") return nullptr;
                        for (const char* nm : kKindName)
                            if (it.label == nm) return nullptr;   // the next kind
                        if (n++ == nth) return &it;
                    }
                    return nullptr;
                };
            };
            auto prow = [](int nth) {   // the nth camera of the Cameras page's list (its panel: BeginChild("place"))
                return [nth]() -> const CItem* {
                    int n = 0;
                    for (const CItem& it : g_last)
                        if (it.win.find("/place_") != std::string::npos && it.info && it.label.rfind("Camera ", 0) == 0 && n++ == nth) return &it;
                    return nullptr;
                };
            };
            auto click = [&](const std::string& what, std::function<const CItem*()> t, std::function<std::string()> snap, float dx) {
                CStep s;
                s.what = what;
                s.kind = 7;
                s.target = t;
                s.dx = dx;
                s.snap = snap;
                g_steps.push_back(s);
                return &g_steps.back();
            };
            const float txt = padx * 2 + fs + 12;
            click("the second row of Cameras (through it)", row(1, false), cam, txt);
            click("the first row of Cameras (through it)", row(0, false), cam, txt);
            click("the second camera of the Cameras page (through it)", prow(1), cam, -1);
            click("the first camera of the Cameras page (through it)", prow(0), cam, -1);
            click("the view's camera list (opens)", []() { return find_in("", [](const CItem& it) { return it.info && it.label == "###viewcam"; }); },
                  []() { return std::string(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) ? "a list open" : "none"); }, -1);
            click("another camera of that list (through it)",
                  [this]() {
                      return find_in("##Combo", [this](const CItem& it) {
                          const size_t h = it.label.find("###cam");
                          return it.info && h != std::string::npos && atoi(it.label.c_str() + h + 6) != view_cam_;
                      });
                  },
                  cam, -1);
            click_label("the name of Doors (another page: the camera stays)", kKindName[3], cam, 3)->keep = true;
            // (S54) the Scenes under Cameras went (Display's Script plays them): no click on them
            CStep c = arrow(7, "the arrow of Cameras (shut again)");
            c.quiet = true;
            c.target = [ours]() -> const CItem* { return *ours ? head_of(7) : nullptr; };
            g_steps.push_back(c);
        }
        // 9. the Timeline (the player: "the timeline must be at the bottom, and its window can be taken out - a pop-up"): the
        // scene above put it on, at the bottom of the studio; its Pop out - a window of its own; Back there - at the bottom again
        {
            auto where = [this]() { return std::string(pop_[kPopTl].on ? "in a window of its own" : "at the bottom"); };
            CStep o;
            o.what = "Pop out of the Timeline at the bottom (a window of its own)";
            o.target = []() { return find_in("###tldock", [](const CItem& it) { return it.info && it.label == "Pop out###tlpop"; }); };
            o.snap = where;
            o.quiet = true;   // (S54) only while Display's Script pages through (the scenes of Cameras that put it on went)
            g_steps.push_back(o);
            CStep b;
            b.what = "Back in the Timeline's window (at the bottom again)";
            b.target = []() {
                return find_in(strfmt("###pop%d", kPopTl), [](const CItem& it) { return it.info && it.label == "Dock###tlpop"; });
            };
            b.snap = where;
            b.quiet = true;
            g_steps.push_back(b);
        }
        line(strfmt("%d steps\n", (int)g_steps.size()));
        g_i = 0;
        g_f = 0;
        return;
    }
    if (g_i >= (int)g_steps.size()) {
        if (g_f++ == 20) {
            snap_path = path_u8(dir / "crawl_end.png");
            finish();
        }
        return;
    }
    CStep& s = g_steps[g_i];
    if (g_f == 0) {
        const CItem* t = s.target ? s.target() : nullptr;
        if (!t) {
            const bool absent = s.kind >= 0 && !head_of(s.kind);   // the room has none of that kind
            if (!s.quiet) line(strfmt("%s  %s: %s", absent ? "--  " : "SKIP", s.what.c_str(), absent ? "the room has none" : "not there"));
            if (!s.quiet && !absent) g_skip++;
            g_i++;
            return;
        }
        const ImRect vis(ImMax(t->bb.Min, t->clip.Min), ImMin(t->bb.Max, t->clip.Max));
        if (vis.Min.x >= vis.Max.x || vis.Min.y >= vis.Max.y) {
            line(strfmt("SKIP  %s: out of sight (scrolled away)", s.what.c_str()));
            g_skip++;
            g_i++;
            return;
        }
        g_x = s.dx < 0 ? (vis.Min.x + vis.Max.x) * 0.5f : std::min(t->bb.Min.x + s.dx, vis.Max.x - 1);
        g_y = (vis.Min.y + vis.Max.y) * 0.5f;
        g_vp = t->vp;
        g_ctrl = s.ctrl;
        g_hover = s.hover;
        g_esc = s.esc;
        g_keep = s.keep_fn ? s.keep_fn() : s.keep;
        g_before = s.snap ? s.snap() : "";
        g_mid.clear();
        g_diag.clear();
        g_f = 1;
        return;
    }
    if (g_f == 4) {   // the frame of the press: what is under the mouse
        ImGuiContext& g = *GImGui;
        g_diag = strfmt("at %.0f,%.0f: hovered %s, active %s, window %s", g_x, g_y, label_of(g.HoveredId).c_str(), label_of(g.ActiveId).c_str(),
                        g.HoveredWindow ? g.HoveredWindow->Name : "none");
    }
    if (g_f == 9 && s.snap) g_mid = s.snap();   // (a list: open before Esc)
    if (++g_f < 16) return;
    const std::string after = s.snap ? s.snap() : "";
    bool ok;
    std::string how;
    if (s.hover) {
        ok = after == "shown";
        how = after;
    } else if (s.esc) {
        ok = g_before == "none" && g_mid == "a list open" && after == "none";
        how = g_before + " -> " + g_mid + " -> Esc: " + after;
    } else if (g_keep) {
        ok = after == g_before;
        how = ok ? "stays " + after : g_before + " -> " + after + " (want: stays)";
    } else {
        ok = after != g_before;
        how = ok ? g_before + " -> " + after : "stays " + after + " (want: a change)";
    }
    line(strfmt("%s  %s: %s", ok ? "OK  " : "BAD ", s.what.c_str(), how.c_str()));
    if (!ok && !g_diag.empty()) line("        " + g_diag);
    (ok ? g_ok : g_bad)++;
    g_i++;
    g_f = 0;
}

// ---------------------------------------------------------------- 16.11.2026 (S75): a tour (the tutorials' pictures)
// The player: tutorials as shots of the studio with the things to press marked, the steps as text. DCME_TOUR=<script> with
// --shot (DCME_TOUR_OUT=<folder>, or the script's own): the script's steps done by the same real mouse and keys as --ui-crawl.
// A line a step, its fields apart by " | ":
//   wait N | idle (nothing running) | waitfor LABEL [| WINDOW] | click LABEL [| WINDOW [| NTH]] | dclick ... | rclick ... |
//   hover ... | clickat X Y | dclickat X Y | rclickat X Y | move X Y | drag X0 Y0 X1 Y1 [BUTTON] | wheel X Y TICKS | away |
//   type TEXT | key [Ctrl+]NAME | mods Ctrl / Shift / Ctrl+Shift / none (16.12.2026, S156: held from then on - mods Ctrl, then
//   clickat X Y: a Ctrl+click) | answer PATH (what the next file dialog gives: no dialog of Windows comes up in a tour; with
//   none left it is cancelled) | drop PATH (25.12.2026, S191: a file dropped on the window) | shot NAME (NAME.png and NAME.items.txt: each labelled item and each window in sight with
//   its rectangle) | dump NAME (the list only)
// LABEL: an item's label as ImGui has it, or its part before "##"; ~TEXT - a label that has TEXT. WINDOW: a part of the
// window's name. tour.txt: a line a step, OK or MISSING (the item was not there)
namespace {
struct TCmd {
    std::string op;
    std::vector<std::string> a;
};
std::vector<TCmd> t_cmds;
std::deque<std::string> t_answers;
bool t_init = false, t_run = false, t_ctrl = false;
int t_hold = 0;   // (S156) the keys held from the step mods on: 1 Ctrl, 2 Shift
int t_i = 0, t_f = 0, t_len = 0, t_mode = 0, t_wait = 0, t_tries = 0, t_calm = 0, t_missing = 0, t_btn = 0, t_presses = 1;
float t_x = 0, t_y = 0, t_x1 = 0, t_y1 = 0, t_wheel = 0;
ImGuiKey t_key = ImGuiKey_None;
std::string t_text, t_log, t_items_to;
fs::path t_out;

std::string t_trim(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    return s.substr(i);
}
ImRect t_seen(const CItem& it) { return ImRect(ImMax(it.bb.Min, it.clip.Min), ImMin(it.bb.Max, it.clip.Max)); }
const CItem* t_find(const std::string& label, const std::string& win, int nth) {
    if (label.empty()) return nullptr;
    for (const CItem& it : g_last) {
        if (!it.info || (!win.empty() && it.win.find(win) == std::string::npos)) continue;
        const bool ok = label[0] == '~' ? it.label.find(label.substr(1)) != std::string::npos
                                        : it.label == label || it.label.substr(0, it.label.find("##")) == label;
        if (!ok) continue;
        const ImRect v = t_seen(it);
        if (v.Min.x >= v.Max.x || v.Min.y >= v.Max.y) continue;
        if (nth-- > 0) continue;
        return &it;
    }
    return nullptr;
}
std::string t_flat(std::string s) {
    for (char& ch : s)
        if (ch == '\n' || ch == '\t' || ch == '\r') ch = ' ';
    return s;
}
void t_items(const fs::path& to) {
    std::string s;
    for (ImGuiWindow* w : GImGui->Windows)
        if (w->WasActive && !w->Hidden)
            s += strfmt("W\t%.0f %.0f %.0f %.0f\t", w->Pos.x, w->Pos.y, w->Pos.x + w->Size.x, w->Pos.y + w->Size.y) + t_flat(w->Name) + "\n";
    for (const CItem& it : g_last) {
        if (!it.info || it.label.empty()) continue;
        const ImRect v = t_seen(it);
        if (v.Min.x >= v.Max.x || v.Min.y >= v.Max.y) continue;
        s += strfmt("I\t%.0f %.0f %.0f %.0f\t", v.Min.x, v.Min.y, v.Max.x, v.Max.y) + t_flat(it.win) + "\t" + t_flat(it.label) + "\n";
    }
    write_text(to, s);
}
}  // namespace

// a file dialog asked for in a tour: the script's answer instead of the dialog of Windows (ui.cpp, the pick_..._dialog)
bool tour_dialog(std::string& out) {
    if (!t_run) return false;
    out.clear();
    if (t_answers.empty()) {
        t_log += "       a file dialog with no answer left: cancelled\n";
        return true;
    }
    out = t_answers.front();
    t_answers.pop_front();
    t_log += "       a file dialog answered: " + out + "\n";
    return true;
}

// the mouse and the keys of the step under way (main.cpp: after the backend's own mouse, before ImGui::NewFrame)
void App::tour_feed() {
    if (!t_run || !t_mode || t_f <= 0) return;
    ImGuiIO& io = ImGui::GetIO();
    switch (t_mode) {
    case 1:   // a click, or two
        if (t_f <= 2) io.AddMousePosEvent(t_x, t_y);
        if (t_f == 3 || (t_presses == 2 && t_f == 5)) io.AddMouseButtonEvent(t_btn, true);
        if (t_f == 4 || (t_presses == 2 && t_f == 6)) io.AddMouseButtonEvent(t_btn, false);
        break;
    case 2:   // the mouse there
        if (t_f <= 2) io.AddMousePosEvent(t_x, t_y);
        break;
    case 3:   // a drag
        if (t_f <= 2) io.AddMousePosEvent(t_x, t_y);
        if (t_f == 3) io.AddMouseButtonEvent(t_btn, true);
        if (t_f >= 4 && t_f <= 11) io.AddMousePosEvent(t_x + (t_x1 - t_x) * (t_f - 3) / 8.0f, t_y + (t_y1 - t_y) * (t_f - 3) / 8.0f);
        if (t_f == 12) io.AddMouseButtonEvent(t_btn, false);
        break;
    case 4:   // the wheel
        if (t_f <= 2) io.AddMousePosEvent(t_x, t_y);
        if (t_f == 3) io.AddMouseWheelEvent(0, t_wheel);
        break;
    case 5:   // a key
        if (t_f == 1 && t_ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        if (t_f == 2) io.AddKeyEvent(t_key, true);
        if (t_f == 3) io.AddKeyEvent(t_key, false);
        if (t_f == 4 && t_ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        break;
    case 6:   // a text typed
        if (t_f == 1) io.AddInputCharactersUTF8(t_text.c_str());
        break;
    case 8:   // (S156) the keys held from now on
        if (t_f == 1) {
            io.AddKeyEvent(ImGuiMod_Ctrl, (t_hold & 1) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (t_hold & 2) != 0);
        }
        break;
    default:  // the mouse off the window
        if (t_f == 1) io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        break;
    }
}

void App::tour_tick() {
    if (!t_init) {
        t_init = true;
        const char* s = getenv("DCME_TOUR");
        if (!s || !*s || shot_path.empty()) return;
        Bytes b;
        if (!read_file(u8path(s), b)) return;
        const char* o = getenv("DCME_TOUR_OUT");
        t_out = o && *o ? u8path(o) : u8path(s).parent_path();
        std::error_code ec;
        fs::create_directories(t_out, ec);
        std::string all(b.begin(), b.end()), ln;
        all += "\n";
        for (char ch : all) {
            if (ch != '\n') {
                ln += ch;
                continue;
            }
            ln = t_trim(ln);
            if (!ln.empty() && ln[0] != '#') {
                TCmd c;
                const size_t sp = ln.find(' ');
                c.op = ln.substr(0, sp);
                const std::string rest = sp == std::string::npos ? std::string() : ln.substr(sp + 1);
                for (size_t i = 0;;) {
                    const size_t j = rest.find(" | ", i);
                    c.a.push_back(t_trim(rest.substr(i, j == std::string::npos ? j : j - i)));
                    if (j == std::string::npos) break;
                    i = j + 3;
                }
                t_cmds.push_back(std::move(c));
            }
            ln.clear();
        }
        t_run = !t_cmds.empty();
        if (t_run) {
            g_on = true;
            GImGui->TestEngineHookItems = true;
        }
        return;
    }
    if (!t_run) return;
    g_last.swap(g_cur);   // this frame's items: the last frame's from now on
    g_cur.clear();
    shot_after = std::max(shot_after, frame_no + 40);   // the run's own shot waits for the tour
    if (!t_items_to.empty()) {   // the frame of the shot: its items
        t_items(t_out / u8path(t_items_to + ".items.txt"));
        t_items_to.clear();
    }
    if (t_mode) {   // the mouse or the keys of a step under way (tour_feed)
        if (++t_f <= t_len) return;
        t_mode = 0;
        t_f = 0;
    }
    if (t_wait > 0) {
        t_wait--;
        return;
    }
    if (t_i >= (int)t_cmds.size()) {
        t_log += strfmt("\n%d steps, %d missing: %s\n", (int)t_cmds.size(), t_missing, t_missing ? "RESULT FAIL" : "RESULT OK");
        write_text(t_out / "tour.txt", t_log);
        t_run = false;
        g_on = false;
        GImGui->TestEngineHookItems = false;
        return;
    }
    const TCmd& c = t_cmds[(size_t)t_i];
    auto arg = [&](size_t k) { return k < c.a.size() ? c.a[k] : std::string(); };
    auto done = [&](const std::string& said) {
        t_log += "OK     " + c.op + " " + arg(0) + said + "\n";
        t_i++;
        t_tries = 0;
        t_calm = 0;
    };
    auto missing = [&](const std::string& said) {
        t_log += "MISSING " + c.op + " " + arg(0) + said + "\n";
        t_missing++;
        t_i++;
        t_tries = 0;
        t_calm = 0;
    };
    auto input = [&](int mode, int len) {
        t_mode = mode;
        t_len = len;
        t_f = 1;
    };
    float v[5] = {0, 0, 0, 0, 0};
    const int nv = sscanf(arg(0).c_str(), "%f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4]);
    const std::string& op = c.op;
    if (op == "click" || op == "dclick" || op == "rclick" || op == "hover" || op == "waitfor") {
        const CItem* t = t_find(arg(0), arg(1), atoi(arg(2).c_str()));
        if (!t) {
            if (++t_tries >= (op == "waitfor" ? 3000 : 150)) missing(": not there");
            return;
        }
        const ImRect r = t_seen(*t);
        t_x = (r.Min.x + r.Max.x) * 0.5f;
        t_y = (r.Min.y + r.Max.y) * 0.5f;
        const std::string said = strfmt(" [%.0f %.0f %.0f %.0f] in ", r.Min.x, r.Min.y, r.Max.x, r.Max.y) + t->win;
        if (op == "waitfor") {
            done(said);
            return;
        }
        t_btn = op == "rclick" ? 1 : 0;
        t_presses = op == "dclick" ? 2 : 1;
        input(op == "hover" ? 2 : 1, op == "hover" ? 3 : 8);
        t_wait = op == "hover" ? 24 : 4;   // (a tooltip's delay)
        done(said);
    } else if (op == "clickat" || op == "dclickat" || op == "rclickat" || op == "move") {
        if (nv < 2) { missing(": two numbers"); return; }
        t_x = v[0];
        t_y = v[1];
        t_btn = op == "rclickat" ? 1 : 0;
        t_presses = op == "dclickat" ? 2 : 1;
        input(op == "move" ? 2 : 1, op == "move" ? 3 : 8);
        t_wait = op == "move" ? 24 : 4;
        done("");
    } else if (op == "drag") {
        if (nv < 4) { missing(": four numbers"); return; }
        t_x = v[0];
        t_y = v[1];
        t_x1 = v[2];
        t_y1 = v[3];
        t_btn = nv >= 5 ? (int)v[4] : 0;
        input(3, 14);
        t_wait = 4;
        done("");
    } else if (op == "wheel") {
        if (nv < 3) { missing(": three numbers"); return; }
        t_x = v[0];
        t_y = v[1];
        t_wheel = v[2];
        input(4, 5);
        t_wait = 4;
        done("");
    } else if (op == "away") {
        input(7, 2);
        done("");
    } else if (op == "type") {
        t_text = arg(0);
        input(6, 3);
        done("");
    } else if (op == "key") {
        std::string k = arg(0);
        t_ctrl = k.rfind("Ctrl+", 0) == 0;
        if (t_ctrl) k = k.substr(5);
        t_key = ImGuiKey_None;
        for (int q = ImGuiKey_NamedKey_BEGIN; q < ImGuiKey_NamedKey_END; q++)
            if (k == ImGui::GetKeyName((ImGuiKey)q)) t_key = (ImGuiKey)q;
        if (t_key == ImGuiKey_None) { missing(": no such key"); return; }
        input(5, 6);
        t_wait = 4;
        done("");
    } else if (op == "mods") {   // (S156) the keys held from now on: Ctrl, Shift, Ctrl+Shift, none
        const std::string m = arg(0);
        t_hold = (m.find("Ctrl") != std::string::npos ? 1 : 0) | (m.find("Shift") != std::string::npos ? 2 : 0);
        input(8, 2);
        t_wait = 2;
        done("");
    } else if (op == "answer") {
        t_answers.push_back(arg(0));
        done("");
    } else if (op == "drop") {   // (S191)
        on_drop(arg(0).c_str());
        t_wait = 4;
        done("");
    } else if (op == "quit") {   // (S182) the window's close button
        request_quit();
        done("");
    } else if (op == "wait") {
        t_wait = std::max(0, atoi(arg(0).c_str()));
        done("");
    } else if (op == "idle") {
        if (busy()) {
            t_calm = 0;
            if (++t_tries >= 30000) missing(": still busy");
            return;
        }
        if (++t_calm < 8) return;
        done("");
    } else if (op == "shot") {
        snap_path = path_u8(t_out / u8path(arg(0) + ".png"));
        t_items_to = arg(0);
        t_wait = 1;
        done("");
    } else if (op == "dump") {
        t_items_to = arg(0);
        t_wait = 1;
        done("");
    } else missing(": no such step");
}

}  // namespace dc
