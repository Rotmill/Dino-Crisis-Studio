// ui_yours.cpp - the rooms the player baked (10.11.2026, S37c; the player: "a mark of the rooms I fixed and baked", the lights
// too; the main session: "by this key the studio can show which rooms the player has gone through"). RoomBake (bake_dir()) has
// a file a room for the room (display), its lights and its collision; the studio writes them with made_by "DinoCrisisME Studio"
// (the header's Save, Bake lights, Bake of the collision), the game's own tools with theirs ("DinoCrisisME auto-bake",
// "DinoCrisisME auto-types") - those are not the player's. The folders are looked at a second apart (only a file whose time or
// size changed is read again); a bake of the studio's own is read at once. The tree's tags after a room's name (baked, lights,
// collision: a click opens the room; the tree's filter finds them by these words), the Room map's plates (ui_map.cpp).
// 10.12.2026 (S118): a public studio (no RoomBake: bakes_in_mod) writes Save in Edit Mesh into the mod - the package worked in has
// its edits of a room in rooms\STxxx\edit_mesh.json (over the game's room, the base): those are its rooms baked (display);
// where[] says which file it is. His studio's are RoomBake's (the mod's own data): only those, as before.
// Check: --yours-probe.
#include <imgui.h>

#include <algorithm>

#include "editmesh.h"
#include "ui.h"

namespace dc {

namespace {
const char* const kYourDirs[3] = {"display", "lights", "collision"};
const char* const kYourWords[3] = {"baked", "lights", "collision"};

std::string yx_str(const json& o, const char* k) {
    return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
}

bool yx_read(const fs::path& p, json& j) {
    Bytes b;
    if (!read_file(p, b)) return false;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (...) {
        return false;
    }
    return true;
}
}  // namespace

void App::yours_scan() {
    const double now = ImGui::GetTime();
    if (!yours_dirty_ && yours_t_ >= 0 && now - yours_t_ < 1.0) return;
    yours_dirty_ = false;
    yours_t_ = now;
    const bool pub = bakes_in_mod();   // (S118) a public studio: the package's edits of the rooms; his: RoomBake's
    const fs::path bd = pub ? fs::path() : bake_dir(), rd = pub ? mod_rooms_dir() : fs::path();
    static std::string pack_key;   // (S118) the package's rooms read (a public studio)
    const std::string key = path_u8(bd);
    if (key != yours_dir_ || path_u8(rd) != pack_key) {
        yours_dir_ = key;
        pack_key = path_u8(rd);
        yours_files_.clear();
    }
    yours_.clear();
    for (int& c : yours_n_) c = 0;
    yours_rooms_ = 0;
    if (bd.empty() && rd.empty()) return;
    std::set<std::string> seen;
    auto take = [&](const fs::directory_entry& e, const fs::path& p, const std::string& stem, int k) {
        std::error_code e2;
        const std::string fk = path_u8(p);
        seen.insert(fk);
        const fs::file_time_type t = e.last_write_time(e2);
        const uintmax_t size = e.file_size(e2);
        YourFile& yf = yours_files_[fk];
        if (yf.kind == 0 || yf.t != t || yf.size != size) {
            yf.t = t;
            yf.size = size;
            yf.made.clear();
            json j;
            if (!yx_read(p, j) || !j.is_object()) yf.kind = 4;
            else {
                const std::string by = yx_str(j, "made_by");
                yf.kind = by == "DinoCrisisME Studio" ? 1 : by.rfind("DinoCrisisME auto", 0) == 0 ? 2 : 3;
                yf.made = yx_str(j, "made");
            }
        }
        YourBake& b = yours_[stem];
        b.kind[k] = yf.kind;
        b.made[k] = yf.made;
        b.where[k] = bake_where(p);
    };
    // his studio: RoomBake's display, lights, collision
    for (int k = 0; k < 3 && !bd.empty(); k++) {
        std::error_code ec;
        const fs::path d = bd / kYourDirs[k];
        if (!fs::is_directory(d, ec)) continue;
        for (fs::directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) {
            const fs::directory_entry& e = *it;
            std::error_code e2;
            if (!e.is_regular_file(e2)) continue;
            const std::string name = upper(path_u8(e.path().filename()));
            if (name.size() < 8 || name.compare(0, 2, "ST") != 0 || name.compare(name.size() - 5, 5, ".JSON") != 0) continue;
            take(e, e.path(), name.substr(0, name.size() - 5), k);
        }
    }
    // (S118) a public studio: the package's rooms\STxxx\edit_mesh.json - the room's display
    if (!rd.empty()) {
        std::error_code ec;
        for (fs::directory_iterator it(rd, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (!it->is_directory(e2)) continue;
            const std::string name = upper(path_u8(it->path().filename()));
            if (name.size() < 3 || name.compare(0, 2, "ST") != 0) continue;
            const fs::path f = it->path() / kEditMeshFile;
            const fs::directory_entry e(f, e2);
            if (e2 || !e.is_regular_file(e2)) continue;
            take(e, f, name, 0);
        }
    }
    for (auto it = yours_files_.begin(); it != yours_files_.end();)   // the files gone
        if (seen.count(it->first)) ++it;
        else it = yours_files_.erase(it);
    for (const auto& kv : yours_) {
        for (int k = 0; k < 3; k++) yours_n_[k] += kv.second.kind[k] == 1;
        yours_rooms_ += kv.second.any();
    }
}

const App::YourBake* App::yours_of(const std::string& stem) {
    yours_scan();
    const auto it = yours_.find(upper(stem));
    return it == yours_.end() ? nullptr : &it->second;
}

std::string App::yours_words(const std::string& stem) {
    const YourBake* b = yours_of(stem);
    if (!b || !b->any()) return std::string();
    std::string w = "yours";
    for (int k = 0; k < 3; k++)
        if (b->kind[k] == 1) w += std::string(" ") + kYourWords[k];
    return w;
}

std::string App::yours_tip(const std::string& stem) {
    const YourBake* p = yours_of(stem);
    if (!p) return std::string();
    const YourBake b = *p;
    static const char* const what[3] = {"The room", "Its lights", "Its collision"};
    std::string s;
    for (int k = 0; k < 3; k++) {
        if (b.kind[k] != 1) continue;
        if (!s.empty()) s += "\n";
        s += std::string(what[k]) + " baked by you" + (b.made[k].empty() ? std::string() : ", " + b.made[k]);
        s += b.where[k].empty() ? strfmt(" (RoomBake\\%s\\%s.json)", kYourDirs[k], upper(stem).c_str()) : " (" + b.where[k] + ")";
    }
    return s;
}

bool App::yours_tags(const std::string& stem) {
    const YourBake* p = yours_of(stem);
    if (!p || !p->any()) return false;
    const YourBake b = *p;
    static const ImVec4 col[3] = {ImVec4(0.45f, 0.88f, 0.55f, 1), ImVec4(1.0f, 0.82f, 0.35f, 1), ImVec4(0.55f, 0.78f, 1.0f, 1)};
    bool clicked = false, hovered = false;
    for (int k = 0; k < 3; k++) {
        if (b.kind[k] != 1) continue;
        ImGui::SameLine();
        ImGui::TextColored(col[k], "%s", kYourWords[k]);
        clicked = clicked || ImGui::IsItemClicked(ImGuiMouseButton_Left);
        hovered = hovered || ImGui::IsItemHovered();
    }
    yours_tags_drawn_++;
    if (hovered) {
        const std::string tip = yours_tip(stem) + "\nClick: show the room with its textures";
        ImGui::SetTooltip("%s", tip.c_str());
    }
    return clicked;
}

// ---------------------------------------------------------------- checks
// --yours-probe <dir>: a RoomBake of the probe's own (<dir>\RoomBake, bake_dir() from the start): the player's, the game's
// and broken files written; the marks read; a change made outside the studio seen within 2 s, a file gone; the Room map (the
// block of ST10D: its plates marked) and the tree under the filter "baked", then "lights"; yours_probe.txt, yours_map.png,
// yours_tree.png, yours_tree_lights.png in <dir>
void App::yours_probe() {
    const fs::path dir = u8path(yours_probe_), rb = dir / "RoomBake";
    auto log = [&](const std::string& s) { yours_log_ += s + "\n"; };
    auto check = [&](bool ok, const std::string& what) {
        log(std::string(ok ? "ok   " : "FAIL ") + what);
        if (!ok) yours_fail_++;
    };
    auto put = [&](const char* sub, const char* name, const std::string& text) {
        std::error_code ec;
        fs::create_directories(rb / sub, ec);
        write_text(rb / sub / name, text);
    };
    auto finish = [&] {
        log(strfmt("\n%s: %d FAIL", yours_fail_ ? "BAD" : "OK", yours_fail_));
        write_text(dir / "yours_probe.txt", yours_log_);
        yours_probe_n_ = -1000;
    };
    auto kinds = [&](const std::string& st) {
        const YourBake* b = yours_of(st);
        return b ? strfmt("%d %d %d", b->kind[0], b->kind[1], b->kind[2]) : std::string("none");
    };
    auto mine = [&](const std::string& st) {
        const YourBake* b = yours_of(st);
        return b && b->any();
    };
    const double now = ImGui::GetTime();
    int& n = yours_probe_n_;
    switch (n) {
    case 0: {
        if (!lib_.ready.load()) return;   // the tree as the player has it
        std::error_code ec;
        fs::remove_all(rb, ec);   // the probe's own folder (bake_over_) - what an earlier run left
        log("yours probe (S37c): RoomBake " + path_u8(bake_dir()));
        check(!bake_over_.empty() && bake_dir() == rb, "the probe's own RoomBake (never the real one)");
        if (bake_dir() != rb) {
            finish();
            return;
        }
        put("display", "ST10D.json", R"({"version": 1, "room": "10D", "made_by": "DinoCrisisME Studio", "made": "2026-11-10 03:00:00"})");
        put("display", "ST112.json", R"({"version": 1, "room": "112", "made_by": "DinoCrisisME Studio", "made": "2026-11-09 18:02:33"})");
        put("display", "ST10C.json", R"({"version": 1, "room": "10C", "made_by": "DinoCrisisME auto-bake", "made": "2026-11-08 02:55:57"})");
        put("display", "ST10F.json", "{ not json");
        put("display", "notes.txt", "not a room");
        put("lights", "ST10D.json", R"({"format": "dc-lights-1", "room": "10D", "made_by": "DinoCrisisME auto-types", "made": "2026-11-10 01:00:00", "lights": []})");
        put("lights", "ST10E.json", R"({"format": "dc-lights-1", "room": "10E", "made_by": "DinoCrisisME Studio", "made": "2026-11-10 03:01:00", "lights": []})");
        put("lights", "ST10A.json", R"({"format": "dc-lights-1", "room": "10A", "lights": []})");
        put("collision", "ST10B.json", R"({"version": 1, "room": "10B", "made_by": "DinoCrisisME Studio", "made": "2026-11-10 03:02:00", "floors": [], "walls": []})");
        yours_dirty_ = true;   // as after a bake of the studio's own
        n = 1;
        return;
    }
    case 1: {
        check(kinds("ST10D") == "1 2 0", "ST10D: the room baked by you, its lights the game's auto-types (" + kinds("ST10D") + ")");
        check(kinds("ST112") == "1 0 0", "ST112: the room baked by you (" + kinds("ST112") + ")");
        check(kinds("ST10C") == "2 0 0" && !mine("ST10C"), "ST10C: the game's auto-bake - not yours (" + kinds("ST10C") + ")");
        check(kinds("ST10F") == "4 0 0" && !mine("ST10F"), "ST10F: a bake not readable - no mark (" + kinds("ST10F") + ")");
        check(kinds("ST10E") == "0 1 0", "ST10E: its lights baked by you (" + kinds("ST10E") + ")");
        check(kinds("ST10A") == "0 3 0" && !mine("ST10A"), "ST10A: lights with no made_by - another tool's, no mark (" + kinds("ST10A") + ")");
        check(kinds("ST10B") == "0 0 1", "ST10B: its collision baked by you (" + kinds("ST10B") + ")");
        check(kinds("ST100") == "none", "ST100: nothing in RoomBake (" + kinds("ST100") + ")");
        check(yours_n_[0] == 2 && yours_n_[1] == 1 && yours_n_[2] == 1 && yours_rooms_ == 4,
              strfmt("counted: rooms %d, lights %d, collision %d; rooms of yours %d (2, 1, 1; 4)", yours_n_[0], yours_n_[1], yours_n_[2], yours_rooms_));
        check(yours_words("ST10D") == "yours baked" && yours_words("ST10C").empty() && yours_words("ST10B") == "yours collision",
              "the filter's words: ST10D \"" + yours_words("ST10D") + "\", ST10C \"" + yours_words("ST10C") + "\", ST10B \"" + yours_words("ST10B") + "\"");
        const std::string tip = yours_tip("ST10D");
        check(tip.find("The room baked by you, 2026-11-10 03:00:00") != std::string::npos && tip.find("lights") == std::string::npos,
              "the tooltip of ST10D: \"" + tip + "\"");
        // made outside the studio (another studio, the game's tools): seen within 2 s
        put("lights", "ST10D.json", R"({"format": "dc-lights-1", "room": "10D", "made_by": "DinoCrisisME Studio", "made": "2026-11-10 03:03:00", "lights": []})");
        std::error_code ec;
        fs::remove(rb / "display" / "ST112.json", ec);
        yours_probe_t_ = now;
        n = 2;
        return;
    }
    case 2: {
        const bool seen = kinds("ST10D") == "1 1 0" && kinds("ST112") == "none";
        if (!seen && now - yours_probe_t_ < 3.0) return;
        check(seen && now - yours_probe_t_ <= 2.0, strfmt("changed outside the studio, seen in %.1f s: ST10D %s (its lights yours now), ST112 %s (gone)",
                                                          now - yours_probe_t_, kinds("ST10D").c_str(), kinds("ST112").c_str()));
        check(yours_n_[0] == 1 && yours_n_[1] == 2 && yours_n_[2] == 1 && yours_rooms_ == 3,
              strfmt("counted again: rooms %d, lights %d, collision %d; rooms of yours %d (1, 2, 1; 3)", yours_n_[0], yours_n_[1], yours_n_[2], yours_rooms_));
        pick_folder(kPageMap);   // the Room map, 2D
        map_3d_ = false;
        map_want_ = true;
        yours_probe_t_ = now;
        n = 3;
        return;
    }
    case 3: {   // the map read and put; the block of ST10D in the page
        if (!(map_have_ && !map_busy_.load() && map_layout_gen_ >= 0 && map_canvas_[2] > 60)) {
            if (now - yours_probe_t_ > 120) {
                check(false, "the Room map within 120 s");
                finish();
            }
            return;
        }
        int bi = -1;
        for (const MapRoom& r : map_rooms_)
            if (r.stem == "ST10D") bi = r.block;
        check(bi >= 0 && bi < (int)map_blocks_.size(), "ST10D on the map: block " + (bi >= 0 && bi < (int)map_blocks_.size() ? map_blocks_[bi].name : std::string("?")));
        if (bi >= 0 && bi < (int)map_blocks_.size()) {
            const MapBlock& b = map_blocks_[bi];
            map_fit(b.box[0], b.box[1] - 8000, b.box[2], b.box[3], map_canvas_[2], map_canvas_[3]);
        }
        yours_probe_t_ = now;
        n = 4;
        return;
    }
    case 4: {
        if (now - yours_probe_t_ < 0.6) return;   // drawn some frames
        std::string drawn;
        for (const std::string& s : yours_map_drawn_) drawn += " " + s;
        check(yours_map_drawn_.count("ST10D") && yours_map_drawn_.count("ST10E") && yours_map_drawn_.count("ST10B") && !yours_map_drawn_.count("ST10C") &&
                  !yours_map_drawn_.count("ST10A") && !yours_map_drawn_.count("ST10F"),
              "the map marks the rooms of yours in the page:" + drawn + " (not ST10C, ST10A, ST10F)");
        snap_path = path_u8(dir / "yours_map.png");
        yours_probe_t_ = now;
        n = 5;
        return;
    }
    case 5:
        if (!snap_path.empty() || now - yours_probe_t_ < 0.3) return;
        start_filter_ = "baked";
        yours_probe_t_ = now;
        n = 6;
        return;
    case 6:
        if (now - yours_probe_t_ < 0.6) return;
        check(yours_tags_drawn_ == 1, strfmt("the tree, filter \"baked\": %d room with tags (ST10D)", yours_tags_drawn_));
        snap_path = path_u8(dir / "yours_tree.png");
        yours_probe_t_ = now;
        n = 7;
        return;
    case 7:
        if (!snap_path.empty() || now - yours_probe_t_ < 0.3) return;
        start_filter_ = "lights";
        yours_probe_t_ = now;
        n = 8;
        return;
    case 8:
        if (now - yours_probe_t_ < 0.6) return;
        check(yours_tags_drawn_ == 2, strfmt("the tree, filter \"lights\": %d rooms with tags (ST10D, ST10E)", yours_tags_drawn_));
        snap_path = path_u8(dir / "yours_tree_lights.png");
        yours_probe_t_ = now;
        n = 9;
        return;
    case 9:
        if (!snap_path.empty() || now - yours_probe_t_ < 0.3) return;
        finish();
        return;
    default:
        return;
    }
}

}  // namespace dc
