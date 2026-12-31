// 09.11.2026 (S26, D9: "the state for Test in game - the stage, the bag, the flags: do it"): the arrow by Test in game opens the
// window of the state the test starts with - the quicksave of the room's stage (the newest or a picked one), the bag, the
// weapons, flags set or cleared. Kept in settings.json (ui.test); written only into the copy the game starts from
// (data\studio_test.dcss, test_prepare): the player's quicksaves are read, never written. 11.11.2026 (S37n): the quicksave is any
// of the game chosen in Game and folders (data\quicksaves, data, its own folder), of any stage; the copy - next to it.
//
// The quicksave (.dcss, savestate.c): its RAM from 0x224 of the file, 2 MB, no checksum. In it (the game's addresses, as the
// game's cheats read them, dc_cheats.c): the bag 0x800C16FC (cells {item, count, flags, 0}, as many as the byte 0x800C132E), the
// weapons 0x800C13D8 (bits 1..10 - the items 1..10), the banks of flags (0x8009CB48 + 8 * bank: the address of its bits, then
// their count), the ammo the game counts 0x800C60C8 (u16 for each ammo 0x10..0x1A: the sum of the bag's). The game's block
// 0x800C12E8..0x800C1B1C has a copy 0x834 lower, taken on the way into a room (func_800614EC gives it back on Continue after a
// death): what lies in the block is written in both.
#include "ui.h"

#include <windows.h>

#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>

#include "i18n.h"

namespace dc {

namespace {
constexpr size_t kRamAt = 0x224, kRamN = 0x200000;
constexpr uint32_t kInv = 0xC16FC, kCap = 0xC132E, kPool = 0xC60C8, kWeap = 0xC13D8, kHand = 0xB94CC, kBanks = 0x9CB48,
                   kRoomAt = 0xC12F0, kBlk0 = 0xC12E8, kBlk1 = 0xC1B1C, kSnap = 0x834;
constexpr int kBagLo = 0x10, kBagHi = 0x23;   // the bag's items: ammo 0x10..0x1A, healing 0x1B..0x23 (as the cheats' Give)

uint32_t rd32(const uint8_t* r, uint32_t a) { return r[a] | r[a + 1] << 8 | r[a + 2] << 16 | (uint32_t)r[a + 3] << 24; }
uint32_t ram_at(uint32_t p, uint32_t len) {   // the game's pointer -> RAM; 0 - not RAM
    p &= 0x1FFFFFFFu;
    return (p && p + len <= kRamN) ? p : 0u;
}
int bag_cap(const uint8_t* r) { const int n = r[kCap]; return n > 0 && n <= 32 ? n : 0; }
int pk_max(const uint8_t* r, int id) { return r[0xA576Cu + 12u * (uint32_t)(id & 0xFF) + 1u]; }   // a stack's most: byte +1 of the item's record
int pk_flags(const uint8_t* r, int id) {   // as func_8006FD00: 0x12..0x1F - the jump table 0x80019600 ("jr ra; li v0, N"), else 1
    if ((unsigned)(id - 0x12) >= 14u) return 1;
    const uint32_t t = ram_at(rd32(r, 0x19600u + 4u * (uint32_t)(id - 0x12)), 8u);
    const uint32_t w = t ? rd32(r, t + 4u) : 0u;
    return (w >> 16) == 0x2402u ? (int)(w & 0xFFu) : 1;
}
int hand_bit(const uint8_t* r) {   // the weapon in her hands: 0x1x shotgun, 0x2x handgun, 0x3x grenade gun (+ variant) -> its bit
    const int w = r[kHand], c = w >> 4, base = c == 1 ? 1 : c == 2 ? 5 : c == 3 ? 9 : 0;
    const int b = base ? base + (w & 0xF) : 0;
    return b >= 1 && b <= 10 ? 1 << b : 0;
}
int weapons(const uint8_t* r, uint32_t at = kWeap) { return r[at] | r[at + 1] << 8; }
uint32_t flag_bits(const uint8_t* r, int bank, int bit) {   // the bank's bits in RAM (0 - not a bank of this save, or past its end)
    if (bank < 0 || bank >= 16 || bit < 0) return 0;
    const uint32_t n = rd32(r, kBanks + 8u * (uint32_t)bank + 4u);
    if (n < 8 || n > 4096 || (uint32_t)bit >= n) return 0;
    return ram_at(rd32(r, kBanks + 8u * (uint32_t)bank), (n + 7) / 8);
}
int flag_get(const uint8_t* r, int key) {   // 0 / 1; -1 - not in this save
    const int bit = key % 1000;
    const uint32_t a = flag_bits(r, key / 1000, bit);
    return a ? (r[a + (bit >> 3)] >> (bit & 7)) & 1 : -1;
}
bool in_block(uint32_t a) { return a >= kBlk0 && a < kBlk1; }
std::vector<std::pair<int, int>> save_bag(const uint8_t* r) {   // the save's bag: its cells with a count
    std::vector<std::pair<int, int>> v;
    for (int i = 0, cap = bag_cap(r); i < cap; i++)
        if (r[kInv + 4u * i + 1u]) v.push_back({r[kInv + 4u * i], r[kInv + 4u * i + 1u]});
    return v;
}
std::string when(fs::file_time_type t) {   // MSVC: a file's time counts 100 ns from 1601, as FILETIME
    const long long v = (long long)t.time_since_epoch().count();
    FILETIME ft{(DWORD)(v & 0xFFFFFFFF), (DWORD)(v >> 32)}, lt;
    SYSTEMTIME st;
    if (!FileTimeToLocalFileTime(&ft, &lt) || !FileTimeToSystemTime(&lt, &st)) return std::string();
    return strfmt("%02d.%02d %02d:%02d", st.wDay, st.wMonth, st.wHour, st.wMinute);
}
std::string room_of(int stage, int room) { return stage >= 0 && room >= 0 ? strfmt("ST%X%02X", stage, room) : std::string("?"); }
std::string low_s(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
const ImVec4 kOrange(1.0f, 0.62f, 0.25f, 1.0f);
}  // namespace

int test_stage(const std::string& stem) {
    return stem.size() >= 3 ? (int)std::strtol(stem.substr(2, 1).c_str(), nullptr, 16) : -1;
}

void App::ts_load() {
    if (ts_loaded_) return;
    ts_loaded_ = true;
    ts_ = TestState();
    auto it = set_.ui.find("test");
    if (it == set_.ui.end() || !it->is_object()) return;
    const json& t = *it;
    if (auto s = t.find("save"); s != t.end() && s->is_string()) ts_.save = s->get<std::string>();   // 11.11.2026 (S37n): one, any stage
    if (auto b = t.find("bag"); b != t.end() && b->is_array()) {
        ts_.bag_on = true;
        for (auto& e : *b)
            if (e.is_array() && e.size() == 2 && e[0].is_number_integer() && e[1].is_number_integer()) {
                const int id = e[0].get<int>(), n = e[1].get<int>();
                if (id >= kBagLo && id <= kBagHi && n >= 1) ts_.bag.push_back({id, std::min(n, 255)});
            }
    }
    if (auto w = t.find("weapons"); w != t.end() && w->is_number_integer()) {
        ts_.weap_on = true;
        ts_.weap = w->get<int>() & 0x7FE;
    }
    if (auto f = t.find("flags"); f != t.end() && f->is_object())
        for (auto& kv : f->items()) {
            int b = -1, n = -1;
            if (sscanf(kv.key().c_str(), "%d/%d", &b, &n) == 2 && b >= 0 && b < 16 && n >= 0 && n < 1000 && kv.value().is_number_integer())
                ts_.flags[b * 1000 + n] = kv.value().get<int>() ? 1 : 0;
        }
    if (auto l = t.find("light"); l != t.end() && l->is_boolean()) ts_.light = l->get<bool>();   // 12.11.2026 (S40): New light
}

void App::ts_store() {
    json t = json::object();
    if (!ts_.save.empty()) t["save"] = ts_.save;
    if (ts_.bag_on) {
        json b = json::array();
        for (auto& c : ts_.bag) b.push_back(json::array({c.first, c.second}));
        t["bag"] = b;
    }
    if (ts_.weap_on) t["weapons"] = ts_.weap & 0x7FE;
    if (!ts_.flags.empty()) {
        json f = json::object();
        for (auto& kv : ts_.flags) f[strfmt("%d/%d", kv.first / 1000, kv.first % 1000)] = kv.second;
        t["flags"] = f;
    }
    if (ts_.light) t["light"] = true;   // 12.11.2026 (S40)
    if (t.empty()) set_.ui.erase("test");
    else set_.ui["test"] = t;
    save_settings();
}

void App::ts_scan(bool now) {
    // 11.11.2026 (S37n): the quicksaves of the game Test in game starts, in its folder: data\quicksaves (the released game since
    // 13.10.2026), data (the builds before it), the folder itself (the dev)
    std::error_code ec;
    const fs::path g = test_game();
    const fs::path root = g.empty() ? fs::path() : fs::absolute(g, ec).parent_path();
    if (!now && root == ts_saves_of_ && ImGui::GetTime() - ts_saves_at_ < 1.0) return;
    ts_saves_of_ = root;
    ts_saves_at_ = ImGui::GetTime();
    ts_saves_.clear();
    if (root.empty()) return;
    const fs::path dirs[3] = {root / "data" / "quicksaves", root / "data", root};
    const char* rels[3] = {"data/quicksaves/", "data/", ""};
    for (int k = 0; k < 3; k++)
        for (auto& e : fs::directory_iterator(dirs[k], ec)) {
            if (!e.is_regular_file(ec)) continue;
            const std::string n = upper(path_u8(e.path().filename()));
            if (n.size() < 14 || n.compare(0, 9, "QUICKSAVE") != 0 || n.compare(n.size() - 5, 5, ".DCSS") != 0) continue;
            TsSave s;
            s.path = e.path();
            s.rel = rels[k] + path_u8(e.path().filename());
            s.t = e.last_write_time(ec);
            std::ifstream in(e.path(), std::ios::binary);
            in.seekg(kRamAt + kRoomAt);
            char rs[2] = {0, 0};
            if (in.read(rs, 2)) {   // the room, then the stage (0x800C12F0)
                s.room = (uint8_t)rs[0];
                s.stage = (uint8_t)rs[1];
            }
            ts_saves_.push_back(s);
        }
    std::stable_sort(ts_saves_.begin(), ts_saves_.end(), [](const TsSave& a, const TsSave& b) { return a.t > b.t; });
}

// 11.11.2026 (S37n, the player: "make a quicksave, and from it into any room"): the picked one when it is there, else the newest -
// of any stage (31.10.2026 the test took only the room's stage; on its door to another stage the game loads that stage's code
// itself, measured 01.11.2026)
const App::TsSave* App::test_save(bool* chosen) {
    ts_scan();
    ts_load();
    if (chosen) *chosen = false;
    if (!ts_.save.empty())
        for (const TsSave& s : ts_saves_)
            if (upper(s.rel) == upper(ts_.save)) {
                if (chosen) *chosen = true;
                return &s;
            }
    return ts_saves_.empty() ? nullptr : &ts_saves_[0];   // the newest first
}

std::string App::ts_save_label(const TsSave& s) {
    return strfmt("%s (%s, %s)", path_u8(s.path.filename()).c_str(), room_of(s.stage, s.room).c_str(), when(s.t).c_str());
}

const uint8_t* App::ts_ram(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::last_write_time(p, ec);
    if (ec) return nullptr;
    if (p != ts_ram_of_ || t != ts_ram_t_) {
        ts_ram_of_ = p;
        ts_ram_t_ = t;
        ts_ram_.clear();
        Bytes b(kRamAt + kRamN);
        std::ifstream in(p, std::ios::binary);
        if (in.read((char*)b.data(), (std::streamsize)b.size()) && !memcmp(b.data(), "DCSS", 4)) ts_ram_ = std::move(b);
    }
    return ts_ram_.empty() ? nullptr : ts_ram_.data() + kRamAt;
}

std::string App::ts_apply(Bytes& b, int* skipped) {
    ts_load();
    if (skipped) *skipped = 0;
    if (!ts_.bag_on && !ts_.weap_on && ts_.flags.empty()) return std::string();
    if (b.size() < kRamAt + kRamN || memcmp(b.data(), "DCSS", 4) != 0) return "Not a quicksave of the game: the test's state cannot go into it";
    uint8_t* r = b.data() + kRamAt;
    if (ts_.bag_on) {
        const int cap = bag_cap(r);
        if (!cap) return "No bag in this quicksave: the test's bag cannot go into it";
        int pool[11] = {}, k = 0;
        for (int i = 0; i < cap; i++) {   // the cells in a row, as the game keeps them (it closes the gap of a cell used up)
            uint8_t e[4] = {0, 0, 0, 0};
            while (k < (int)ts_.bag.size()) {
                const int id = ts_.bag[k].first, mx = pk_max(r, id);
                k++;
                if (id < kBagLo || id > kBagHi || mx <= 0) continue;
                const int n = std::clamp(ts_.bag[k - 1].second, 1, mx);
                e[0] = (uint8_t)id;
                e[1] = (uint8_t)n;
                e[2] = (uint8_t)pk_flags(r, id);
                if (id <= 0x1A) pool[id - 0x10] += n;
                break;
            }
            for (uint32_t at : {kInv, kInv - kSnap}) memcpy(r + at + 4u * (uint32_t)i, e, 4);
        }
        for (int j = 0; j < 11; j++) {   // the game loads by its own count (dc_qslot_pool_sync)
            r[kPool + 2u * j] = (uint8_t)pool[j];
            r[kPool + 2u * j + 1] = (uint8_t)(pool[j] >> 8);
        }
    }
    if (ts_.weap_on) {   // the one in her hands stays: she would hold a weapon she has not
        const int keep = hand_bit(r);
        for (uint32_t at : {kWeap, kWeap - kSnap}) {
            const int v = (weapons(r, at) & ~0x7FE) | (ts_.weap & 0x7FE) | keep;
            r[at] = (uint8_t)v;
            r[at + 1] = (uint8_t)(v >> 8);
        }
    }
    for (auto& kv : ts_.flags) {
        const int bit = kv.first % 1000;
        const uint32_t a = flag_bits(r, kv.first / 1000, bit);
        if (!a) {
            if (skipped) (*skipped)++;
            continue;
        }
        const uint32_t at = a + (bit >> 3);
        const uint8_t m = (uint8_t)(1u << (bit & 7));
        for (uint32_t x : {at, in_block(at) ? at - kSnap : 0u}) {
            if (!x) continue;
            if (kv.second) r[x] |= m;
            else r[x] &= (uint8_t)~m;
        }
    }
    return std::string();
}

std::string App::ts_summary() {
    ts_load();
    std::string s;
    auto add = [&](const std::string& x) { s += (s.empty() ? "" : ", ") + x; };
    if (ts_.bag_on) add(ts_.bag.empty() ? std::string("an empty bag") : strfmt("the bag set (%d)", (int)ts_.bag.size()));
    if (ts_.weap_on) add("the weapons set");
    if (!ts_.flags.empty()) add(strfmt("%d flag%s", (int)ts_.flags.size(), ts_.flags.size() == 1 ? "" : "s"));
    if (ts_.light) add("the new light");   // 12.11.2026 (S40): not of the quicksave - the game's light (test_launch)
    return s;
}

// 12.11.2026 (S40): As in the quicksave: all - the bag, the weapons, the flags as the quicksave has them; the quicksave picked and
// New light (not of the quicksave) stay
void App::ts_clear_qs() {
    const std::string save = ts_.save;
    const bool light = ts_.light;
    ts_ = TestState();
    ts_.save = save;
    ts_.light = light;
}

// the game, the quicksave the test starts from and the state, or why it cannot start (the button's tooltip)
std::string App::test_from_note(const DiscFile* f) {
    if (!f || f->cat != "rooms") return std::string();
    const std::string why = test_game_why();   // 11.11.2026 (S37n)
    if (!why.empty()) return why;
    bool chosen = false;
    const TsSave* s = test_save(&chosen);
    if (!s) return test_no_qs();
    std::string note = "Starts " + path_u8(test_game().filename()) + " from " + ts_save_label(*s) + (chosen ? ", picked" : "");
    const std::string st = ts_summary();
    if (!st.empty()) note += "\nState: " + st;
    return note;
}

bool App::test_prepare(const DiscFile* f, fs::path& copy, std::string& err) {
    if (!f) {
        err = "No room picked";
        return false;
    }
    ts_scan(true);
    const TsSave* s = test_save();   // 11.11.2026 (S37n): the picked one, else the newest - of any stage
    if (!s) {
        err = test_no_qs();
        return false;
    }
    const fs::path from = s->path;
    Bytes b;
    if (!read_file(from, b)) {
        err = "cannot read " + path_u8(from);
        return false;
    }
    ts_skipped_ = 0;
    err = ts_apply(b, &ts_skipped_);
    if (!err.empty()) return false;
    // 11.11.2026 (S37n): next to it (the release's data\quicksaves, the dev's own folder). A copy: a quicksave made during the
    // test goes into it, the player's stay as they are
    copy = from.parent_path() / "studio_test.dcss";
    if (!write_file(copy, b.data(), b.size())) {
        err = "cannot write " + path_u8(copy);
        return false;
    }
    std::error_code ec;   // its room story (what the scripts of the rooms hide or show) goes with it
    const fs::path st = fs::path(from.wstring() + L".story"), sc = fs::path(copy.wstring() + L".story");
    if (fs::is_regular_file(st, ec)) fs::copy_file(st, sc, fs::copy_options::overwrite_existing, ec);
    else fs::remove(sc, ec);
    return true;
}

std::vector<int> App::ts_flag_hits(const std::string& q, size_t most) {
    std::vector<int> v;
    int b = -1, n = -1;
    if (sscanf(q.c_str(), "%d/%d", &b, &n) == 2) {   // bank/bit
        if (fdict_ready_.load() && b >= 0 && b < 16 && n >= 0 && n < fdict_bits_[b]) v.push_back(b * 1000 + n);
        return v;
    }
    std::vector<std::string> words;
    std::string w;
    for (char c : low_s(q) + " ") {
        if (c == ' ') {
            if (!w.empty()) words.push_back(w);
            w.clear();
        } else w.push_back(c);
    }
    if (words.empty()) return v;
    std::set<int> keys;
    if (fdict_ready_.load())
        for (auto& kv : fdict_) keys.insert(kv.first);
    for (auto& kv : flag_names_) keys.insert(kv.first);
    for (int k : keys) {
        if (k / 1000 >= 16) continue;   // 255: the scripts' own marker
        const std::string t = low_s(flag_title(k));
        bool all = true;
        for (auto& x : words) all = all && t.find(x) != std::string::npos;
        if (!all) continue;
        v.push_back(k);
        if (v.size() >= most) break;
    }
    return v;
}

void App::win_tstate() {
    if (!show_tstate_) return;
    ts_load();
    win_keep("tstate", ImVec2(520, 580));   // 30.11.2026 (S94): the size the player dragged it to (was until the studio closed)
    // 22.12.2026 (S183, the audit: it came up on the left, over the tree, far from its arrow): under its button, at the right
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 12, vp->WorkPos.y + ImGui::GetFrameHeight() + 18), ImGuiCond_Appearing, ImVec2(1, 0));
    if (!ImGui::Begin("Test in game state###tstate", &show_tstate_)) {
        ImGui::End();
        return;
    }
    win_esc(show_tstate_);
    win_kept("tstate");
    bool store = false;
    TsSave cur;
    bool chosen = false;
    const std::string why = test_game_why();
    if (why.empty())
        if (const TsSave* s = test_save(&chosen)) cur = *s;
    // 11.11.2026 (S37n): the game and the quicksave it starts from - any quicksave of that game, of any stage: its door takes the
    // test into any room
    ImGui::AlignTextToFramePadding();
    if (!why.empty()) ImGui::TextColored(kOrange, "%s", "No game chosen");
    else ImGui::Text("Game: %s", path_u8(test_game().filename()).c_str());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", why.empty() ? path_u8(test_game()).c_str() : why.c_str());
    ImGui::SameLine();
    if (ImGui::Button("Game and folders...")) folders_open();
    if (why.empty()) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Start from");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        const std::string pv = cur.path.empty() ? std::string("No quicksave in this game yet") : (chosen ? "" : "The newest: ") + ts_save_label(cur);
        if (ImGui::BeginCombo("##tsfrom", pv.c_str(), ImGuiComboFlags_HeightLargest)) {
            if (ImGui::Selectable("The newest", !chosen)) {
                ts_.save.clear();
                store = true;
            }
            for (int i = 0; i < (int)ts_saves_.size(); i++) {
                const TsSave& s = ts_saves_[i];
                ImGui::PushID(i);
                if (ImGui::Selectable(ts_save_label(s).c_str(), chosen && s.path == cur.path)) {
                    ts_.save = s.rel;
                    store = true;
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", path_u8(s.path).c_str());
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The game's quicksaves, the newest first: any of them takes the test into any room");
        if (cur.path.empty()) ImGui::TextColored(kOrange, "%s", "Press F10 once in that game: the test starts from that quicksave");
    }
    // 12.11.2026 (S40, the player: "yes, add it"): the new light in the test's game - the room's light of the mod's lights.json
    // (Lights) and RoomBake (Bake lights, Room Lighting), baked into the room in place of the painted one. Off: nothing given - the
    // light the game is set to (the dev's .bat sets DC_LIGHTS_JSON=0, DC_ROOM_RELIGHT=0 for 1.07, only when they are not set)
    if (ImGui::Checkbox("New light", &ts_.light)) store = true;
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", "On: the test's game shows your lights and their light map (Light sources, Bake lights) in place of\n"
                                "the painted light. Off: as the game is set.\n"
                                "The game shows it with its GRAPHICS > Lighting on Full");
    const uint8_t* r = cur.path.empty() ? nullptr : ts_ram(cur.path);
    ImGui::Spacing();
    // the bag
    if (ImGui::CollapsingHeader("Bag##tsbag", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Checkbox("Set the bag", &ts_.bag_on)) {
            if (ts_.bag_on && ts_.bag.empty() && r) ts_.bag = save_bag(r);
            store = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Off: the bag as it is in the quicksave");
        const int cap = r ? bag_cap(r) : 10;
        if (!ts_.bag_on) {
            std::string s;
            if (r)
                for (auto& c : save_bag(r)) s += (s.empty() ? "" : ", ") + item_title(c.first) + strfmt(" x%d", c.second);
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", !r ? "-" : s.empty() ? "Empty" : s.c_str());
            ImGui::PopStyleColor();
        } else {
            int drop = -1;
            const float x = ImGui::GetFrameHeight();
            for (int i = 0; i < (int)ts_.bag.size(); i++) {
                ImGui::PushID(i);
                auto& c = ts_.bag[i];
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
                if (ImGui::BeginCombo("##it", item_title(c.first).c_str(), ImGuiComboFlags_HeightLargest)) {
                    for (int id = kBagLo; id <= kBagHi; id++) {
                        if (id == kBagLo) ImGui::TextDisabled("%s", "Ammo");
                        if (id == 0x1B) ImGui::TextDisabled("%s", "Healing");
                        ImGui::PushID(id);
                        if (ImGui::Selectable(item_title(id).c_str(), id == c.first)) {
                            c.first = id;
                            store = true;
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                const int mx = r ? std::max(1, pk_max(r, c.first)) : 255;
                c.second = std::clamp(c.second, 1, mx);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - x - ImGui::GetStyle().ItemSpacing.x);
                ImGui::BeginDisabled(mx <= 1);
                ImGui::SliderInt("##n", &c.second, 1, std::max(mx, 2));
                ImGui::EndDisabled();
                if (ImGui::IsItemDeactivatedAfterEdit()) store = true;
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("A stack holds up to %d", mx);
                ImGui::SameLine();
                if (ImGui::Button("x", ImVec2(x, 0))) drop = i;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Take it out");
                if (i >= cap) {
                    ImGui::SameLine();
                    ImGui::TextColored(kOrange, "%s", "!");
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The bag of this quicksave holds %d: this one stays out", cap);
                }
                ImGui::PopID();
            }
            if (drop >= 0) {
                ts_.bag.erase(ts_.bag.begin() + drop);
                store = true;
            }
            ImGui::BeginDisabled((int)ts_.bag.size() >= cap);
            if (ImGui::Button("Add")) {
                ts_.bag.push_back({0x1B, 1});
                store = true;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(!r);
            if (ImGui::Button("As in the quicksave")) {
                ts_.bag = save_bag(r);
                store = true;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("%d / %d", (int)ts_.bag.size(), cap);
        }
    }
    // the weapons
    if (ImGui::CollapsingHeader("Weapons##tsweap")) {
        const int hand = r ? hand_bit(r) : 0, have = r ? weapons(r) & 0x7FE : 0;
        if (ImGui::Checkbox("Set the weapons", &ts_.weap_on)) {
            if (ts_.weap_on && !ts_.weap) ts_.weap = have;
            store = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Off: the weapons as they are in the quicksave");
        const float half = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x * 0.5f;
        for (int i = 1; i <= 10; i++) {
            bool on = ((ts_.weap_on ? ts_.weap | hand : have) >> i) & 1;
            ImGui::BeginDisabled(!ts_.weap_on || ((hand >> i) & 1));
            if (ImGui::Checkbox(strfmt("%s##w%d", item_title(i).c_str(), i).c_str(), &on)) {
                ts_.weap = on ? ts_.weap | 1 << i : ts_.weap & ~(1 << i);
                store = true;
            }
            ImGui::EndDisabled();
            if (((hand >> i) & 1) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", "In her hands in the quicksave: stays");
            if (i % 2) ImGui::SameLine(half);
        }
    }
    // the flags
    if (ImGui::CollapsingHeader("Flags##tsflags", ImGuiTreeNodeFlags_DefaultOpen)) {
        int drop = -1;
        for (auto& kv : ts_.flags) {
            ImGui::PushID(kv.first);
            bool v = kv.second != 0;
            if (ImGui::Checkbox("##v", &v)) {
                kv.second = v ? 1 : 0;
                store = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", v ? "On in the test" : "Off in the test");
            ImGui::SameLine();
            ImGui::TextUnformatted(flag_title(kv.first).c_str());
            ImGui::SameLine();
            const int was = r ? flag_get(r, kv.first) : -1;
            ImGui::TextDisabled("%d/%d, in the quicksave: %s", kv.first / 1000, kv.first % 1000, was < 0 ? "-" : was ? "on" : "off");
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) drop = kv.first;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "As in the quicksave");
            ImGui::PopID();
        }
        if (drop >= 0) {
            ts_.flags.erase(drop);
            store = true;
        }
        if (ts_.flags.empty()) ImGui::TextDisabled("%s", "As in the quicksave");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##tsfq", "Add a flag: a word of its name, or bank/bit (0/12)", ts_flag_q_, sizeof ts_flag_q_);
        if (ts_flag_q_[0]) {
            // 30.11.2026 (S94, the player: "windows with lists must stretch... so the whole list shows"): every flag like it (were
            // the first 12), in a list 12 rows tall at first; its bottom edge drags it taller or lower
            const std::vector<int> hits = ts_flag_hits(ts_flag_q_, 2000);
            if (!hits.empty()) {
                const float tq_row = ImGui::GetTextLineHeightWithSpacing();
                const float tq_h = list_h("tsfq", rows_h((int)hits.size(), tq_row), rows_h(12, tq_row));
                const ImVec2 tq0 = ImGui::GetCursorScreenPos();
                const float tq_w = ImGui::GetContentRegionAvail().x;
                if (ImGui::BeginChild("##tsfqhits", ImVec2(tq_w, tq_h), ImGuiChildFlags_Borders)) {
                    ImGuiListClipper clip;
                    clip.Begin((int)hits.size());
                    while (clip.Step())
                        for (int j = clip.DisplayStart; j < clip.DisplayEnd; j++) {
                            const int key = hits[(size_t)j];
                            const int was = r ? flag_get(r, key) : -1;
                            if (ImGui::Selectable(strfmt("%s   %d/%d##fh%d", flag_title(key).c_str(), key / 1000, key % 1000, key).c_str())) {
                                ts_.flags[key] = was == 1 ? 0 : 1;   // what the quicksave has not
                                ts_flag_q_[0] = 0;
                                store = true;
                            }
                            if (ImGui::IsItemHovered()) ImGui::SetTooltip("In the quicksave: %s. Added as %s", was < 0 ? "-" : was ? "on" : "off", was == 1 ? "off" : "on");
                        }
                }
                ImGui::EndChild();
                list_grip("tsfq", tq0.x, tq0.y + tq_h, tq_w, tq_h);
            }
            if (hits.empty()) ImGui::TextDisabled("%s", "No flag like that");
        }
    }
    // 13.12.2026 (S124, MODES_SPEC 3, S2): working in a game mode - this state as the mode's start (start.json): its NEW GAME
    // begins with the bag, the weapons and the flags set here (the ones off: NEW GAME's own), in the start's room and place (a
    // room's right click: The mode starts here), or with no start yet in the room open, entered through a door that leads into
    // it (S126: the place and the door's scene always - mode_start_from_state)
    if (mode_on()) {
        ImGui::Separator();
        const std::string sn = mode_start_note();
        ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.35f, 1), "Mode %s - start: %s", mode_.title.c_str(), sn.empty() ? "the game's NEW GAME" : sn.c_str());
        const DiscFile* open = sel_.f && sel_.f->cat == "rooms" ? sel_.f : nullptr;
        std::string tip;
        const bool can = mode_start_from_state(open, tip, false);   // (S126) what a click would do, or why not
        ImGui::BeginDisabled(!can);
        if (ImGui::Button("Write into the mode's start")) {
            std::string msg;
            mode_start_from_state(open, msg, true);
            status_ = msg;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tip.c_str());
        ImGui::SameLine();
        ImGui::BeginDisabled(job_ != nullptr);
        if (ImGui::Button("New game of the mode")) mode_new_game();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", "Saves and builds first, then the game starts the mode's NEW GAME: its start, its settings");
    }
    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", "Only the copy the test starts from gets this (studio_test.dcss next to the quicksave): your quicksaves stay as they are.");
    ImGui::PopStyleColor();
    if ((ts_.bag_on || ts_.weap_on || !ts_.flags.empty()) && ImGui::SmallButton("As in the quicksave: all")) {   // (S40) New light stays
        ts_clear_qs();
        store = true;
    }
    if (store) ts_store();
    ImGui::End();
}

// --tstate-probe <dir> (09.11.2026, S26; 11.11.2026, S37n: with --game of a temporary game folder - its DinoCrisisME.exe and
// run_dev.bat, quicksaves in data\quicksaves, data and the folder itself - and --base, --mods temporary too): the game's
// quicksaves, the newest of any stage and a picked one, the state kept in the settings, the copy the test starts from (next to
// the quicksave: the bag, the ammo count, the weapons, 2 flags, nothing else changed), the copy with no state = the quicksave,
// what Test in game would start (the .exe, the .bat) in a room of stage 1 and one of stage 5 from a quicksave of stage 6, the
// button's way (test_ask, then the frame's door), no game and no mods folder said with Game and folders open. 12.11.2026 (S40):
// New light - off: neither key given; on: kept in the settings, said with the state, DC_LIGHTS_JSON=1 and DC_ROOM_RELIGHT=1 to
// the .exe and the .bat, no byte of the copy changed; As in the quicksave: all keeps it. Nothing is started: a check writes down
// what would be (test_dry_)
void App::ts_probe() {
    if (ts_probe_step_ >= 100) return;
    if (ts_probe_wait_ > 0) {
        ts_probe_wait_--;
        return;
    }
    const fs::path dir = u8path(ts_probe_);
    auto log = [&](const std::string& s) { ts_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "OK   " : "FAIL ") + what);
        if (!ok) ts_probe_fail_++;
    };
    auto finish = [&] {
        log(strfmt("%s: %d FAIL", ts_probe_fail_ ? "RESULT FAIL" : "RESULT OK", ts_probe_fail_));
        write_text(dir / "tstate_probe.txt", ts_log_);
        ts_probe_step_ = 100;
    };
    // what test_launch wrote down: "key: value" lines, "env: K=V" as K
    auto read_dry = [](const fs::path& p) {
        std::map<std::string, std::string> kv;
        std::ifstream in(p, std::ios::binary);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t c = line.find(": ");
            if (c == std::string::npos) continue;
            std::string k = line.substr(0, c), v = line.substr(c + 2);
            if (k == "env") {
                const size_t e = v.find('=');
                if (e == std::string::npos) continue;
                k = v.substr(0, e);
                v = v.substr(e + 1);
            }
            kv[k] = v;
        }
        return kv;
    };
    auto val = [](const std::map<std::string, std::string>& kv, const char* k) {
        auto it = kv.find(k);
        return it == kv.end() ? std::string("(none)") : it->second;
    };
    // what Test in game would start in this room through a door into it (test_run -> test_launch), written down
    auto dry = [&](const DiscFile* f, const char* name) {
        const fs::path out = dir / name;
        std::error_code e2;
        fs::remove(out, e2);
        test_dry_ = path_u8(out);
        status_.clear();
        TestReq r;
        r.f = f;
        test_run(r);
        test_dry_.clear();
        const auto kv = read_dry(out);
        log(strfmt("  %s: %s", name, status_.c_str()));
        for (auto& x : kv) log("    " + x.first + " = " + x.second);
        return kv;
    };
    std::error_code ec;
    const fs::path game = test_game().empty() ? fs::path() : fs::absolute(test_game(), ec);
    const fs::path gdir = game.parent_path();
    const DiscFile* room = disc_.find("ST10D.DAT");
    const DiscFile* room5 = disc_.find("ST50C.DAT");
    switch (ts_probe_step_) {
    case 0: {   // the game's quicksaves, of any stage
        if (!lib_.ready.load() || !fdict_ready_.load() || !door_in_ready_.load()) {
            if (frame_no > 4000) {
                check(false, "the catalog, the flags and the doors read within 4000 frames");
                finish();
            }
            return;
        }
        check(game_arg_, "--game given: a game folder of the probe's own (it writes copies there)");
        check(room != nullptr && room5 != nullptr, "ST10D and ST50C on the disc");
        if (!game_arg_ || !room || !room5) {
            finish();
            return;
        }
        ts_probe_game_ = set_.game;
        room_open(room);
        ts_ = TestState();
        ts_loaded_ = true;
        ts_scan(true);
        log("the game " + path_u8(game) + "; its quicksaves, the newest first:");
        int nq = 0, nd = 0, nr = 0;
        for (const TsSave& s : ts_saves_) {
            log(strfmt("  %s  %s  stage %d  %s", s.rel.c_str(), room_of(s.stage, s.room).c_str(), s.stage, when(s.t).c_str()));
            if (s.rel.rfind("data/quicksaves/", 0) == 0) nq++;
            else if (s.rel.rfind("data/", 0) == 0) nd++;
            else if (s.rel.find('/') == std::string::npos) nr++;
        }
        check(ts_saves_of_ == gdir, "read in the game's folder (" + path_u8(ts_saves_of_) + "), not by the mods folder");
        check(nq == 3 && nd == 1 && nr == 1, strfmt("3 in data\\quicksaves, 1 in data, 1 in the game's folder (%d, %d, %d)", nq, nd, nr));
        bool chosen = true;
        const TsSave* s = test_save(&chosen);
        check(s && s == &ts_saves_[0] && !chosen && upper(s->rel) == "DATA/QUICKSAVE10.DCSS",
              strfmt("none picked: the newest of all (%s, stage %d)", s ? s->rel.c_str() : "-", s ? s->stage : -1));
        const std::string n1 = test_from_note(room), n5 = test_from_note(room5);
        log("  ST10D: " + n1);
        log("  ST50C: " + n5);
        check(n1 == n5 && n1.find("quicksave10") != std::string::npos && n1.find("No ") == std::string::npos,
              "a room of stage 1 and one of stage 5: the same start, the newest quicksave (stage 6), no stage asked");
        check(test_game_why().empty(), "the game is there, the mods folder chosen: nothing asked");
        ts_probe_step_ = 1;
        ts_probe_wait_ = 3;
        break;
    }
    case 1: {   // an older one picked (of stage 1), the state set
        ts_scan(true);
        const TsSave* pick = nullptr;
        for (const TsSave& x : ts_saves_)
            if (upper(x.rel) == "DATA/QUICKSAVES/QUICKSAVE3.DCSS") pick = &x;
        check(pick != nullptr, "quicksave3 in data\\quicksaves");
        if (!pick) {
            finish();
            return;
        }
        ts_.save = pick->rel;
        bool chosen = false;
        const TsSave* s = test_save(&chosen);
        check(s == pick && chosen, "picked: the test starts from it (" + ts_save_label(*pick) + ")");
        ts_probe_src_ = pick->path;
        const uint8_t* r = ts_ram(pick->path);
        check(r != nullptr, "its RAM read");
        if (!r) {
            finish();
            return;
        }
        log(strfmt("  in it: bag of %d cells, weapons %04X, in her hands %04X", bag_cap(r), weapons(r), hand_bit(r)));
        ts_.bag_on = true;
        ts_.bag = {{0x16, 20}, {0x1D, 2}, {0x1F, 1}, {0x10, 99}, {0x1B, 1}};
        ts_.weap_on = true;
        ts_.weap = (1 << 2) | (1 << 7);
        ts_probe_hand_ = hand_bit(r);
        int k0 = -1, k1 = -1;   // bank 0: a flag of the scripts off in the save - set; one on - cleared
        for (auto& kv : fdict_) {
            if (kv.first / 1000 != 0) continue;
            const int v = flag_get(r, kv.first);
            if (v == 0 && k0 < 0) k0 = kv.first;
            if (v == 1 && k1 < 0) k1 = kv.first;
        }
        check(k0 >= 0 && k1 >= 0, strfmt("bank 0: a flag off (%d) and one on (%d) in the quicksave", k0, k1));
        if (k0 >= 0) ts_.flags[k0] = 1;
        if (k1 >= 0) ts_.flags[k1] = 0;
        ts_probe_keys_[0] = k0;
        ts_probe_keys_[1] = k1;
        log("  state: " + ts_summary() + "; set " + flag_title(k0) + ", cleared " + flag_title(k1));
        ts_store();   // a --shot run: settings.json is not written
        const TestState was = ts_;
        ts_loaded_ = false;
        ts_load();
        check(ts_.save == was.save && ts_.bag == was.bag && ts_.bag_on && ts_.weap_on && ts_.weap == was.weap && ts_.flags == was.flags,
              "kept in the settings (ui.test) and read back the same");
        log("  ui.test: " + set_.ui["test"].dump());
        show_tstate_ = true;
        ts_probe_step_ = 2;
        ts_probe_wait_ = 8;
        break;
    }
    case 2: {   // the copy (the game is not started)
        snap_path = path_u8(dir / "1_window.png");
        Bytes a0;
        read_file(ts_probe_src_, a0);
        fs::path copy;
        std::string err;
        const bool ok = test_prepare(room, copy, err);
        check(ok, "the copy made" + (err.empty() ? std::string() : ": " + err));
        check(copy == ts_probe_src_.parent_path() / "studio_test.dcss", "next to the quicksave: " + path_u8(copy));
        Bytes a, b;
        read_file(ts_probe_src_, a);
        read_file(copy, b);
        check(!a.empty() && a == a0, "the quicksave itself unchanged");
        check(a.size() == b.size() && a.size() >= kRamAt + kRamN, strfmt("the same size (%zu, %zu)", a.size(), b.size()));
        if (a.size() != b.size() || a.size() < kRamAt + kRamN) {
            finish();
            return;
        }
        const uint8_t* ra = a.data() + kRamAt;
        const uint8_t* rb = b.data() + kRamAt;
        const int cap = bag_cap(ra);
        auto allowed = [&](size_t off) {   // where the copy may differ
            if (off < kRamAt) return false;
            const uint32_t p = (uint32_t)(off - kRamAt);
            for (uint32_t at : {kInv, kInv - kSnap})
                if (p >= at && p < at + 4u * (uint32_t)cap) return true;
            if (p >= kPool && p < kPool + 22) return true;
            for (uint32_t at : {kWeap, kWeap - kSnap})
                if (p >= at && p < at + 2) return true;
            for (int k : ts_probe_keys_) {
                if (k < 0) continue;
                const uint32_t fb = flag_bits(ra, k / 1000, k % 1000) + ((k % 1000) >> 3);
                if (p == fb || (in_block(fb) && p == fb - kSnap)) return true;
            }
            return false;
        };
        int diff = 0, bad = 0;
        size_t first_bad = 0;
        for (size_t i = 0; i < a.size(); i++)
            if (a[i] != b[i]) {
                diff++;
                if (!allowed(i)) {
                    if (!bad) first_bad = i;
                    bad++;
                }
            }
        check(diff > 0 && bad == 0, strfmt("%d bytes differ, %d of them outside the bag, the ammo count, the weapons and the 2 flags%s", diff, bad,
                                           bad ? strfmt(" (the first at 0x%zX)", first_bad).c_str() : ""));
        const int want[5][2] = {{0x16, std::min(20, pk_max(ra, 0x16))}, {0x1D, std::min(2, pk_max(ra, 0x1D))}, {0x1F, 1},
                                {0x10, pk_max(ra, 0x10)}, {0x1B, 1}};
        bool bag_ok = cap >= 5;
        std::string got;
        for (int i = 0; i < cap; i++) {
            const uint8_t* e = rb + kInv + 4u * (uint32_t)i;
            got += strfmt(" %02X:%d:%d", e[0], e[1], e[2]);
            if (i < 5) bag_ok = bag_ok && e[0] == want[i][0] && e[1] == want[i][1] && e[2] == pk_flags(ra, want[i][0]) && e[3] == 0;
            else bag_ok = bag_ok && !e[0] && !e[1] && !e[2] && !e[3];
            bag_ok = bag_ok && !memcmp(e, rb + kInv - kSnap + 4u * (uint32_t)i, 4);
        }
        check(bag_ok, "the bag as set (99 SG to a stack of " + std::to_string(pk_max(ra, 0x10)) + "), the way in's copy the same:" + got);
        check(rb[kInv + 4 + 2] == 7 && rb[kInv + 8 + 2] == 29,
              strfmt("the stacks' flags from the game's table: 0x1D %d, 0x1F %d (the game's own bag holds them with 7, 29)", rb[kInv + 6], rb[kInv + 10]));
        bool pool_ok = true;
        std::string pool;
        for (int k = 0; k < 11; k++) {
            int sum = 0;
            for (auto& w : want)
                if (w[0] == 0x10 + k) sum += w[1];
            const int v = rb[kPool + 2u * k] | rb[kPool + 2u * k + 1] << 8;
            pool_ok = pool_ok && v == sum;
            if (v) pool += strfmt(" %02X:%d", 0x10 + k, v);
        }
        check(pool_ok, "the ammo the game counts = the bag's:" + pool);
        const int wa = weapons(ra), wb = weapons(rb), ws = weapons(rb, kWeap - kSnap);
        const int wexp = (wa & ~0x7FE) | (1 << 2) | (1 << 7) | ts_probe_hand_;
        check(wb == wexp && (ws & 0x7FE) == (wexp & 0x7FE),
              strfmt("the weapons %04X -> %04X (the one in her hands kept: %04X), the way in's copy %04X", wa, wb, ts_probe_hand_, ws));
        const int k0 = ts_probe_keys_[0], k1 = ts_probe_keys_[1];
        bool fl_ok = k0 >= 0 && k1 >= 0 && flag_get(ra, k0) == 0 && flag_get(ra, k1) == 1 && flag_get(rb, k0) == 1 && flag_get(rb, k1) == 0;
        for (int k : {k0, k1}) {
            if (k < 0) continue;
            const uint32_t fb = flag_bits(ra, k / 1000, k % 1000) + ((k % 1000) >> 3);
            if (in_block(fb)) fl_ok = fl_ok && rb[fb - kSnap] == rb[fb];
        }
        check(fl_ok, strfmt("the flags %d/%d set and %d/%d cleared, the way in's copy the same", k0 / 1000, k0 % 1000, k1 / 1000, k1 % 1000));
        Bytes sa, sb;
        const bool has = read_file(fs::path(ts_probe_src_.wstring() + L".story"), sa);
        const bool gs = read_file(fs::path(copy.wstring() + L".story"), sb);
        check(has ? gs && sa == sb : !gs, has ? "its .story went with it" : "no .story (the quicksave has none)");
        const std::string note = test_from_note(room);
        log("  tooltip: " + note);
        check(note.find("quicksave3") != std::string::npos && note.find("picked") != std::string::npos && note.find("State:") != std::string::npos,
              "the button's tooltip names the picked quicksave and the state");
        ts_probe_step_ = 3;
        ts_probe_wait_ = 3;
        break;
    }
    case 3: {   // no state: the copy = the newest, byte for byte, next to it; what the test would start
        ts_ = TestState();
        ts_store();
        fs::path copy;
        std::string err;
        check(test_prepare(room, copy, err), "the copy with no state" + (err.empty() ? std::string() : ": " + err));
        const TsSave* s = test_save();
        Bytes a, b;
        check(s && read_file(s->path, a) && read_file(copy, b) && a == b, strfmt("= %s byte for byte", s ? s->rel.c_str() : "-"));
        const fs::path copy10 = gdir / "data" / "studio_test.dcss";
        check(copy == copy10, "next to it: " + path_u8(copy));
        const std::string note = test_from_note(room);
        check(note.find("State:") == std::string::npos && note.find("picked") == std::string::npos, "the tooltip: no state, no pick (" + note + ")");
        check(!set_.ui.contains("test"), "nothing of it left in the settings");
        ts_.bag_on = true;   // a bag on a file that is not a quicksave: refused, nothing written
        Bytes junk(64, 0);
        check(!ts_apply(junk).empty(), "not a quicksave: refused");
        ts_ = TestState();
        // what Test in game would start: a room of stage 1 and one of stage 5, both from the newest (stage 6)
        const std::string mods = path_u8(fs::absolute(mods_root(), ec));
        const auto ke = dry(room, "dry_exe.txt");
        check(val(ke, "app") == path_u8(game) && val(ke, "cmd") == "\"" + path_u8(game) + "\"" && val(ke, "cwd") == path_u8(gdir),
              "the .exe as it is, in its folder");
        check(val(ke, "DC_TEST_ROOM") == "ST10D" && val(ke, "DC_SS_FILE") == path_u8(copy10) && val(ke, "DC_BOOT_SCREENS") == "0" &&
                  ke.count("DC_TEST_AT") && ke.count("DC_TEST_SCENE"),
              "ST10D through a door, from the copy of quicksave10 (stage 6)");
        check(val(ke, "DC_MODS_DIR") == mods, "DC_MODS_DIR: the studio's mods folder (" + mods + ")");
        check(status_.find("(a check: not started)") != std::string::npos, "nothing started");
        const auto k5 = dry(room5, "dry_exe_50c.txt");
        check(val(k5, "DC_TEST_ROOM") == "ST50C" && val(k5, "DC_SS_FILE") == path_u8(copy10) && val(k5, "DC_MODS_DIR") == mods,
              "ST50C (stage 5) from the same quicksave");
        // the dev's way: a .bat through cmd.exe, in its folder, the same environment
        const fs::path bat = gdir / "run_dev.bat";
        set_.game = path_u8(bat);
        const auto kb = dry(room, "dry_bat.txt");
        const std::string app = upper(val(kb, "app"));
        check(app.size() > 8 && app.compare(app.size() - 8, 8, "\\CMD.EXE") == 0 &&
                  val(kb, "cmd").find("/d /s /c \"\"" + path_u8(bat) + "\"\"") != std::string::npos && val(kb, "cwd") == path_u8(gdir),
              "a .bat: cmd.exe /d /s /c, in its folder");
        check(val(kb, "DC_TEST_ROOM") == "ST10D" && val(kb, "DC_SS_FILE") == path_u8(copy10) && val(kb, "DC_MODS_DIR") == mods,
              "the .bat's game gets the same: the room, the copy, the mods folder");
        check(ke.count("DC_LIGHTS_JSON") + ke.count("DC_ROOM_RELIGHT") + kb.count("DC_LIGHTS_JSON") + kb.count("DC_ROOM_RELIGHT") == 0,
              "(S40) New light off: neither DC_LIGHTS_JSON nor DC_ROOM_RELIGHT given - the light the game is set to");
        set_.game = ts_probe_game_;
        ts_probe_step_ = 4;
        ts_probe_wait_ = 3;
        break;
    }
    case 4: {   // no game where it was chosen: the button says so, Game and folders opens, nothing saved or built
        show_tstate_ = false;
        show_folders_ = false;
        set_.game = path_u8(gdir / "missing.exe");
        status_.clear();
        TestReq r;
        r.f = room;
        test_ask(r);
        log("  " + status_);
        check(show_folders_ && status_.rfind("No game at ", 0) == 0 && !test_req_.f, "a game not there: said, Game and folders open, no test waits");
        check(test_from_note(room).rfind("No game at ", 0) == 0, "the button's tooltip says it too");
        ts_probe_step_ = 5;
        ts_probe_wait_ = 6;
        break;
    }
    case 5: {   // its picture (the windows are drawn after the probe)
        snap_path = path_u8(dir / "3_no_game.png");
        ts_probe_step_ = 6;
        ts_probe_wait_ = 3;
        break;
    }
    case 6: {   // no game chosen and no mods folder; then the game and no mods folder
        const std::string mods = set_.mods, base = set_.base;
        set_.game.clear();
        set_.mods.clear();
        set_.base.clear();
        show_folders_ = false;
        status_.clear();
        TestReq r;
        r.f = room;
        test_ask(r);
        log("  " + status_);
        check(test_game().empty() && show_folders_ && status_.rfind("No game for Test in game", 0) == 0 && !test_req_.f,
              "nothing chosen: said, Game and folders open");
        set_.game = ts_probe_game_;
        show_folders_ = false;
        status_.clear();
        test_ask(r);
        log("  " + status_);
        check(show_folders_ && status_.rfind("No mods folder", 0) == 0 && !test_req_.f, "the game and no mods folder: said (the game would not read the mod)");
        set_.mods = mods;
        set_.base = base;
        check(test_game_why().empty(), "all put back: nothing asked");
        ts_probe_step_ = 7;
        ts_probe_wait_ = 6;
        break;
    }
    case 7: {   // Game and folders with all of it chosen
        snap_path = path_u8(dir / "2_folders.png");
        bool chosen = true;
        const TsSave* s = test_save(&chosen);
        check(test_game_why().empty() && s && !chosen, "Game and folders: the game, its newest quicksave " + (s ? ts_save_label(*s) : std::string("-")));
        ts_probe_step_ = 8;
        ts_probe_wait_ = 3;
        break;
    }
    case 8: {   // the button's way: test_ask (nothing to save), then the frame takes it through the door to test_launch
        const fs::path out = dir / "dry_ask.txt";
        fs::remove(out, ec);
        test_dry_ = path_u8(out);
        status_.clear();
        TestReq r;
        r.f = room;
        test_ask(r);
        check(test_req_.f == room, "Test in game asked: the test waits for the frame (" + status_ + ")");
        ts_probe_step_ = 9;
        ts_probe_wait_ = 5;
        break;
    }
    case 9: {
        test_dry_.clear();
        const auto kv = read_dry(dir / "dry_ask.txt");
        log("  dry_ask.txt: " + status_);
        check(!test_req_.f && val(kv, "DC_TEST_ROOM") == "ST10D" && val(kv, "app") == path_u8(game),
              "then what it would start written down: ST10D, " + val(kv, "app"));
        ts_probe_step_ = 10;
        break;
    }
    case 10: {   // 12.11.2026 (S40): New light on - kept, said, both keys to the game, the copy unchanged by it
        ts_ = TestState();
        ts_.light = true;
        ts_store();   // a --shot run: settings.json is not written
        ts_loaded_ = false;
        ts_load();
        const std::string ui = set_.ui.contains("test") ? set_.ui["test"].dump() : std::string("-");
        check(ts_.light && ui == "{\"light\":true}", "New light kept in the settings and read back (ui.test: " + ui + ")");
        check(ts_summary() == "the new light", "said as the state: " + ts_summary());
        const std::string note = test_from_note(room);
        log("  tooltip: " + note);
        check(note.find("State: the new light") != std::string::npos, "the button's tooltip says it");
        fs::path copy;
        std::string err;
        check(test_prepare(room, copy, err), "the copy" + (err.empty() ? std::string() : ": " + err));
        const TsSave* s = test_save();
        Bytes a, b;
        check(s && read_file(s->path, a) && read_file(copy, b) && a == b, strfmt("the copy = %s byte for byte: the light is the game's, not the quicksave's",
                                                                                s ? s->rel.c_str() : "-"));
        const std::string mods = path_u8(fs::absolute(mods_root(), ec));
        const auto ke = dry(room, "dry_light_exe.txt");
        check(val(ke, "DC_LIGHTS_JSON") == "1" && val(ke, "DC_ROOM_RELIGHT") == "1", "the .exe: DC_LIGHTS_JSON=1, DC_ROOM_RELIGHT=1");
        check(val(ke, "app") == path_u8(game) && val(ke, "DC_TEST_ROOM") == "ST10D" && val(ke, "DC_SS_FILE") == path_u8(copy) &&
                  val(ke, "DC_BOOT_SCREENS") == "0" && val(ke, "DC_MODS_DIR") == mods && ke.count("DC_TEST_AT") && ke.count("DC_TEST_SCENE"),
              "the rest as before: the room, the copy, the mods folder, no boot screens");
        set_.game = path_u8(gdir / "run_dev.bat");
        const auto kb = dry(room, "dry_light_bat.txt");
        check(val(kb, "DC_LIGHTS_JSON") == "1" && val(kb, "DC_ROOM_RELIGHT") == "1" && val(kb, "DC_TEST_ROOM") == "ST10D",
              "the dev's .bat gets both too (it sets them to 0 only when they are not set)");
        set_.game = ts_probe_game_;
        show_tstate_ = true;
        ts_probe_step_ = 11;
        ts_probe_wait_ = 8;
        break;
    }
    case 11: {   // its picture: Test in game state with New light on (the arrow by Test in game lit)
        snap_path = path_u8(dir / "4_new_light.png");
        ts_probe_step_ = 12;
        ts_probe_wait_ = 3;
        break;
    }
    case 12: {   // As in the quicksave: all keeps it; then off - nothing of it left, neither key given
        ts_.bag_on = true;
        ts_.weap_on = true;
        ts_.flags[1] = 1;
        ts_clear_qs();
        check(ts_.light && !ts_.bag_on && !ts_.weap_on && ts_.flags.empty(), "As in the quicksave: all - the bag, the weapons, the flags back, New light stays");
        ts_.light = false;
        ts_store();
        check(!set_.ui.contains("test") && ts_summary().empty(), "off: nothing of it left in the settings, no state");
        const auto ko = dry(room, "dry_light_off.txt");
        check(!ko.count("DC_LIGHTS_JSON") && !ko.count("DC_ROOM_RELIGHT") && val(ko, "DC_TEST_ROOM") == "ST10D", "off: neither key given");
        show_tstate_ = false;
        ts_probe_step_ = 13;
        break;
    }
    default:
        finish();
        break;
    }
}

}  // namespace dc
