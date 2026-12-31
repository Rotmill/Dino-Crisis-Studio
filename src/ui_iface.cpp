// The studio's section Interface (21.11.2026; the player: "people want to replace, say, the game's interface... a section of
// the studio where the UI elements are, the map and all the UI elements of the map; neatly sorted, shown: you can see the map
// as the game shows it, the map screen, what elements, what textures and procedural things it is made of"). Stage 1 - the
// inventory's MAP screen (iface_map.h: the elements, the game's tables, the software render).
//   The tree (S151: Item icons beside Map screen): ui Interface > Map screen > its groups > the elements: pictures (a window of
//   video memory; Export PNG - into the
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
#include "placement.h"   // (S150) item_name: the items an icon is drawn for
#include "ui.h"

namespace dc {

struct IfaceView {
    bool loaded = false, ok = false;        // ok: the disc's pictures are read; (S191) the map's tables - data.ok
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
    std::string revealed_icons;             // (S150) the same for the items' icons
    std::string start_words, msg;
    bool started = false;
    // 22.12.2026 (S187): the pictures painted in a colour, by sets (kSets): the colour (of the brightest texel), the game's, that texel's
    // brightness; made - the mod's are the game's painted; own - the mod has other pictures there (the modder's: not touched)
    struct SetState { uint32_t color = 0, game = 0; int m = 255; bool made = false, own = false; };
    std::map<std::string, SetState> sets;
    std::set<std::string> ed;               // painted anew, not written yet
    uint32_t ed_at = 0;
    std::set<std::string> hov;              // the elements of the panel's row under the mouse: outlined on the screen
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

// 22.12.2026 (S187, the player: "I would like players to be able to set up, to change the colour of the map, of the map's elements - all
// of the map's elements"): the code paints 16 colours itself (ui_map_colors: colors.txt); what it draws as pictures - by sets, a set one
// colour: each texel's brightness times that colour (the brightest texel gets the colour itself), into the mod as any replaced picture.
// Pictures the code tints are not here (the arrows, the save point: their tints are among the 16), nor the portrait and the letters
struct PicSet { const char* id; const char* group; const char* name; const char* tip; const char* pics[6]; };
const PicSet kSets[] = {
    {"set_mark", "Marks", "Destination dot", "Dr. Kirk's place: drawn only when the item Pulse Receiver opens the map", {"mark_destination"}},
    {"set_legend", "Legend", "Words", "SAVE POINT, DESTINATION, YOUR POSITION and the dashes before them",
     {"legend_save_point", "legend_save_point_t", "legend_dash", "legend_destination", "legend_your_position"}},
    {"set_compass", "Compass", "Ring and marks", "The compass without its needle",
     {"compass_ring_top", "compass_ring_bottom", "compass_left", "compass_top", "compass_right", "compass_bottom"}},
    {"set_background", "Background", "Picture behind the map", "Behind every page of the inventory too", {"frame_background"}},
    {"set_tabs", "Frame", "Words of the tabs", "ITEM, EQUIP, MAP, MIX, EXIT", {"frame_tab_item", "frame_tab_equip", "frame_tab_map", "frame_tab_mix", "frame_tab_exit"}},
    {"set_plate", "Frame", "Plate of a tab", "Under the words of the five tabs; the picked one's tint is Tab picked", {"frame_tab_plate"}},
    {"set_name", "Frame", "Name REGINA", "Under the portrait", {"frame_name"}},
};
const PicSet* set_of(const std::string& pic) {
    const std::string of = ui_pic_of(pic);
    for (const PicSet& s : kSets)
        for (const char* p : s.pics)
            if (p && of == p) return &s;
    return nullptr;
}
// 25.12.2026 (S191): a set's pictures on this disc: a word of another language may have further parts (<id>_2)
std::vector<const UiTex*> set_pics(const PicSet& s) {
    std::vector<const UiTex*> o;
    for (const char* p : s.pics)
        for (auto& t : ui_map_textures())
            if (p && ui_pic_of(t.id) == p) o.push_back(&t);
    return o;
}
int px_value(uint32_t p) { return (int)std::max({p & 255u, (p >> 8) & 255u, (p >> 16) & 255u}); }
uint32_t px_rgb(uint32_t p) { return (p & 255u) << 16 | (p & 0xFF00u) | ((p >> 16) & 255u); }   // 0xRRGGBB of a texel (its bytes R, G, B, A)
uint32_t px_paint(uint32_t p, uint32_t rgb, int m) {
    const int v = px_value(p);
    auto ch = [&](int s) { return (uint32_t)std::clamp((int)((rgb >> s) & 255u) * v / m + (((int)((rgb >> s) & 255u) * v % m) * 2 >= m ? 1 : 0), 0, 255); };
    return (p & 0xFF000000u) | ch(16) | ch(8) << 8 | ch(0) << 16;
}

// each set's colour now: of the game's pictures, of the mod's painted ones; or the modder's own pictures there
void sets_read(IfaceView& v) {
    v.sets.clear();
    for (const PicSet& s : kSets) {
        IfaceView::SetState q;
        const UiTex* bt = nullptr;
        size_t bi = 0;
        int m = -1;
        std::map<std::string, std::vector<uint32_t>> g;
        for (const UiTex* t : set_pics(s)) {
            std::vector<uint32_t>& px = g[t->id];
            ui_tex_pixels(v.vram, *t, px);
            for (size_t i = 0; i < px.size(); i++)
                if ((px[i] >> 24) && px_value(px[i]) > m) {
                    m = px_value(px[i]);
                    bt = t;
                    bi = i;
                    q.game = px_rgb(px[i]);
                }
        }
        if (!bt) continue;
        q.m = std::max(1, m);
        q.color = q.game;
        bool any = false;
        for (auto& kv : g) any = any || v.differ.count(kv.first) > 0;
        if (any) {
            auto bp = v.pics.find(bt->id);
            bool ok = bp != v.pics.end() && bi < bp->second.px.size();
            const uint32_t c = ok ? px_rgb(bp->second.px[bi]) : 0;
            for (auto& kv : g) {
                auto p = v.pics.find(kv.first);
                ok = ok && p != v.pics.end() && p->second.px.size() == kv.second.size();
                for (size_t i = 0; ok && i < kv.second.size(); i++) {
                    if (!(kv.second[i] >> 24)) {   // (S187, the review) nothing there in the game's: an outline, a glow drawn in - his picture
                        ok = !(p->second.px[i] >> 24);
                        continue;
                    }
                    const uint32_t a = px_paint(kv.second[i], c, q.m), b = p->second.px[i];
                    for (int k = 0; k < 32; k += 8) ok = ok && std::abs((int)((a >> k) & 255u) - (int)((b >> k) & 255u)) <= 1;
                }
                if (!ok) break;
            }
            q.made = ok;
            q.own = !ok;
            if (ok) q.color = c;
        }
        v.sets[s.id] = q;
    }
}

// a set painted in a colour: shown at once, written by iface_flush
void set_paint(IfaceView& v, const PicSet& s, uint32_t rgb) {
    IfaceView::SetState& q = v.sets[s.id];
    q.color = rgb;
    q.made = true;
    for (const UiTex* t : set_pics(s)) {
        UiPic p;
        p.w = t->w;
        p.h = t->h;
        ui_tex_pixels(v.vram, *t, p.px);
        for (uint32_t& x : p.px) x = px_paint(x, rgb, q.m);
        v.pics[t->id] = std::move(p);
        v.differ.insert(t->id);
    }
    v.pics_ver++;
    v.drop_thumbs('m');
    v.drawn.clear();
    v.ed.insert(s.id);
    v.ed_at = SDL_GetTicks();
}

// a colour's square, a click opens the picker; true - changed
bool swatch(const char* id, uint32_t& rgb) {
    float f[3] = {((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f};
    if (!ImGui::ColorEdit3(id, f, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_DisplayHex)) return false;
    rgb = (uint32_t)std::lround(f[0] * 255) << 16 | (uint32_t)std::lround(f[1] * 255) << 8 | (uint32_t)std::lround(f[2] * 255);
    return true;
}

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

// 16.12.2026 (S150): the work folder's textures\ui\map and textures\ui\icons as last read; the map's own pictures among the
// mod's (the icons' are there too)
std::string ui_dirs_sig(const fs::path& mods) { return dir_sig(ui_map_dir(mods)) + "|" + dir_sig(ui_icons_dir(mods)); }
int map_differ(const IfaceView& v) {
    int n = 0;
    for (auto& t : ui_map_textures()) n += v.differ.count(t.id) ? 1 : 0;
    return n;
}
int map_pics(const IfaceView& v) {
    int n = 0;
    for (auto& t : ui_map_textures()) n += v.pics.count(t.id) ? 1 : 0;
    return n;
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
        const UiTex* t = ui_any_texture(kv.first);   // (S150) an icon too
        if (!t) continue;
        std::vector<uint32_t> g;
        ui_tex_pixels(v.vram, *t, g);
        const UiPic& p = kv.second;
        bool same = p.w == t->w && p.h == t->h && p.px.size() == g.size();
        for (size_t i = 0; same && i < g.size(); i++)
            if ((g[i] >> 24) || (p.px[i] >> 24)) same = g[i] == p.px[i];
        if (!same) v.differ.insert(kv.first);
    }
    v.ed.clear();
    sets_read(v);   // (S187)
    v.pics_ver++;
    v.drop_thumbs('m');
    v.drawn.clear();
    v.dir_sig = mods.empty() ? std::string() : ui_dirs_sig(mods);
}

void default_state(IfaceView& v) {
    v.st = UiMapState();
    if (!v.data.ok) return;
    std::vector<int> keys;   // her room and the destination: rooms of the first floor drawn always
    for (auto& r : v.data.floors[0].recs)
        if (r.kind == 0 && std::find(keys.begin(), keys.end(), r.key) == keys.end()) keys.push_back(r.key);
    if (!keys.empty()) v.st.here = keys[0];
    if (keys.size() > 2) v.st.target = keys[2];
}

void load_all(IfaceView& v, Disc& d, const fs::path& mods) {
    v.loaded = true;
    v.image = path_u8(d.image_path);
    v.data = ui_map_data();   // (S191) read as the image was opened; without it the icons are shown all the same
    v.ok = ui_map_vram(d, v.vram, v.core, &v.why);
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
        if (ui_dirs_sig(v.mods) != v.dir_sig) load_mod(v, v.mods);
    }
}

// the destination dot and what the game sets with it: its room is the destination, its floor is the one open
void dot_put(UiMapState& st, const UiMapData& D, int n) {
    st.mark = n;
    const UiMapDot* d = ui_map_dot(n);
    if (!d) return;
    st.target = d->room;
    st.floor = std::max(0, ui_map_floor_of(D, d->room));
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
        else if (key == "mark") dot_put(st, v.data, std::clamp(iv, -1, 3));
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
    if (id == "mark_destination") dot_put(st, D, std::max(st.mark, 0));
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

// 15.12.2026 (S140, the audit 15.12 O4; the player: "Group A"): Export PNG writes into the export folder (source\textures\ui\map),
// as every Export of the studio - no more into the mod; a file already there is kept (your edit stays). Replace... of the header
// puts a picture into the mod (textures\ui\map of the work folder), Revert takes it out. 1 written, 0 kept, -1 not written
int export_pic(IfaceView& v, const UiTex& t, const fs::path& dir) {
    std::error_code ec;
    const fs::path p = dir / (std::string(t.id) + ".png");
    if (fs::exists(p, ec)) return 0;
    fs::create_directories(dir, ec);
    std::vector<uint32_t> px;
    ui_tex_pixels(v.vram, t, px);
    return write_png(p, t.w, t.h, px.data()) ? 1 : -1;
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
    v.dir_sig = ui_dirs_sig(v.mods);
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
    iface_flush();
    struct Row { std::string id, name, hint, group; };
    std::vector<Row> rows;
    if (v.data.ok) {   // (S191) not read: the row alone, its page says why
        for (auto& t : ui_map_textures()) rows.push_back({t.id, t.name, strfmt(T("picture %dx%d", "картинка %dx%d"), t.w, t.h), t.group});
        for (auto& c : ui_map_colors()) rows.push_back({c.id, c.name, c.pulse ? T("color, pulses", "цвет, мигает") : T("color", "цвет"), c.group});
    }
    auto in = [&](const Row& r) {
        return fmatch({"ui", "Interface", "Интерфейс", "Map screen", "Экран карты", r.group, group_name(r.group), r.name, r.id});
    };
    bool any = !v.data.ok && fmatch({"ui", "Interface", "Интерфейс", "Map screen", "Экран карты"});
    for (auto& r : rows) any = any || in(r);
    // a new pick of this section (on the screen, by a link, --select): its branches open once, its row scrolled to
    const bool reveal = !sel_.f && sel_folder_.rfind(page, 0) == 0 && sel_folder_ != v.revealed;
    const std::string rev_id = reveal && sel_folder_.size() > page.size() + 1 ? sel_folder_.substr(page.size() + 1) : std::string();
    std::string rev_group;
    for (auto& r : rows)
        if (r.id == rev_id) rev_group = r.group;
    if (reveal) v.revealed = sel_folder_;
    // 16.12.2026 (S150, the player: "where are the icons of the weapons... the ammo, the items"; "yes, add the icons"): the items'
    // icons - a row of their own, a leaf each; the row's page shows all twelve, a leaf picks one (Replace... at the top takes it)
    const std::string ipage = kPageIfaceIcons;
    std::vector<const UiTex*> icons;
    for (auto& t : ui_icon_textures())
        if (fmatch({"ui", "Interface", "Интерфейс", "icons", "иконки", "Item icons", "Иконки предметов", t.name, t.id, t.tip}))
            icons.push_back(&t);
    const bool ireveal = !sel_.f && sel_folder_.rfind(ipage, 0) == 0 && sel_folder_ != v.revealed_icons;
    const std::string irev = ireveal && sel_folder_.size() > ipage.size() + 1 ? sel_folder_.substr(ipage.size() + 1) : std::string();
    if (ireveal) v.revealed_icons = sel_folder_;
    // (S151) a pick gone off a page: coming back to the same one (Show in its place, My mod's Show) opens the tree to it again
    if (sel_.f || sel_folder_.rfind(page, 0) != 0) v.revealed.clear();
    if (sel_.f || sel_folder_.rfind(ipage, 0) != 0) v.revealed_icons.clear();
    // 16.12.2026 (S149, the player: "the top one, ui, makes no sense here: take ui away, lift it - let Map screen be right there"):
    // the section ui went away while the map screen was all it held. (S151, the player: "now a common folder for them is needed:
    // put them under UI, a folder, a group; and in it Map screen and Item icons"): the section ui again, both rows in it; a pick
    // of either page from elsewhere opens it
    if (!any && icons.empty()) return;
    if (reveal || ireveal) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    if (!section("ui", "ui", "Interface", "Интерфейс")) return;
    bool clicked = false;
    if (any && !v.data.ok) {
        if (row_leaf("ui_map_none", T("Map screen", "Экран карты"), T("not read on this disc", "на этом диске не прочитан"), !sel_.f && sel_folder_ == page)) clicked = true;
        if (reveal && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.3f);
    } else if (any && (!flt_.empty() || reveal)) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
    if (any && v.data.ok && row_branch("ui_map", T("Map screen", "Экран карты"), T("the inventory's MAP page", "страница MAP инвентаря"), !sel_.f && sel_folder_ == page, &clicked)) {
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
    if (!icons.empty()) {
        if (!flt_.empty() || (ireveal && !irev.empty())) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        bool iclicked = false;
        if (row_branch("ui_icons", T("Item icons", "Иконки предметов"), T("the inventory's and the weapon switch's", "инвентаря и смены оружия"),
                       !sel_.f && sel_folder_ == ipage, &iclicked)) {
            if (ireveal && irev.empty() && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.3f);
            for (const UiTex* t : icons) {
                const std::string key = ipage + "/" + t->id, nid = std::string("ui_ic_") + t->id;
                if (row_leaf(nid.c_str(), t->name, v.differ.count(t->id) ? T("in the mod", "в моде") : "", !sel_.f && sel_folder_ == key))
                    pick_folder(key);
                if (ireveal && irev == t->id && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(0.3f);
            }
            ImGui::TreePop();
        }
        if (iclicked) pick_folder(ipage);
    }
    ImGui::TreePop();
}

std::string App::iface_title() {
    if (sel_folder_.rfind(kPageIfaceIcons, 0) == 0) {   // 16.12.2026 (S150): the items' icons
        int n = 0;
        if (iface_ && iface_->ok)
            for (auto& t : ui_icon_textures()) n += iface_->differ.count(t.id) ? 1 : 0;
        return strfmt(T("Interface: item icons - %d pictures; the mod changes %d", "Интерфейс: иконки предметов - картинок %d; мод меняет %d"),
                      (int)ui_icon_textures().size(), n);
    }
    if (!iface_ || !iface_->ok || !iface_->data.ok) return T("Interface: map screen", "Интерфейс: экран карты");
    const IfaceView& v = *iface_;
    int cc = 0;
    for (auto& c : ui_map_colors()) cc += color_changed(v, c.id);
    return strfmt(T("Interface: map screen - %d pictures, %d colors; the mod changes %d pictures, %d colors",
                    "Интерфейс: экран карты - картинок %d, цветов %d; мод меняет картинок %d, цветов %d"),
                  (int)ui_map_textures().size(), (int)ui_map_colors().size(), map_differ(v), cc);
}

// 22.12.2026 (S187): the pictures painted: their PNGs into the mod half a second after the last change, listed for the game by the
// studio (textures\\index.txt, as Replace... does); the page then reads them as the mod's
void App::iface_flush() {
    if (!iface_) return;
    IfaceView& v = *iface_;
    if (v.ed.empty() || SDL_GetTicks() - v.ed_at <= 500 || ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
    std::set<std::string> ed;
    ed.swap(v.ed);
    if (v.mods.empty()) {
        v.msg = "No work folder: the colors are not kept";
        return;
    }
    const fs::path dir = ui_map_dir(v.mods);
    std::error_code ec;
    fs::create_directories(dir, ec);
    bool ok = true;
    for (const PicSet& s : kSets) {
        if (!ed.count(s.id)) continue;
        for (const UiTex* t : set_pics(s)) {
            auto p = v.pics.find(t->id);
            if (p != v.pics.end()) ok = write_png(dir / u8path(std::string(t->id) + ".png"), p->second.w, p->second.h, p->second.px.data()) && ok;
        }
    }
    rep_after(false, true);
    v.msg = ok ? std::string() : "Cannot write into " + path_u8(dir);
}

void App::iface_unpaint(const std::string& set) {
    if (!iface_) return;
    IfaceView& v = *iface_;
    v.ed.clear();
    std::error_code ec;
    for (const PicSet& s : kSets) {
        if (!set.empty() && set != s.id) continue;
        auto q = v.sets.find(s.id);
        if (q == v.sets.end() || !q->second.made) continue;
        for (const UiTex* t : set_pics(s)) {
            const fs::path p = ui_map_dir(v.mods) / u8path(std::string(t->id) + ".png");
            if (fs::exists(p, ec)) rep_bin(p);
        }
    }
    rep_after(false, true);
}

void App::view_iface_map() {
    if (!iface_) iface_ = std::make_shared<IfaceView>();
    IfaceView& v = *iface_;
    sync(v, disc_, work_of(set_, work_root()), !v.cols_dirty && v.ed.empty());
    flush_colors(v);
    iface_flush();
    if (!v.ok || !v.data.ok) {
        const std::string& why = v.ok ? v.data.why : v.why;
        center_msg(why.empty() ? T("The map screen is not read", "Экран карты не прочитан") : why);
        return;
    }
    const std::string page = kPageIfaceMap;
    const std::string sel = sel_folder_.size() > page.size() + 1 ? sel_folder_.substr(page.size() + 1) : std::string();
    if (sel != v.shown_sel) {
        v.shown_sel = sel;
        if (!sel.empty()) show_element(v, sel);
    }
    if (!v.start_words.empty()) {
        v.mod = view_mods_;
        state_words(v, v.start_words);
        view_mods_ = v.mod;   // (S187) the word "mod" of a check: the one switch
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
    const int target0 = st.target;
    room_combo("##uitarget", T("Destination", "Цель"), st.target);
    if (st.target != target0) st.mark = -1;   // the dot goes with its own room
    ImGui::SameLine();
    const char* doors_n[] = {T("Doors locked", "Двери заперты"), T("Door keys found", "Ключи найдены"), T("Doors opened", "Двери открыты")};
    ImGui::SetNextItemWidth(140);
    ImGui::Combo("##uidoors", &st.doors, doors_n, 3);
    ImGui::SameLine();
    auto dot_name = [&](int n) {
        const UiMapDot* d = ui_map_dot(n);
        return d ? std::string(T("Dot in ", "Точка в ")) + room_name(d->room) : std::string(T("No destination dot", "Без точки цели"));
    };
    ImGui::SetNextItemWidth(140);
    if (ImGui::BeginCombo("##uimark", dot_name(st.mark).c_str())) {
        for (int n = -1; n < 4; n++)
            if (ImGui::Selectable(dot_name(n).c_str(), n == st.mark)) dot_put(st, D, n);
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Dr. Kirk's place: the item Pulse Receiver opens the map with this dot, in one of four rooms as the story goes",
                                                          "Место доктора Кирка: предмет Pulse Receiver открывает карту с этой точкой, в одной из четырёх комнат по ходу сюжета"));
    ImGui::SameLine();
    int deg = (int)std::lround((st.facing & 4095) * 360.0 / 4096.0) % 360;
    ImGui::SetNextItemWidth(120);
    if (ImGui::SliderInt("##uiface", &deg, 0, 359, T("facing %d deg", "поворот %d град"))) st.facing = deg * 4096 / 360;

    // ---- how it is shown
    ImGui::Checkbox(T("Inventory frame", "Рамка инвентаря"), &st.inventory);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Tabs and portrait: while a tab is chosen and on the pages ITEM and EQUIP (the open map has none)",
                                                          "Вкладки и портрет: пока выбирают вкладку и на страницах ITEM и EQUIP (на открытой карте их нет)"));
    ImGui::SameLine();
    mods_switch(path_u8(ui_map_dir(v.mods)).c_str());   // (S187) the one of every page
    v.mod = view_mods_;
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
    if (ImGui::Button(T("Export all pictures", "Выгрузить все картинки")) && (!set_.base.empty() || choose_base())) {
        int n = 0, kept = 0, bad = 0;
        for (auto& t : ui_map_textures()) {
            const int r = export_pic(v, t, iface_export_dir());
            n += r == 1;
            kept += r == 0;
            bad += r < 0;
        }
        v.msg = strfmt(T("%d pictures exported into source\\textures\\ui\\map, %d kept (yours stay)",
                         "Выгружено картинок в source\\textures\\ui\\map: %d, оставлено: %d (ваши)"), n, kept);
        if (bad) v.msg += strfmt(T(", %d not written", ", не записано: %d"), bad);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The game's pictures of this screen as PNG into source\\textures\\ui\\map (those already there are kept).\n"
                                  "Edit one, then Replace... at the top with it (or drop it on the window): the mod is built, the game shows it",
                                  "Картинки этого экрана как в игре - PNG в source\\textures\\ui\\map (лежащие там не трогаются).\n"
                                  "Поправь картинку, затем Replace... сверху (или брось её на окно): мод собирается, игра её показывает"));
    ImGui::SameLine();
    if (ImGui::Button(T("Open folder", "Открыть папку")) && (!set_.base.empty() || choose_base())) {
        std::error_code ec;
        fs::create_directories(iface_export_dir(), ec);
        open_in_explorer(iface_export_dir());
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The exported pictures (source\\textures\\ui\\map)", "Выгруженные картинки (source\\textures\\ui\\map)"));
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
        for (auto& h : v.hits)   // (S187) the row of the panel under the mouse
            if (v.hov.count(h.id) || (!h.id2.empty() && v.hov.count(h.id2))) box(h, kHov, 1.5f);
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
    v.hov.clear();
    auto color_put = [&](const UiColor& c, const std::array<uint32_t, 2>& cur) {   // a colour of the code changed
        v.cols[c.id] = cur;
        if (!c.pulse) v.cols[c.id][1] = cur[0];
        v.cols_dirty = true;
        v.cols_at = SDL_GetTicks();
        view_mods_ = true;   // the screen shows it
        if (c.pulse) v.anim = true;
    };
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
        hint_line("Click a part of the screen, or change a color here",
                  "A color here: at once in the mod (textures\\ui\\map), the game takes it on its next look at the mods\n"
                  "A name: that element alone - what paints it, its picture, Export PNG\n"
                  "Your own picture instead of one: pick it, then Replace... at the top (or drop it on the window)");
        const float fh = ImGui::GetFrameHeight(), nx = ImGui::GetCursorPosX() + fh * 2 + 10, rw = fh;
        bool changed_any = false;
        std::string unpaint;
        for (auto& g : kGroups) {
            bool head = false;
            auto title = [&] {
                if (head) return;
                head = true;
                ImGui::Spacing();
                ImGui::TextDisabled("%s%s", T(g.en, g.ru), std::string(g.key) == "Frame" ? T(" (not on the open map)", " (на открытой карте её нет)") : "");
            };
            auto name_row = [&](const char* name, const char* tip, const std::string& go, const std::vector<std::string>& ids, bool changed) {
                ImGui::SameLine();
                ImGui::SetCursorPosX(nx);
                ImGui::AlignTextToFramePadding();
                if (ImGui::Selectable(name, false, 0, ImVec2(std::max(60.0f, ImGui::GetContentRegionAvail().x - rw - 6), fh - 4))) pick_folder(page + "/" + go);
                if (ImGui::IsItemHovered()) {
                    v.hov.insert(ids.begin(), ids.end());
                    if (*tip) ImGui::SetTooltip("%s", tip);
                }
                changed_any = changed_any || changed;
            };
            for (const UiColor& c : ui_map_colors()) {
                if (std::string(c.group) != g.key) continue;
                title();
                ImGui::PushID(c.id);
                auto cur = ui_color_of(&v.cols, c.id);
                bool ed = swatch("##c0", cur[0]);
                if (c.pulse) {
                    ImGui::SameLine(0, 2);
                    ed = swatch("##c1", cur[1]) || ed;
                }
                if (ed) {
                    if (!v.cols_dirty) show_element(v, c.id);
                    color_put(c, cur);
                }
                const bool ch = cur[0] != c.game[0] || (c.pulse && cur[1] != c.game[1]);
                name_row(c.name, c.tip, c.id, {c.id}, ch);
                if (ch && reset_dot(c.pulse ? strfmt("Revert: #%06X, #%06X", c.game[0], c.game[1]) : strfmt("Revert: #%06X", c.game[0]))) {
                    v.cols.erase(c.id);
                    v.cols_dirty = false;
                    save_colors(v);
                }
                ImGui::PopID();
            }
            for (const PicSet& s : kSets) {
                auto q = v.sets.find(s.id);
                if (std::string(s.group) != g.key || q == v.sets.end()) continue;
                title();
                ImGui::PushID(s.id);
                uint32_t c = q->second.color;
                ImGui::BeginDisabled(q->second.own);
                if (swatch("##c0", c)) {
                    if (v.ed.empty()) show_element(v, s.pics[0]);
                    view_mods_ = true;
                    set_paint(v, s, c);
                }
                ImGui::EndDisabled();
                if (q->second.own && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", "Your own picture is there: Revert it first (click the name, then Revert at the top)");
                std::vector<std::string> ids;
                for (const UiTex* t : set_pics(s)) ids.push_back(t->id);
                name_row(s.name, s.tip, s.pics[0], ids, q->second.made);
                if (q->second.made && reset_dot("Revert: the game's picture")) unpaint = s.id;
                ImGui::PopID();
            }
        }
        ImGui::Spacing();
        bool all = false;
        ImGui::BeginDisabled(!changed_any);
        all = ImGui::Button("Revert all colors");
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", changed_any ? "Every color here as the game has it (your own pictures stay)" : "Every color is the game's");
        if (all) {
            v.cols.clear();
            v.cols_dirty = false;
            save_colors(v);
            iface_unpaint(std::string());
        } else if (!unpaint.empty())
            iface_unpaint(unpaint);
        ImGui::Spacing();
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
        {   // (S140) Export PNG into the export folder; Replace... and Revert at the top (the header), as any texture
            const fs::path xf = iface_export_dir() / (std::string(t->id) + ".png");
            if (ImGui::Button(T("Export PNG", "Выгрузить PNG")) && (!set_.base.empty() || choose_base())) {
                const int r = export_pic(v, *t, iface_export_dir());
                v.msg = r > 0 ? std::string() : r == 0 ? std::string(T("Kept: yours is there already", "Оставлен: там уже ваш"))
                                                        : std::string(T("Cannot write ", "Не удалось записать ")) + path_u8(xf);
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("The game's picture as PNG into source\\textures\\ui\\map (a file already there is kept)",
                                          "Картинка игры - PNG в source\\textures\\ui\\map (лежащий там файл не трогается)"));
            ImGui::SameLine();
            if (ImGui::Button(T("Open folder##el", "Открыть папку##el")) && (!set_.base.empty() || choose_base())) {
                std::error_code ec;
                fs::create_directories(iface_export_dir(), ec);
                open_in_explorer(iface_export_dir());
            }
            note(T("Replace... at the top: your picture instead of it (or drop it on the window)",
                   "Replace... сверху: ваша картинка вместо неё (или бросьте её на окно)"));
            if (!set_.base.empty()) note(path_u8(xf));
        }
        ImGui::Spacing();
        if (const PicSet* s = set_of(t->id)) {   // (S187) its set's colour
            auto q = v.sets.find(s->id);
            if (q != v.sets.end()) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted("Color");
                ImGui::SameLine();
                uint32_t c = q->second.color;
                bool undo = false;
                ImGui::BeginDisabled(q->second.own);
                if (swatch("##setc", c)) {
                    view_mods_ = true;
                    set_paint(v, *s, c);
                }
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", q->second.own ? "Your own picture is there: Revert at the top takes it out"
                                                          : "The game's picture painted in it, its light and dark kept");
                if (q->second.made) undo = reset_dot("Revert: the game's picture");
                if (s->pics[1]) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", ("of " + std::string(s->name)).c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", s->tip);
                }
                if (undo) iface_unpaint(s->id);
            }
            ImGui::Spacing();
        }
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
        if (edited) color_put(*c, cur);
        note((c->pulse ? strfmt(T("The game's: #%06X, #%06X", "В игре: #%06X, #%06X"), c->game[0], c->game[1])
                                            : strfmt(T("The game's: #%06X", "В игре: #%06X"), c->game[0])));
        const bool differs = cur[0] != c->game[0] || cur[1] != c->game[1];
        ImGui::BeginDisabled(!differs);
        if (ImGui::Button(T("Revert###uicgame", "Как в игре###uicgame"))) {
            v.cols.erase(c->id);
            v.cols_dirty = false;
            save_colors(v);
        }
        ImGui::EndDisabled();
        if (!v.mods.empty()) note(path_u8(ui_map_dir(v.mods) / "colors.txt"));
        note((std::string(disc_.v11 ? T("In the code: ", "В коде: ") : T("In the code of USA v1.1: ", "В коде USA v1.1: ")) + c->code));
        ImGui::Spacing();
        links(T("Paints:", "Красит:"), false);
        places(c->id);
    } else
        note(sel);
    ImGui::EndChild();
}

// 16.12.2026 (S150, the player: "where are the icons of the weapons... the ammo, the items - the mini icons of the weapon switch
// and of the inventory"; "yes, add the icons"): the items' icons - the twelve as the game has them (or as the mod has them), each
// with the items the game draws it for; a click picks one: its panel (the game's, the mod's, Export PNG; Replace... and Revert at
// the top, as any picture)
void App::view_iface_icons() {
    if (!iface_) iface_ = std::make_shared<IfaceView>();
    IfaceView& v = *iface_;
    sync(v, disc_, work_of(set_, work_root()), !v.cols_dirty);
    if (!v.ok) {
        center_msg(v.why.empty() ? T("The icons are not read", "Иконки не прочитаны") : v.why);
        return;
    }
    const std::string page = kPageIfaceIcons;
    const std::string sel = sel_folder_.size() > page.size() + 1 ? sel_folder_.substr(page.size() + 1) : std::string();
    const fs::path xdir = source_root() / "textures" / "ui" / "icons";
    const auto& icons = ui_icon_textures();
    // the items each one is drawn for: those of the inventory's lists (0x01..0x23), by the high nibble of byte 0 of their records
    std::vector<std::vector<std::pair<int, std::string>>> its(icons.size());
    const ExeImage& x = exe();
    for (int i = 1; x.ok() && i <= 0x23; i++)
        if (const uint8_t* r = x.ptr(0x800A576Cu + 12u * (uint32_t)i)) {
            const size_t n = r[0] >> 4;
            const std::string nm = font_signs(item_name(i));   // the font's signs as they show ({#70} is "+")
            bool had = n >= its.size() || nm.empty();
            for (size_t k = 0; !had && k < its[n].size(); k++) had = its[n][k].second == nm;
            if (!had) its[n].push_back({i, nm});
        }
    // ---- how they are shown, Export all, the folder
    mods_switch(path_u8(ui_icons_dir(v.mods)).c_str());   // (S187) the one of every page
    v.mod = view_mods_;
    ImGui::SameLine();
    if (ImGui::Button(T("Export all icons", "Выгрузить все иконки")) && (!set_.base.empty() || choose_base())) {
        int n = 0, kept = 0, bad = 0;
        for (auto& t : icons) {
            const int r = export_pic(v, t, xdir);
            n += r == 1;
            kept += r == 0;
            bad += r < 0;
        }
        v.msg = strfmt(T("%d icons exported into source\\textures\\ui\\icons, %d kept (yours stay)",
                         "Выгружено иконок в source\\textures\\ui\\icons: %d, оставлено: %d (ваши)"), n, kept);
        if (bad) v.msg += strfmt(T(", %d not written", ", не записано: %d"), bad);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", T("The game's icons as PNG into source\\textures\\ui\\icons (those already there are kept).\n"
                                  "Edit one, then Replace... at the top with it (or drop it on the window): the mod is built, the game shows it",
                                  "Иконки как в игре - PNG в source\\textures\\ui\\icons (лежащие там не трогаются).\n"
                                  "Поправь иконку, затем Replace... сверху (или брось её на окно): мод собирается, игра её показывает"));
    ImGui::SameLine();
    if (ImGui::Button(T("Open folder", "Открыть папку")) && (!set_.base.empty() || choose_base())) {
        std::error_code ec;
        fs::create_directories(xdir, ec);
        open_in_explorer(xdir);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The exported icons (source\\textures\\ui\\icons)", "Выгруженные иконки (source\\textures\\ui\\icons)"));
    if (!v.msg.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", v.msg.c_str());
    }
    // ---- the icons, a cell each: its name, its picture x4 (the mod's when shown with the mod), "in the mod"; the panel on the right
    const float panel_w = 380.0f, sp = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 av = ImGui::GetContentRegionAvail();
    ImGui::BeginChild("##uiicons", ImVec2(std::max(160.0f, av.x - panel_w - sp), av.y));
    const float cell = 116.0f, isz = 64.0f, lh = ImGui::GetTextLineHeightWithSpacing();
    const int cols = std::max(1, (int)((ImGui::GetContentRegionAvail().x + sp) / (cell + sp)));
    const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    for (size_t i = 0; i < icons.size(); i++) {
        const UiTex& t = icons[i];
        if (i % (size_t)cols) ImGui::SameLine();
        const ImVec2 c0 = ImGui::GetCursorScreenPos();
        const bool picked = sel == t.id;
        if (ImGui::Selectable((std::string(t.name) + "###ic_" + t.id).c_str(), picked, 0, ImVec2(cell, lh + isz + lh + 10)))
            pick_folder(page + "/" + t.id);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", (std::string(t.name) + "\n" + t.tip + T("\nClick: pick it", "\nЩелчок: выбрать")).c_str());
        int w = 0, h = 0;
        const unsigned tx = thumb(v, t, v.mod && v.pics.count(t.id), &w, &h);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (tx && w > 0 && h > 0) {
            const float s = std::min(isz / w, isz / h);
            const ImVec2 p0(c0.x + (cell - w * s) * 0.5f, c0.y + lh + 4 + (isz - h * s) * 0.5f);
            if (pio.DrawCallback_SetSamplerNearest) dl->AddCallback(pio.DrawCallback_SetSamplerNearest, nullptr);
            dl->AddImage(tref(tx), p0, ImVec2(p0.x + w * s, p0.y + h * s));
            if (pio.DrawCallback_SetSamplerLinear) dl->AddCallback(pio.DrawCallback_SetSamplerLinear, nullptr);
        }
        if (v.differ.count(t.id)) dl->AddText(ImVec2(c0.x + 4, c0.y + lh + isz + 8), kPick, T("in the mod", "в моде"));
        if (picked) dl->AddRect(c0, ImVec2(c0.x + cell, c0.y + lh + isz + lh + 10), kPick, 3.0f, 0, 2.0f);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##uiiconpanel", ImVec2(0, av.y), ImGuiChildFlags_Borders);
    const float pw = ImGui::GetContentRegionAvail().x;
    const UiTex* t = sel.empty() ? nullptr : ui_icon_texture(sel);
    if (!t) {
        ImGui::SeparatorText(T("Item icons", "Иконки предметов"));
        hint_line("Click an icon: it is shown here with the items it is drawn for",
                  "The twelve icons of the inventory's lists; the weapon switch draws the weapons' and the ammo's.\n"
                  "Yours: Export PNG, edit it (any size), then Replace... at the top or drop it on the window;\n"
                  "Revert at the top takes it out");
        ImGui::Spacing();
        int nd = 0, nf = 0;
        for (auto& i : icons) {
            nd += v.differ.count(i.id) ? 1 : 0;
            nf += v.pics.count(i.id) ? 1 : 0;
        }
        note(strfmt(T("%d icons; the mod: %d changed (%d files)", "иконок %d; в моде: изменено %d (файлов %d)"), (int)icons.size(), nd, nf));
        note(v.mods.empty() ? T("No work folder set", "Рабочая папка не задана") : path_u8(ui_icons_dir(v.mods)));
    } else {
        const int num = ui_icon_number(t->id);
        ImGui::SeparatorText(t->name);
        if (*t->tip) ImGui::TextWrapped("%s", t->tip);
        note(strfmt(T("icon %d; page %02X (%d, %d), 4 bits; palette %d, %d; window %d, %d, %dx%d; %s",
                      "иконка %d; страница %02X (%d, %d), 4 бит; палитра %d, %d; окно %d, %d, %dx%d; %s"),
                    num, t->tpage, (t->tpage & 15) * 64, ((t->tpage >> 4) & 1) * 256, clut_x(t->clut), clut_y(t->clut), t->u, t->v, t->w, t->h, t->file));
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
        const fs::path xf = xdir / (std::string(t->id) + ".png");
        if (ImGui::Button(T("Export PNG", "Выгрузить PNG")) && (!set_.base.empty() || choose_base())) {
            const int r = export_pic(v, *t, xdir);
            v.msg = r > 0 ? std::string() : r == 0 ? std::string(T("Kept: yours is there already", "Оставлен: там уже ваш"))
                                                    : std::string(T("Cannot write ", "Не удалось записать ")) + path_u8(xf);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The game's icon as PNG into source\\textures\\ui\\icons (a file already there is kept)",
                                      "Иконка игры - PNG в source\\textures\\ui\\icons (лежащий там файл не трогается)"));
        ImGui::SameLine();
        if (ImGui::Button(T("Open folder##ic", "Открыть папку##ic")) && (!set_.base.empty() || choose_base())) {
            std::error_code ec;
            fs::create_directories(xdir, ec);
            open_in_explorer(xdir);
        }
        note(T("Replace... at the top: your picture instead of it (or drop it on the window)",
               "Replace... сверху: ваша картинка вместо неё (или бросьте её на окно)"));
        if (!set_.base.empty()) note(path_u8(xf));
        ImGui::Spacing();
        if (num >= 0 && num < (int)its.size() && !its[(size_t)num].empty()) {
            ImGui::TextUnformatted(T("The game draws it for:", "Игра рисует её у предметов:"));
            for (auto& s : its[(size_t)num]) {   // (S187) a click: the item's card on tables - Items
                if (ImGui::Selectable(strfmt("%s###icit%d", s.second.c_str(), s.first).c_str())) item_show(s.first);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "tables - Items with it: its picture, its texts, the rooms with it");
            }
        }
    }
    ImGui::EndChild();
}

// 22.12.2026 (S187): the icon n for another page (an item's card): the mod's while Mods shows them
unsigned App::iface_icon_tex(int n, int* w, int* h) {
    const auto& ic = ui_icon_textures();
    if (n < 0 || n >= (int)ic.size()) return 0;
    if (!iface_) iface_ = std::make_shared<IfaceView>();
    IfaceView& v = *iface_;
    sync(v, disc_, work_of(set_, work_root()), !v.cols_dirty);
    if (!v.ok) return 0;
    const UiTex& t = ic[(size_t)n];
    return thumb(v, t, view_mods_ && v.pics.count(t.id), w, h);
}

// 15.12.2026 (S140, the audit 15.12 O4): the map pictures in the header's Replace... and Revert (ui_replace.cpp kind 9)
std::string App::iface_pic_picked() const {
    // 15.12.2026 (S142): one picked on All textures too
    if (!sel_.f && sel_folder_ == kPageTexLib)
        return tl_ready_.load() && tl_pick_ >= 0 && tl_pick_ < (int)tl_items_.size() ? tl_items_[(size_t)tl_pick_].ui : std::string();
    if (sel_.f) return std::string();
    for (const char* pg : {kPageIfaceMap, kPageIfaceIcons}) {   // 16.12.2026 (S150): an icon too
        const std::string page = std::string(pg) + "/";
        if (sel_folder_.size() <= page.size() || sel_folder_.compare(0, page.size(), page) != 0) continue;
        const std::string id = sel_folder_.substr(page.size());
        return ui_any_texture(id) ? id : std::string();
    }
    return std::string();
}

fs::path App::iface_pic_file(const fs::path& root, const std::string& id, int* w, int* h) const {
    if (const UiTex* t = ui_any_texture(id)) {   // (S150) an icon too
        if (w) *w = t->w;
        if (h) *h = t->h;
    }
    return ui_tex_dir(root, id) / u8path(id + ".png");
}

bool App::iface_game_pixels(const std::string& id, int& w, int& h, std::vector<uint32_t>& px) {
    const UiTex* t = ui_any_texture(id);   // (S150) an icon too
    if (!t || !iface_ || !iface_->ok) return false;
    ui_tex_pixels(iface_->vram, *t, px);
    w = t->w;
    h = t->h;
    return true;
}

void App::iface_reread() {
    if (iface_ && iface_->ok && !iface_->mods.empty()) load_mod(*iface_, iface_->mods);
}

fs::path App::iface_export_dir() const { return source_root() / "textures" / "ui" / "map"; }

// 16.12.2026 (S150): where a picture of the Interface is picked - an icon's page or the map screen's
std::string App::iface_page_of(const std::string& id) const {
    return std::string(ui_icon_texture(id) ? kPageIfaceIcons : kPageIfaceMap) + "/" + id;
}
bool App::iface_is_icon(const std::string& id) const { return ui_icon_texture(id) != nullptr; }

}  // namespace dc
