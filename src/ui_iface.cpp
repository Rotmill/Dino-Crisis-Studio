// The studio's section Interface (21.11.2026; the player: "people want to replace, say, the game's interface... a section of
// the studio where the UI elements are, the map and all the UI elements of the map; neatly sorted, shown: you can see the map
// as the game shows it, the map screen, what elements, what textures and procedural things it is made of"). Stage 1 - the
// inventory's MAP screen (iface_map.h: the elements, the game's tables, the software render).
//   The tree: ui Interface > Map screen > its groups > the elements: pictures (a window of video memory; Export PNG - into the
//   work folder's textures\ui\map, where a PNG of any size, edited, goes to the game by Convert all as any texture) and colors
//   (the code's; edited here, kept in colors.txt in the same folder).
//   The page: the screen drawn as the game draws it for the state picked above it (floor, rooms visited, her room, the
//   destination, doors, the destination mark, her facing, the inventory's frame), the game's own or with the work folder's
//   pictures and colors (read again as they change on disk); the element under the mouse named, a click picks it, the picked
//   one framed orange; its panel on the right.
#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <set>
#include <sstream>

#include "export.h"
#include "gfx.h"
#include "i18n.h"
#include "iface_map.h"
#include "ui.h"

namespace dc {

struct IfaceView {
    bool loaded = false, ok = false;
    std::string why, image;                 // why not; the image the tables came from
    fs::path mods;                          // the work folder the pictures and colors came from (empty - none set)
    std::string dir_sig;                    // its textures\ui\map as last read (names, sizes, times)
    uint32_t poll = 0;
    Vram vram;
    RamBlock core;
    UiMapData data;
    std::map<std::string, UiPic> pics;      // the work folder's pictures
    std::set<std::string> differ;           // those not as the game's
    int pics_ver = 0;
    UiColors saved, cols;                   // the work folder's colors: as colors.txt has them, as shown (being edited)
    bool cols_dirty = false;                // edited, kept a moment after the last change (a drag, the picker)
    uint32_t cols_at = 0;
    UiMapState st;
    int k = 2;                              // output pixels a menu line
    bool mod = true, anim = false;
    std::vector<uint32_t> px;
    std::vector<UiHit> hits;
    unsigned tex = 0;
    std::string drawn;                      // what tex shows
    std::map<std::string, unsigned> thumbs; // "g<id>" the game's picture, "m<id>" the work folder's
    std::string shown_sel;                  // the element the state was last set to show
    std::string revealed;                   // the pick the tree was last opened to (a pick on the screen opens its group)
    std::string start_words, msg;
    bool started = false;
    void drop_thumbs(char which) {
        for (auto it = thumbs.begin(); it != thumbs.end();) {
            if (!which || it->first[0] == which) {
                glDeleteTextures(1, &it->second);
                it = thumbs.erase(it);
            } else
                ++it;
        }
    }
    ~IfaceView() {
        if (tex) glDeleteTextures(1, &tex);
        drop_thumbs(0);
    }
};

namespace {

const ImU32 kPick = IM_COL32(232, 128, 48, 255);   // the picked element (the textures' orange)
const ImU32 kHov = IM_COL32(255, 255, 255, 190);

struct Group { const char* key; const char* en; const char* ru; };
const Group kGroups[] = {{"Rooms", "Rooms", "Комнаты"},       {"Doors", "Doors", "Двери"},
                         {"Marks", "Marks", "Метки"},         {"Legend", "Legend", "Легенда"},
                         {"Compass", "Compass", "Компас"},    {"Floor", "Floor", "Этаж"},
                         {"Letters", "Letters", "Буквы"},     {"Background", "Background", "Фон"},
                         {"Frame", "Inventory frame", "Рамка инвентаря"}};

const char* group_name(const std::string& key) {
    for (auto& g : kGroups)
        if (key == g.key) return T(g.en, g.ru);
    return key.c_str();
}
std::string el_name(const std::string& id) {
    if (const UiTex* t = ui_map_texture(id)) return std::string(group_name(t->group)) + ": " + t->name + T(" (picture)", " (картинка)");
    if (const UiColor* c = ui_map_color(id)) return std::string(group_name(c->group)) + ": " + c->name + T(" (color)", " (цвет)");
    return id;
}
std::string room_name(int key) { return strfmt("ST%X%02X", key >> 8, key & 0xFF); }

// the tree's rows, as ui_tree.cpp's leaf and branch
bool row_leaf(const char* id, const std::string& label, const std::string& hint, bool selected) {
    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (selected) fl |= ImGuiTreeNodeFlags_Selected;
    ImGui::TreeNodeEx(id, fl, "%s", label.c_str());
    bool clicked = ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen();
    if (!hint.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", hint.c_str());
        if (ImGui::IsItemClicked()) clicked = true;
    }
    return clicked;
}
bool row_branch(const char* id, const std::string& label, const std::string& hint, bool selected, bool* clicked) {
    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (selected) fl |= ImGuiTreeNodeFlags_Selected;
    const ImGuiID nid = ImGui::GetID(id);
    const bool op = ImGui::TreeNodeEx(id, fl, "%s", label.c_str());
    bool lc = ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen();
    if (lc) ImGui::GetStateStorage()->SetInt(nid, op ? 0 : 1);   // a click on the name opens it too
    if (!hint.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", hint.c_str());
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) lc = true;
    }
    if (clicked) *clicked = lc;
    return op;
}

void center_msg(const std::string& s) {
    const ImVec2 av = ImGui::GetContentRegionAvail(), ts = ImGui::CalcTextSize(s.c_str());
    ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + std::max(0.0f, (av.x - ts.x) * 0.5f), ImGui::GetCursorPosY() + std::max(0.0f, (av.y - ts.y) * 0.5f)));
    ImGui::TextUnformatted(s.c_str());
}

void note(const std::string& s) {   // a dim line that wraps in the panel (paths, the page's numbers)
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", s.c_str());
    ImGui::PopStyleColor();
}

unsigned gl_rgba(unsigned t, int w, int h, const uint32_t* px) {   // t: 0 - a new one
    if (!t) {
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    } else
        glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return t;
}
ImTextureRef tref(unsigned t) { return ImTextureRef((ImTextureID)(intptr_t)t); }

// a picture over a grey checker: its clear parts apart from its dark ones (the tabs' letters are dark grey, the game tints them)
void checker_image(unsigned t, ImVec2 sz) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float c = 8.0f;
    for (float y = 0; y < sz.y; y += c)
        for (float x = 0; x < sz.x; x += c)
            dl->AddRectFilled(ImVec2(p.x + x, p.y + y), ImVec2(p.x + std::min(x + c, sz.x), p.y + std::min(y + c, sz.y)),
                              (((int)(x / c) + (int)(y / c)) & 1) ? IM_COL32(122, 122, 122, 255) : IM_COL32(92, 92, 92, 255));
    // the pixels as they are: the backend's sampler (linear) is stronger than the texture's GL_NEAREST since ImGui 1.92.8
    const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    if (pio.DrawCallback_SetSamplerNearest) dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
    ImGui::Image(tref(t), sz);
    if (pio.DrawCallback_SetSamplerLinear) dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
}

std::string dir_sig(const fs::path& dir) {
    std::string s;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec)) {
        std::error_code e2;
        if (!e.is_regular_file(e2)) continue;
        s += path_u8(e.path().filename()) +
             strfmt(":%llu:%lld;", (unsigned long long)e.file_size(e2), (long long)e.last_write_time(e2).time_since_epoch().count());
    }
    return s;
}

bool color_changed(const IfaceView& v, const std::string& id) {
    const UiColor* c = ui_map_color(id);
    auto it = v.saved.find(id);
    return c && it != v.saved.end() && (it->second[0] != c->game[0] || it->second[1] != c->game[1]);
}

void load_mod(IfaceView& v, const fs::path& mods) {
    v.mods = mods;
    v.pics.clear();
    v.saved.clear();
    v.differ.clear();
    if (!mods.empty()) ui_map_load_mod(mods, v.pics, v.saved);
    v.cols = v.saved;
    for (auto& kv : v.pics) {   // as the game's (Export PNG wrote it, nobody changed it): as convert's png_same_pixels
        const UiTex* t = ui_map_texture(kv.first);
        if (!t) continue;
        std::vector<uint32_t> g;
        ui_tex_pixels(v.vram, *t, g);
        const UiPic& p = kv.second;
        bool same = p.w == t->w && p.h == t->h && p.px.size() == g.size();
        for (size_t i = 0; same && i < g.size(); i++)
            if ((g[i] >> 24) || (p.px[i] >> 24)) same = g[i] == p.px[i];
        if (!same) v.differ.insert(kv.first);
    }
    v.pics_ver++;
    v.drop_thumbs('m');
    v.drawn.clear();
    v.dir_sig = mods.empty() ? std::string() : dir_sig(ui_map_dir(mods));
}

void default_state(IfaceView& v) {
    v.st = UiMapState();
    std::vector<int> keys;   // her room and the destination: rooms of the first floor drawn always
    for (auto& r : v.data.floors[0].recs)
        if (r.kind == 0 && std::find(keys.begin(), keys.end(), r.key) == keys.end()) keys.push_back(r.key);
    if (!keys.empty()) v.st.here = keys[0];
    if (keys.size() > 2) v.st.target = keys[2];
}

void load_all(IfaceView& v, Disc& d, const fs::path& mods) {
    v.loaded = true;
    v.image = path_u8(d.image_path);
    v.ok = ui_map_read(exe(), v.data);
    v.why = v.data.why;
    if (v.ok) {
        std::string w;
        if (!ui_map_vram(d, v.vram, v.core, &w)) {
            v.ok = false;
            v.why = w;
        }
    }
    v.drop_thumbs(0);
    v.drawn.clear();
    v.shown_sel.clear();
    if (!v.ok) return;
    default_state(v);
    load_mod(v, mods);
}

// the tables read once the image is open; the work folder's pictures and colors again when it changes (poll: and when its files
// change on disk - a picture edited elsewhere shows at once)
void sync(IfaceView& v, Disc& d, const fs::path& work, bool poll) {
    if (!v.loaded || v.image != path_u8(d.image_path)) {
        load_all(v, d, work);
        v.poll = SDL_GetTicks();
        return;
    }
    if (!v.ok) return;
    if (v.mods != work) {
        load_mod(v, work);
        return;
    }
    if (poll && !v.mods.empty() && SDL_GetTicks() - v.poll > 1000) {
        v.poll = SDL_GetTicks();
        if (dir_sig(ui_map_dir(v.mods)) != v.dir_sig) load_mod(v, v.mods);
    }
}

// "floor=0,seen=2,here=10B ..." (the command line's uimap words; --item of a check)
void state_words(IfaceView& v, std::string s) {
    for (char& c : s)
        if (c == ',' || c == ';') c = ' ';
    std::istringstream in(s);
    std::string w;
    while (in >> w) {
        const size_t eq = w.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = w.substr(0, eq), val = w.substr(eq + 1);
        const int iv = (int)strtol(val.c_str(), nullptr, (key == "here" || key == "target") ? 16 : 10);
        UiMapState& st = v.st;
        if (key == "floor") st.floor = std::clamp(iv, 0, 6);
        else if (key == "seen") st.seen = std::clamp(iv, 0, 2);
        else if (key == "here") st.here = iv;
        else if (key == "target") st.target = iv;
        else if (key == "doors") st.doors = std::clamp(iv, 0, 2);
        else if (key == "mark") st.mark = std::clamp(iv, -1, 3);
        else if (key == "facing") st.facing = iv;
        else if (key == "inventory") st.inventory = iv != 0;
        else if (key == "scale") v.k = std::clamp(iv, 1, 3);
        else if (key == "mod") v.mod = iv != 0;
        else if (key == "pulse") v.anim = iv != 0;
    }
}

// a picked element in sight: the state set so that the screen draws it
void show_element(IfaceView& v, const std::string& id) {
    UiMapState& st = v.st;
    const UiMapData& D = v.data;
    const UiTex* t = ui_map_texture(id);
    const UiColor* c = ui_map_color(id);
    const std::string g = t ? t->group : c ? c->group : "";
    if (g == "Frame") st.inventory = true;
    if (id == "floor_arrow_up" || id == "floor_arrows") {
        if (st.floor == 0) st.floor = 1;
        st.seen = std::max(st.seen, 1);
    }
    if (id == "floor_arrow_down") {
        if (st.floor == 6) st.floor = 5;
        st.seen = std::max(st.seen, 1);
    }
    std::vector<int> rooms;
    for (auto& r : D.floors[(size_t)st.floor].recs)
        if (r.kind == 0 && std::find(rooms.begin(), rooms.end(), r.key) == rooms.end()) rooms.push_back(r.key);
    if ((g == "Compass" || id == "here") && (st.here < 0 || ui_map_floor_of(D, st.here) != st.floor) && !rooms.empty()) st.here = rooms[0];
    if (id == "target" && (st.target < 0 || ui_map_floor_of(D, st.target) != st.floor))
        for (int k : rooms)
            if (k != st.here) {
                st.target = k;
                break;
            }
    if (id == "door_locked") st.doors = 0;
    if (id == "door_key") st.doors = 1;
    if (id == "door_open") st.doors = 2;
    if (id == "mark_destination" && st.mark < 0) st.mark = 0;
    if (id == "room_unseen") st.seen = 1;
    if (id == "room_seen") st.seen = 2;
}

unsigned thumb(IfaceView& v, const UiTex& t, bool mod, int* w, int* h) {
    const std::string key = std::string(mod ? "m" : "g") + t.id;
    auto it = v.thumbs.find(key);
    if (mod) {
        auto p = v.pics.find(t.id);
        if (p == v.pics.end()) return 0;
        *w = p->second.w;
        *h = p->second.h;
        if (it != v.thumbs.end()) return it->second;
        return v.thumbs[key] = gl_rgba(0, p->second.w, p->second.h, p->second.px.data());
    }
    *w = t.w;
    *h = t.h;
    if (it != v.thumbs.end()) return it->second;
    std::vector<uint32_t> px;
    ui_tex_pixels(v.vram, t, px);
    return v.thumbs[key] = gl_rgba(0, t.w, t.h, px.data());
}

bool export_pic(IfaceView& v, const UiTex& t) {
    std::error_code ec;
    const fs::path dir = ui_map_dir(v.mods);
    fs::create_directories(dir, ec);
    std::vector<uint32_t> px;
    ui_tex_pixels(v.vram, t, px);
    return write_png(dir / (std::string(t.id) + ".png"), t.w, t.h, px.data());
}

void save_colors(IfaceView& v) {
    if (v.mods.empty()) {
        v.msg = T("No work folder: the colors are not kept", "Нет рабочей папки: цвета не сохранены");
        return;
    }
    if (!ui_colors_write(ui_map_dir(v.mods) / "colors.txt", v.cols)) {
        v.msg = T("Cannot write colors.txt", "Не удалось записать colors.txt");
        return;
    }
    v.saved = v.cols;
    v.dir_sig = dir_sig(ui_map_dir(v.mods));
    v.msg.clear();
}

void render(IfaceView& v) {
    v.st.frame = v.anim ? (int)(SDL_GetTicks() / 33) : 0;   // the game's 30 frames a second
    const UiMapState& st = v.st;
    std::string sig = strfmt("%d %d %d %d %d %d %d %d %d %d %d %d %c", st.floor, st.seen, st.here, st.target, st.doors, st.mark, st.frame, st.facing,
                             st.tab, (int)st.inventory, v.k, v.pics_ver, v.mod ? 'm' : 'g');
    if (v.mod)
        for (auto& kv : v.cols) sig += strfmt(" %s=%06X%06X", kv.first.c_str(), kv.second[0], kv.second[1]);
    if (sig == v.drawn) return;
    v.drawn = sig;
    UiMapSrc s;
    s.vram = &v.vram;
    s.core = &v.core;
    s.data = &v.data;
    s.pics = v.mod ? &v.pics : nullptr;
    s.colors = v.mod ? &v.cols : nullptr;
    std::string why;
    if (!ui_map_draw(s, st, v.k, v.px, &v.hits, &why)) {
        v.msg = why;
        return;
    }
    v.tex = gl_rgba(v.tex, 640 * v.k, 480 * v.k, v.px.data());
}

// the colors edited: into colors.txt once the mouse is up and half a second has gone
void flush_colors(IfaceView& v) {
    if (v.cols_dirty && SDL_GetTicks() - v.cols_at > 500 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        v.cols_dirty = false;
        save_colors(v);
    }
}

fs::path work_of(const Settings& s, const fs::path& work_root) { return s.base.empty() && s.mods.empty() ? fs::path() : work_root; }

}  // namespace

void App::tree_iface() {
    if (!disc_.is_open() || !disc_.dino_crisis) return;
    if (!iface_) iface_ = std::make_shared<IfaceView>();
    IfaceView& v = *iface_;
    const std::string page = kPageIfaceMap;
    if (!v.started) {   // --select page:ui:map[/<id>] --item "floor=1,here=10B" (checks): picked once the tree is up
        v.started = true;
        if (start_select_.rfind("page:ui:", 0) == 0) {
            pick_folder(start_select_);
            v.start_words = start_item_;
        }
    }
    sync(v, disc_, work_of(set_, work_root()), false);
    flush_colors(v);
    struct Row { std::string id, name, hint, group; };
    std::vector<Row> rows;
    for (auto& t : ui_map_textures()) rows.push_back({t.id, t.name, strfmt(T("picture %dx%d", "картинка %dx%d"), t.w, t.h), t.group});
    for (auto& c : ui_map_colors()) rows.push_back({c.id, c.name, c.pulse ? T("color, pulses", "цвет, мигает") : T("color", "цвет"), c.group});
    auto in = [&](const Row& r) {
        return fmatch({"ui", "Interface", "Интерфейс", "Map screen", "Экран карты", r.group, group_name(r.group), r.name, r.id});
    };
    bool any = false;
    for (auto& r : rows) any = any || in(r);
    // a new pick of this section (on the screen, by a link, --select): its branches open once, its row scrolled to
    const bool reveal = !sel_.f && sel_folder_.rfind(page, 0) == 0 && sel_folder_ != v.revealed;
    const std::string rev_id = reveal && sel_folder_.size() > page.size() + 1 ? sel_folder_.substr(page.size() + 1) : std::string();
    std::string rev_group;
    for (auto& r : rows)
        if (r.id == rev_id) rev_group = r.group;
    if (reveal) v.revealed = sel_folder_;
    if (reveal) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    if (!any || !section("ui", "ui", "Interface", "Интерфейс")) return;
    if (!flt_.empty() || reveal) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    bool clicked = false;
    if (row_branch("ui_map", "Map screen", T("the inventory's MAP page", "страница MAP инвентаря"), !sel_.f && sel_folder_ == page, &clicked)) {
        if (reveal && rev_id.empty() && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.3f);
        for (auto& g : kGroups) {
            std::vector<const Row*> gr;
            for (auto& r : rows)
                if (r.group == g.key && in(r)) gr.push_back(&r);
            if (gr.empty()) continue;
            if (!flt_.empty() || (reveal && rev_group == g.key)) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            const std::string gid = std::string("ui_map_g_") + g.key;
            if (row_branch(gid.c_str(), T(g.en, g.ru), strfmt("%d", (int)gr.size()), false, nullptr)) {
                for (const Row* r : gr) {
                    const std::string key = page + "/" + r->id, nid = "ui_map_e_" + r->id;
                    const bool mod = v.differ.count(r->id) || color_changed(v, r->id);
                    if (row_leaf(nid.c_str(), r->name, r->hint + (mod ? T(", in the mod", ", в моде") : ""), !sel_.f && sel_folder_ == key))
                        pick_folder(key);
                    if (reveal && r->id == rev_id && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.3f);
                }
                ImGui::TreePop();
            }
        }
        ImGui::TreePop();
    }
    if (clicked) pick_folder(page);
    ImGui::TreePop();
}

std::string App::iface_title() {
    if (!iface_ || !iface_->ok) return T("Interface: map screen", "Интерфейс: экран карты");
    const IfaceView& v = *iface_;
    int cc = 0;
    for (auto& c : ui_map_colors()) cc += color_changed(v, c.id);
    return strfmt(T("Interface: map screen - %d pictures, %d colors; the mod changes %d pictures, %d colors",
                    "Интерфейс: экран карты - картинок %d, цветов %d; мод меняет картинок %d, цветов %d"),
                  (int)ui_map_textures().size(), (int)ui_map_colors().size(), (int)v.differ.size(), cc);
}

void App::view_iface_map() {
    if (!iface_) iface_ = std::make_shared<IfaceView>();
    IfaceView& v = *iface_;
    sync(v, disc_, work_of(set_, work_root()), !v.cols_dirty);
    flush_colors(v);
    if (!v.ok) {
        center_msg(v.why.empty() ? T("The map screen is not read", "Экран карты не прочитан") : v.why);
        return;
    }
    const std::string page = kPageIfaceMap;
    const std::string sel = sel_folder_.size() > page.size() + 1 ? sel_folder_.substr(page.size() + 1) : std::string();
    if (sel != v.shown_sel) {
        v.shown_sel = sel;
        if (!sel.empty()) show_element(v, sel);
    }
    if (!v.start_words.empty()) {
        state_words(v, v.start_words);
        v.start_words.clear();
    }
    const UiMapData& D = v.data;
    UiMapState& st = v.st;
    const UiMapFloor& F = D.floors[(size_t)std::clamp(st.floor, 0, 6)];

    // ---- the game's state the screen is drawn for
    ImGui::SetNextItemWidth(150);
    if (ImGui::BeginCombo("##uifloor", F.name.c_str())) {
        for (int f = 0; f < 7; f++)
            if (ImGui::Selectable((D.floors[(size_t)f].name + "##f" + std::to_string(f)).c_str(), f == st.floor)) st.floor = f;
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The floor shown", "Показанный этаж"));
    ImGui::SameLine();
    const char* seen_n[] = {T("Nothing visited", "Ничего не посещено"), T("Floor map found", "Карта этажа найдена"), T("All rooms visited", "Все комнаты посещены")};
    ImGui::SetNextItemWidth(170);
    ImGui::Combo("##uiseen", &st.seen, seen_n, 3);
    auto room_combo = [&](const char* id, const char* label, int& key) {
        ImGui::SameLine();
        const std::string pv = std::string(label) + ": " + (key >= 0 ? room_name(key) : std::string(T("none", "нет")));
        ImGui::SetNextItemWidth(160);
        if (ImGui::BeginCombo(id, pv.c_str(), ImGuiComboFlags_HeightLargest)) {
            if (ImGui::Selectable(T("none", "нет"), key < 0)) key = -1;
            std::set<int> listed;
            for (auto& r : F.recs) {
                if (!listed.insert(r.key).second) continue;
                std::string nm = room_name(r.key);
                if (r.kind == 1) nm += T("  (drawn while she is in it)", "  (видна, пока она в ней)");
                else if (r.kind == 2) nm += T("  (drawn once visited)", "  (видна после посещения)");
                if (ImGui::Selectable((nm + "##r" + std::to_string(r.key)).c_str(), r.key == key)) key = r.key;
            }
            ImGui::EndCombo();
        }
    };
    room_combo("##uihere", T("Her room", "Её комната"), st.here);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("YOUR POSITION; the compass shows on her floor only", "YOUR POSITION; компас - только на её этаже"));
    room_combo("##uitarget", T("Destination", "Цель"), st.target);
    ImGui::SameLine();
    const char* doors_n[] = {T("Doors locked", "Двери заперты"), T("Door keys found", "Ключи найдены"), T("Doors opened", "Двери открыты")};
    ImGui::SetNextItemWidth(140);
    ImGui::Combo("##uidoors", &st.doors, doors_n, 3);
    ImGui::SameLine();
    const char* mark_n[] = {T("No destination dot", "Без точки цели"), T("Dot, place 1", "Точка, место 1"), T("Dot, place 2", "Точка, место 2"),
                            T("Dot, place 3", "Точка, место 3"), T("Dot, place 4", "Точка, место 4")};
    int mk = std::clamp(st.mark, -1, 3) + 1;
    ImGui::SetNextItemWidth(140);
    if (ImGui::Combo("##uimark", &mk, mark_n, 5)) st.mark = mk - 1;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The four places the code puts the destination dot at, as the story asks", "Четыре места, куда код ставит точку цели по ходу сюжета"));
    ImGui::SameLine();
    int deg = (int)std::lround((st.facing & 4095) * 360.0 / 4096.0) % 360;
    ImGui::SetNextItemWidth(120);
    if (ImGui::SliderInt("##uiface", &deg, 0, 359, T("facing %d deg", "поворот %d град"))) st.facing = deg * 4096 / 360;

    // ---- how it is shown
    ImGui::Checkbox(T("Inventory frame", "Рамка инвентаря"), &st.inventory);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Tabs and portrait: while a tab is picked (on the map itself the game leaves them out)",
                                                          "Вкладки и портрет: пока выбирают вкладку (на самой карте игра их не рисует)"));
    ImGui::SameLine();
    if (ImGui::RadioButton(T("As the game", "Как в игре"), !v.mod)) v.mod = false;
    ImGui::SameLine();
    if (ImGui::RadioButton(T("With the mod", "С модом"), v.mod)) v.mod = true;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_u8(ui_map_dir(v.mods)).c_str());
    ImGui::SameLine();
    const char* scale_n[] = {"640x480", "1280x960", "1920x1440"};
    int ks = v.k - 1;
    ImGui::SetNextItemWidth(110);
    if (ImGui::Combo("##uiscale", &ks, scale_n, 3)) v.k = ks + 1;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The picture's size (bigger: a big PNG of the mod shows finer)", "Размер картинки (больше - крупный PNG мода виден детальнее)"));
    ImGui::SameLine();
    ImGui::Checkbox(T("Pulse", "Мигание"), &v.anim);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The pulsing colors as the game runs them (30 frames a second)", "Мигающие цвета, как в игре (30 кадров в секунду)"));
    ImGui::SameLine();
    ImGui::BeginDisabled(v.mods.empty());
    if (ImGui::Button(T("Export all pictures", "Выгрузить все картинки"))) {
        int n = 0;
        std::error_code ec;
        for (auto& t : ui_map_textures())
            if (!fs::exists(ui_map_dir(v.mods) / (std::string(t.id) + ".png"), ec) && export_pic(v, t)) n++;
        load_mod(v, v.mods);
        v.msg = strfmt(T("%d pictures exported (those already there are kept)", "Выгружено картинок: %d (лежавшие там не тронуты)"), n);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The game's pictures of this screen as PNG into textures\\ui\\map of the work folder (those already there are kept)",
                                  "Картинки этого экрана как в игре - PNG в textures\\ui\\map рабочей папки (лежащие там не трогаются)"));
    ImGui::SameLine();
    if (ImGui::Button(T("Open folder", "Открыть папку"))) {
        std::error_code ec;
        fs::create_directories(ui_map_dir(v.mods), ec);
        open_in_explorer(ui_map_dir(v.mods));
    }
    ImGui::EndDisabled();
    if (!v.msg.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", v.msg.c_str());
    }

    // ---- the screen, the panel
    render(v);
    const float panel_w = 380.0f, sp = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 av = ImGui::GetContentRegionAvail();
    const float sw = std::max(160.0f, av.x - panel_w - sp);
    float iw = sw, ih = iw * 0.75f;
    if (ih > av.y) {
        ih = std::max(120.0f, av.y);
        iw = ih / 0.75f;
    }
    ImGui::BeginChild("##uiscreen", ImVec2(sw, av.y), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (v.tex) {
        ImGui::Image(tref(v.tex), ImVec2(iw, ih));
        const ImVec2 p0 = ImGui::GetItemRectMin();
        const float sx = iw / 320.0f, sy = ih / 480.0f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        auto box = [&](const UiHit& h, ImU32 c, float th) {
            dl->AddRect(ImVec2(p0.x + h.x0 * sx - 1, p0.y + h.y0 * sy - 1), ImVec2(p0.x + h.x1 * sx + 1, p0.y + h.y1 * sy + 1), c, 0, 0, th);
        };
        if (!sel.empty())
            for (auto& h : v.hits)
                if (h.id == sel || h.id2 == sel) box(h, kPick, 2.0f);
        if (ImGui::IsItemHovered()) {
            const ImVec2 m = ImGui::GetIO().MousePos;
            const float mx = (m.x - p0.x) / sx, my = (m.y - p0.y) / sy;
            const UiHit* top = nullptr;
            for (auto& h : v.hits)   // the last drawn is on top
                if (mx >= h.x0 && mx < h.x1 && my >= h.y0 && my < h.y1) top = &h;
            if (top) {
                box(*top, kHov, 1.0f);
                ImGui::BeginTooltip();
                ImGui::TextUnformatted(el_name(top->id).c_str());
                if (!top->id2.empty()) ImGui::TextDisabled("%s", (std::string(T("tinted by ", "цвет: ")) + el_name(top->id2)).c_str());
                ImGui::TextDisabled("%s", T("Click: pick it", "Щелчок: выбрать"));
                ImGui::EndTooltip();
                if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) pick_folder(page + "/" + top->id);
            }
        }
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##uipanel", ImVec2(0, av.y), ImGuiChildFlags_Borders);
    const float pw = ImGui::GetContentRegionAvail().x;
    auto places = [&](const std::string& id) {
        int n = 0;
        for (auto& h : v.hits) n += h.id == id || h.id2 == id;
        ImGui::TextDisabled("%s", strfmt(T("On the screen now: %d", "Сейчас на экране: %d"), n).c_str());
    };
    auto links = [&](const char* label, bool of_tint) {   // the colors that tint the picture / the pictures the color tints
        std::vector<std::string> ids;
        for (auto& h : v.hits) {
            const std::string& o = of_tint ? h.id2 : h.id;
            if ((of_tint ? h.id : h.id2) == sel && !o.empty() && std::find(ids.begin(), ids.end(), o) == ids.end()) ids.push_back(o);
        }
        if (ids.empty()) return;
        ImGui::TextUnformatted(label);
        for (auto& o : ids)
            if (ImGui::SmallButton((el_name(o) + "##lk" + o).c_str())) pick_folder(page + "/" + o);
    };
    if (sel.empty()) {
        ImGui::SeparatorText(T("Map screen", "Экран карты"));
        ImGui::TextWrapped("%s", T("The inventory's MAP page as the game's code draws it: pictures of CORE.DAT (sprites) and what the code paints itself "
                                   "(rooms, lines, doors, the compass's needle, the legend's squares). Point at a part of the screen to see what it is, "
                                   "click to pick it; the tree on the left has them by groups.",
                                   "Страница MAP инвентаря, как её рисует код игры: картинки из CORE.DAT (спрайты) и то, что код рисует сам "
                                   "(комнаты, линии, двери, стрелка компаса, квадраты легенды). Наведи на часть экрана - видно, что это, щелчок - выбрать; "
                                   "в дереве слева они по группам."));
        ImGui::Spacing();
        ImGui::TextWrapped("%s", T("A picture: Export PNG, edit it (any size - a bigger one is drawn finer), the screen here shows it at once; "
                                   "the game takes it after Convert all (textures\\index.txt, as any texture). A color: change it in its panel - "
                                   "it is kept in colors.txt next to the pictures.",
                                   "Картинка: выгрузить PNG, поправить (любого размера - крупная рисуется детальнее), экран здесь покажет сразу; "
                                   "игра возьмёт после Convert all (textures\\index.txt, как любую текстуру). Цвет: поменять в его панели - "
                                   "хранится в colors.txt рядом с картинками."));
        ImGui::Spacing();
        int cc = 0;
        for (auto& c : ui_map_colors()) cc += color_changed(v, c.id);
        note(strfmt(T("%d pictures, %d colors; the mod: %d pictures changed (%d files), %d colors", "картинок %d, цветов %d; в моде: картинок изменено %d (файлов %d), цветов %d"),
                                         (int)ui_map_textures().size(), (int)ui_map_colors().size(), (int)v.differ.size(), (int)v.pics.size(), cc).c_str());
        note(v.mods.empty() ? T("No work folder set", "Рабочая папка не задана") : path_u8(ui_map_dir(v.mods)));
    } else if (const UiTex* t = ui_map_texture(sel)) {
        ImGui::SeparatorText((std::string(group_name(t->group)) + ": " + t->name).c_str());
        if (*t->tip) ImGui::TextWrapped("%s", t->tip);
        const int depth = (t->tpage >> 7) & 3;
        note(strfmt(T("page %02X (%d, %d), %d bits; palette %d, %d; window %d, %d, %dx%d; %s", "страница %02X (%d, %d), %d бит; палитра %d, %d; окно %d, %d, %dx%d; %s"),
                                         t->tpage, (t->tpage & 15) * 64, ((t->tpage >> 4) & 1) * 256, depth == 0 ? 4 : depth == 1 ? 8 : 16, clut_x(t->clut),
                                         clut_y(t->clut), t->u, t->v, t->w, t->h, t->file).c_str());
        int w = 0, h = 0;
        const unsigned g = thumb(v, *t, false, &w, &h);
        ImGui::TextUnformatted(T("The game's:", "В игре:"));
        const float z = std::max(1.0f, std::floor(std::min(pw / w, 192.0f / h)));
        checker_image(g, ImVec2(w * z, h * z));
        if (v.pics.count(t->id)) {
            int mw = 0, mh = 0;
            const unsigned m = thumb(v, *t, true, &mw, &mh);
            ImGui::TextUnformatted(strfmt(T("The mod's: %dx%d%s", "В моде: %dx%d%s"), mw, mh, v.differ.count(t->id) ? "" : T(" (as the game's)", " (как в игре)")).c_str());
            const float zm = std::min(pw / mw, 192.0f / mh);
            checker_image(m, ImVec2(mw * zm, mh * zm));
        }
        if (v.mods.empty())
            note(T("No work folder set", "Рабочая папка не задана"));
        else {
            const fs::path file = ui_map_dir(v.mods) / (std::string(t->id) + ".png");
            std::error_code ec;
            if (!fs::exists(file, ec)) {
                if (ImGui::Button(T("Export PNG", "Выгрузить PNG"))) {
                    v.msg = export_pic(v, *t) ? std::string() : std::string(T("Cannot write ", "Не удалось записать ")) + path_u8(file);
                    load_mod(v, v.mods);
                }
                ImGui::SameLine();
            }
            if (ImGui::Button(T("Open folder##el", "Открыть папку##el"))) {
                fs::create_directories(file.parent_path(), ec);
                open_in_explorer(file.parent_path());
            }
            note(path_u8(file));
        }
        ImGui::Spacing();
        links(T("Tinted by:", "Цвет:"), true);
        places(t->id);
    } else if (const UiColor* c = ui_map_color(sel)) {
        ImGui::SeparatorText((std::string(group_name(c->group)) + ": " + c->name).c_str());
        if (*c->tip) ImGui::TextWrapped("%s", c->tip);
        auto cur = ui_color_of(&v.cols, c->id);
        bool edited = false;
        for (int e = 0; e < (c->pulse ? 2 : 1); e++) {
            float f[3] = {((cur[e] >> 16) & 255) / 255.0f, ((cur[e] >> 8) & 255) / 255.0f, (cur[e] & 255) / 255.0f};
            const char* lb = !c->pulse ? "##uic0" : e == 0 ? T("pulse, one end##uic0", "мигание, один конец##uic0") : T("pulse, other end##uic1", "мигание, другой конец##uic1");
            ImGui::SetNextItemWidth(std::min(pw, 260.0f));
            if (ImGui::ColorEdit3(lb, f, ImGuiColorEditFlags_DisplayHex)) {
                cur[e] = (uint32_t)std::lround(f[0] * 255) << 16 | (uint32_t)std::lround(f[1] * 255) << 8 | (uint32_t)std::lround(f[2] * 255);
                if (!c->pulse) cur[1] = cur[0];
                edited = true;
            }
        }
        if (edited) {
            v.cols[c->id] = cur;
            v.cols_dirty = true;
            v.cols_at = SDL_GetTicks();
        }
        note((c->pulse ? strfmt(T("The game's: #%06X, #%06X", "В игре: #%06X, #%06X"), c->game[0], c->game[1])
                                            : strfmt(T("The game's: #%06X", "В игре: #%06X"), c->game[0])));
        const bool differs = cur[0] != c->game[0] || cur[1] != c->game[1];
        ImGui::BeginDisabled(!differs);
        if (ImGui::Button(T("As the game", "Как в игре"))) {
            v.cols.erase(c->id);
            v.cols_dirty = false;
            save_colors(v);
        }
        ImGui::EndDisabled();
        if (!v.mods.empty()) note(path_u8(ui_map_dir(v.mods) / "colors.txt"));
        note((std::string(T("In the code: ", "В коде: ")) + c->code));
        ImGui::Spacing();
        links(T("Paints:", "Красит:"), false);
        places(c->id);
    } else
        note(sel);
    ImGui::EndChild();
}

}  // namespace dc
