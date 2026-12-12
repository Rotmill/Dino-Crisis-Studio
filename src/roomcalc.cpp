// The game's calculation of a room without a screen (roomcalc.h; plan room_display 4.6).
#include "roomcalc.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

#include "gltf.h"

namespace dc {

const char* const kCalcWhy[kCalcWhyN] = {"extra_in_4_3_picture", "mod_mesh",         "uvn_wide",        "vz_skip",         "vs_skip",
                                         "rv_skip",              "jamb89",           "orig_rule_depth", "orig_rule_view",  "orig_rule_screen",
                                         "orig_rule_size",       "zf_hide",          "near_clip",       "extra_inside_4_3", "back_pair",
                                         "back_face",            "mesh_twin_hidden", "bake_hide",       "bake_model"};
const char* const kCalcDecWhy[kCalcDecWhyN] = {"uvn_wide", "vz_skip", "vs_skip", "rv_skip", "mesh_twin_hidden"};
const char* const kCalcDecRule[kCalcDecWhyN] = {"calc:uvn_wide", "calc:vz_skip", "calc:vs_skip", "calc:rv_skip", "DC_MESH_TWIN_HIDE"};

int calc_why_index(const std::string& w) {
    for (int i = 0; i < kCalcWhyN; i++)
        if (w == kCalcWhy[i]) return i;
    return -1;
}

int calc_why_kind(int w) {
    if (w < 0 || w >= kCalcWhyN) return 0;
    const std::string n = kCalcWhy[w];
    if (n == "back_face" || n == "near_clip" || n == "extra_in_4_3_picture") return 1;
    if (n == "mod_mesh") return 2;
    if (n == "bake_hide") return 3;
    if (n == "bake_model") return 4;
    return 0;
}

const char* calc_why_plain(int w) {
    static const char* const plain[kCalcWhyN] = {
        "out of the 4:3 picture",       "a mod's mesh (not calculated)", "a stretched texture",       "another version of the place",
        "another set of versions",      "another version (rv)",          "a door jamb (room 89)",     "Original: the depth rule",
        "Original: the view rule",      "Original: the screen rule",     "Original: the size rule",   "Z-fight: the hidden one",
        "nearer than the console draws", "Original: extra inside 4:3",   "the back of a pair",        "its back to the camera",
        "a hidden twin mesh",            "hidden by the bake",           "drawn by the room model"};
    return w >= 0 && w < kCalcWhyN ? plain[w] : "?";
}

uint32_t CalcPoly::why_mask() const {
    uint32_t m = 0;
    for (int i = 0; i < kCalcWhyN; i++)
        if (drop[i]) m |= 1u << i;
    return m;
}

const CalcPoly* CalcAnswer::find(const PolyKey& k) const {
    const auto it = by.find(k);
    return it == by.end() ? nullptr : &polys[it->second];
}

namespace {

std::string jstr(const json& o, const char* k) {
    return o.is_object() && o.contains(k) && o[k].is_string() ? o[k].get<std::string>() : std::string();
}
int jint(const json& o, const char* k, int d) {
    return o.is_object() && o.contains(k) && o[k].is_number() ? o[k].get<int>() : d;
}
float jfl(const json& o, const char* k, float d) {
    return o.is_object() && o.contains(k) && o[k].is_number() ? o[k].get<float>() : d;
}

std::wstring wide(const std::string& s) { return u8path(s).wstring(); }

}  // namespace

bool calc_read_answer(const fs::path& p, CalcAnswer& a) {
    a = CalcAnswer();
    Bytes b;
    if (!read_file(p, b)) { a.err = "no answer file"; return false; }
    json j;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (const std::exception& e) {
        a.err = std::string("the answer does not read: ") + e.what();
        return false;
    }
    if (!j.is_object() || jint(j, "version", 0) < 1) { a.err = "not an answer of the game"; return false; }
    a.exit = jint(j, "exit", -1);
    a.room = jint(j, "room", -1);
    a.mode = jstr(j, "mode");
    a.frames = jint(j, "frames", 0);
    a.stable = j.contains("stable") && j["stable"].is_boolean() && j["stable"].get<bool>();
    a.stable_from = jint(j, "stable_from", -1);
    if (j.contains("camera") && j["camera"].is_object()) {
        const json& c = j["camera"];
        a.record = jint(c, "record", -1);
        a.shot = jint(c, "shot", -1);
        hex_parse(jstr(c, "addr"), a.cam_addr);
        a.h = jfl(c, "h", 0);
        a.ofx = jfl(c, "ofx", 0);
        a.ofy = jfl(c, "ofy", 0);
        a.wsx = jfl(c, "wsx", 1);
        if (c.contains("draw_offset") && c["draw_offset"].is_array() && c["draw_offset"].size() == 2) {
            a.draw_offset[0] = c["draw_offset"][0].get<int>();
            a.draw_offset[1] = c["draw_offset"][1].get<int>();
        }
    }
    if (j.contains("counts") && j["counts"].is_object()) {
        const json& c = j["counts"];
        a.polys_n = jint(c, "polys", 0);
        a.drawn_polys = jint(c, "drawn_polys", 0);
        a.drawn_tris = jint(c, "drawn_tris", 0);
        a.console_set = jint(c, "console_set", 0);
    }
    std::set<PolyKey> model;   // 08.11.2026 (M4): the polygons the room model put out - their walk's copy is not a drop
    if (j.contains("polys") && j["polys"].is_array()) {
        a.polys.reserve(j["polys"].size());
        for (const json& q : j["polys"]) {
            CalcPoly p;
            uint32_t gp = 0;
            if (!hex_parse(jstr(q, "gp"), gp)) continue;
            const std::string t = jstr(q, "t");
            p.k = PolyKey{gp, t == "t" ? 't' : 'q', jint(q, "i", -1)};
            if (p.k.i < 0) continue;
            hex_parse(jstr(q, "rec"), p.rec);
            p.part = jint(q, "k", -1);
            p.ock = jint(q, "ock", -1);
            p.nv = (uint8_t)jint(q, "nv", 0);
            p.drawn = (uint8_t)std::clamp(jint(q, "drawn", 0), 0, 255);
            p.con = (uint8_t)jint(q, "con", 0);
            p.ext = (uint8_t)jint(q, "ext", 0);
            p.semi = (uint8_t)jint(q, "semi", 0);
            p.back = (uint8_t)jint(q, "back", 0);
            p.src = jstr(q, "src");
            if (p.src == "model") model.insert(p.k);
            p.w = jfl(q, "w", 0);
            if (q.contains("box") && q["box"].is_array() && q["box"].size() == 4)
                for (int i = 0; i < 4; i++) p.box[i] = q["box"][i].get<float>();
            if (q.contains("drop") && q["drop"].is_object())
                for (auto& kv : q["drop"].items()) {
                    const int w = calc_why_index(kv.key());
                    if (w >= 0 && kv.value().is_number()) p.drop[w] = (uint8_t)std::min(255, kv.value().get<int>());
                }
            {   // 09.11.2026 (S28): what the depth and twin rules decided for this instance (zf_decisions.py: a drawn one
                // only; the game writes "zf" with a level of 1 and more, mm to a tenth) and its triangles the rules of versions
                // and twins left out
                const int dr = jint(q, "drawn", 0), bk = jint(q, "back", 0);
                const bool zf = q.contains("zf") && q["zf"].is_object() && !q["zf"].empty();
                const std::string dup = jstr(q, "dup");
                if (dr && (zf || !dup.empty())) {
                    p.zseen = 1;
                    if (zf) {
                        const json& z = q["zf"];
                        p.zlv = (uint8_t)std::clamp(jint(z, "lvl", 0), 0, 255);
                        p.zmm = z.contains("mm") && z["mm"].is_number() ? std::max(0.0, z["mm"].get<double>()) : 0.0;
                        p.zfront = bk < dr;
                    }
                    if (!dup.empty()) p.dupm = dup == "order" ? 1 : 2;
                }
                if (q.contains("drop") && q["drop"].is_object()) {   // in the order the game writes them (json keeps its keys sorted)
                    const json& dr2 = q["drop"];
                    for (int w = 0; w < kCalcDecWhyN; w++) {
                        const auto f = dr2.find(kCalcDecWhy[w]);
                        if (f == dr2.end() || !f->is_number()) continue;
                        p.dhas |= (uint8_t)(1u << w);
                        p.dsum[w] = (uint16_t)std::clamp(f->get<int>(), 0, 65535);
                        p.dord[w] = p.dseq++;
                    }
                }
            }
            const auto it = a.by.find(p.k);
            if (it != a.by.end()) {   // another instance of its group: one polygon for the studio
                CalcPoly& o = a.polys[it->second];
                if (p.drawn > o.drawn) {
                    o.drawn = p.drawn;
                    o.rec = p.rec;
                    o.part = p.part;
                    o.ock = p.ock;
                    o.src = p.src;
                    o.w = p.w;
                    memcpy(o.box, p.box, sizeof o.box);
                }
                o.con |= p.con;
                o.ext |= p.ext;
                o.semi = std::max(o.semi, p.semi);
                o.back = std::max(o.back, p.back);
                for (int w = 0; w < kCalcWhyN; w++) o.drop[w] = std::max(o.drop[w], p.drop[w]);
                o.zseen |= p.zseen;   // 09.11.2026 (S28): the rules' decisions of the instances
                o.zlv = std::max(o.zlv, p.zlv);
                o.zmm = std::max(o.zmm, p.zmm);
                o.zfront |= p.zfront;
                o.dupm |= p.dupm;
                o.dhas |= p.dhas;
                for (int w = 0; w < kCalcDecWhyN; w++) {   // p is one instance: its reasons in the order of w
                    o.dsum[w] = (uint16_t)std::min(65535, o.dsum[w] + p.dsum[w]);
                    if (((p.dhas >> w) & 1) && o.dord[w] == 255) o.dord[w] = o.dseq++;
                }
                if (o.inst < 255) o.inst++;
                continue;
            }
            a.by[p.k] = (int)a.polys.size();
            a.polys.push_back(std::move(p));
        }
    }
    // the model's own copy tells what became of the polygon (drawn, its back to the camera...); "bake_model" only says the
    // walk's copy was left out for it. Without a model copy (it should not happen) the reason stays: drawn by the model
    const int bm = calc_why_index("bake_model");
    for (const PolyKey& k : model) {
        const auto it = a.by.find(k);
        if (it != a.by.end() && bm >= 0) a.polys[it->second].drop[bm] = 0;
    }
    if (a.exit != 0) {
        a.err = strfmt("the game did not draw the room (exit %d in the answer)", a.exit);
        return false;
    }
    a.ok = true;
    return true;
}

// 09.11.2026 (S28, the player's (a) "the calculation on saves"): the rules' decisions of a room from the game's answers on its
// saves (roomcalc.h; zf_decisions.py of the main session, its logic line by line)
namespace {

// Python's round(x, 1): the tenth nearest to the value as it is in binary, a tie (x = odd / 4) to the even one
double round_tenth(double x) {
    const double n = std::floor(x * 10);
    const double r = std::fma(x, 10.0, -(n + 0.5));   // x * 10 - (n + 0.5), its sign exact
    const double t = r > 0 ? n + 1 : r < 0 ? n : std::fmod(n, 2.0) == 0 ? n : n + 1;
    return t / 10;
}

}  // namespace

bool calc_dec_rule(const std::string& rule) {
    if (rule == "DC_ZF_CONSOLE" || rule == "DC_ROOM_DUP_ORDER") return true;
    for (const char* r : kCalcDecRule)
        if (rule == r) return true;
    return false;
}

bool calc_dec_has(const std::vector<ExpDecision>& dec) {
    for (const ExpDecision& d : dec)
        if (calc_dec_rule(d.rule)) return true;
    return false;
}

std::string calc_dec_fnv(const std::vector<ExpDecision>& dec) {
    std::string s;
    for (const ExpDecision& d : dec)
        s += strfmt("%X %c %d %s %s %s %.17g\n", d.k.gp, d.k.tq ? d.k.tq : '-', d.k.i, d.rule.c_str(), d.act.c_str(), d.modes.c_str(), d.value);
    return hex_up(fnv1a32((const uint8_t*)s.data(), s.size()), 8);
}

std::vector<ExpDecision> calc_decisions(const std::vector<CalcDecIn>& in) {
    struct Z {   // a polygon the depth and twin rules decided for (a drawn instance with "zf" or "dup")
        double mm = 0;
        int lvl = 0, dup = 0;
        bool front = false;
    };
    struct M {   // a polygon of Modern: drawn at all; its triangles the rules of versions and twins left out, when first seen
        bool drawn = false;
        uint8_t has = 0;
        uint64_t sum[kCalcDecWhyN] = {};
        int first[kCalcDecWhyN] = {-1, -1, -1, -1, -1};
    };
    std::map<PolyKey, Z> zs;
    std::map<PolyKey, M> ms;
    int order = 0;
    for (const CalcDecIn& x : in) {
        if (!x.a || x.a->polys.empty()) continue;   // no answer, or the game did not draw the room
        for (const CalcPoly& p : x.a->polys) {
            if (x.modern) {
                M& m = ms[p.k];
                m.drawn = m.drawn || p.drawn > 0;
                for (int r = 0; r < p.dseq; r++)   // its reasons in the order they came (zf_decisions.py: a Counter keeps it)
                    for (int w = 0; w < kCalcDecWhyN; w++)
                        if (p.dord[w] == r) {
                            m.sum[w] += p.dsum[w];
                            if (m.first[w] < 0) m.first[w] = order++;
                            m.has |= (uint8_t)(1u << w);
                        }
            }
            if (!p.zseen) continue;
            Z& z = zs[p.k];
            z.mm = std::max(z.mm, p.zmm);
            z.lvl = std::max(z.lvl, (int)p.zlv);
            z.front = z.front || p.zfront;
            z.dup |= p.dupm;
        }
    }
    std::vector<ExpDecision> out;
    for (const auto& [k, z] : zs) {
        ExpDecision d;
        d.k = k;
        d.modes = "both";
        if (z.lvl > 0) {   // pulled by the console's order; pushed when the game drew it only by its back (the eye is on that side)
            d.rule = "DC_ZF_CONSOLE";
            d.act = z.front ? "pull" : "push";
            d.value = round_tenth(std::max(z.mm, 0.5));
        } else if (z.dup) {   // a twin the console would draw under its winner
            d.rule = (z.dup & 1) ? "DC_ROOM_DUP_ORDER" : "DC_ZF_CONSOLE";
            d.act = "twin_lose";
            d.value = 2;
        } else continue;
        out.push_back(d);
    }
    for (const auto& [k, m] : ms) {   // never drawn in Modern because of a rule of versions or twins
        if (m.drawn || !m.has) continue;
        int b = -1;
        for (int w = 0; w < kCalcDecWhyN; w++)
            if (((m.has >> w) & 1) && (b < 0 || m.sum[w] > m.sum[b] || (m.sum[w] == m.sum[b] && m.first[w] < m.first[b]))) b = w;
        ExpDecision d;
        d.k = k;
        d.rule = kCalcDecRule[b];
        d.modes = "both";
        d.act = "drop";
        out.push_back(d);
    }
    return out;
}

CalcSetup calc_setup(const fs::path& roombake) {
    CalcSetup s;
    std::error_code ec;
    s.exe = roombake / "game" / "DinoCrisisME_RoomTest.exe";
    s.env_txt = roombake / "game" / "dc_env.txt";
    if (roombake.empty() || !fs::is_regular_file(s.exe, ec)) {
        s.err = "no copy of the game for the calculation (RoomBake/game/DinoCrisisME_RoomTest.exe)";
        return s;
    }
    std::ifstream in(s.env_txt);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (s.note.empty()) s.note = line.substr(line.find_first_not_of("# "));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        s.dev[line.substr(0, eq)] = line.substr(eq + 1);
    }
    if (s.dev.empty()) {
        s.err = "no keys of the dev (RoomBake/game/dc_env.txt)";
        return s;
    }
    // the dev's launch folder: where its rooms library lies (DC_ROOM_LIBRARY = <it>/exported_rooms/library), else beside RoomBake
    const auto lib = s.dev.find("DC_ROOM_LIBRARY");
    if (lib != s.dev.end() && !lib->second.empty()) s.workdir = u8path(lib->second).parent_path().parent_path();
    if (s.workdir.empty() || !fs::is_directory(s.workdir, ec)) s.workdir = roombake.parent_path() / "Dev_Clean" / "DinoCrisis_HLE";
    if (!fs::is_directory(s.workdir, ec)) {
        s.err = "no launch folder of the dev (" + path_u8(s.workdir) + ")";
        return s;
    }
    {   // 08.11.2026: the game's numbers of the rooms (rooms_lba.txt of the dev's rooms library) - the copy of an old save gets its room
        const fs::path lp = (lib != s.dev.end() && !lib->second.empty() ? u8path(lib->second) : s.workdir / "exported_rooms" / "library") / "rooms_lba.txt";
        std::ifstream lf(lp);
        std::string ln;
        while (std::getline(lf, ln)) {
            if (ln.empty() || ln[0] == '#') continue;
            long lo = 0, hi = 0;
            int idx = -1;
            char nm[16] = "";
            if (sscanf(ln.c_str(), "%ld %ld %d %15s", &lo, &hi, &idx, nm) < 4 || idx < 0 || idx >= 200) continue;
            if ((nm[0] != 'S' && nm[0] != 's') || (nm[1] != 'T' && nm[1] != 't') || !nm[2]) continue;
            std::string k = nm + 2;
            for (auto& c : k) c = (char)toupper((unsigned char)c);
            s.room_index[k] = idx;
        }
    }
    {
        const auto t1 = fs::last_write_time(s.exe, ec);
        const uintmax_t n1 = fs::file_size(s.exe, ec);
        const auto t2 = fs::last_write_time(s.env_txt, ec);
        s.stamp = strfmt("%llX.%llX.%llX", (unsigned long long)t1.time_since_epoch().count(), (unsigned long long)n1,
                         (unsigned long long)t2.time_since_epoch().count());
    }
    s.save_dirs.push_back({s.workdir, "Dev"});
    s.save_dirs.push_back({roombake.parent_path() / "Game_USA" / "data" / "quicksaves", "Game"});
    s.save_dirs.push_back({roombake / "saves", "RoomBake"});
    // 30.11.2026 (S93, the player's ST503 and ST504): he plays the copy Play_Dev since 25.11, and its saves were looked at
    // nowhere, so the calculation made no decisions in his rooms. Read only: a save is asked from its copy (RoomCalc::work)
    s.save_dirs.push_back({roombake.parent_path() / "Play_Dev" / "DinoCrisis_HLE", "Play"});
    s.ok = true;
    return s;
}

std::string dcss_room(const fs::path& p) {
    constexpr uint64_t kRam = 0x224, kRoom = 0xC12F0;
    std::ifstream f(p, std::ios::binary);
    if (!f) return std::string();
    f.seekg(0, std::ios::end);
    const uint64_t n = (uint64_t)f.tellg();
    if (n < kRam + 0x200000) return std::string();
    uint8_t b[2] = {0, 0};
    f.seekg((std::streamoff)(kRam + kRoom));
    f.read((char*)b, 2);
    if (!f || b[1] > 9) return std::string();
    return strfmt("%X%02X", b[1], b[0]);
}

std::vector<CalcSave> calc_saves(const CalcSetup& s, const std::string& st) {
    std::vector<CalcSave> out;
    std::set<std::string> seen;   // 30.11.2026 (S93): name|size|time of the saves taken
    std::error_code ec;
    for (auto& d : s.save_dirs) {
        if (!fs::is_directory(d.first, ec)) continue;
        for (fs::directory_iterator it(d.first, ec), e; !ec && it != e; it.increment(ec)) {
            if (!it->is_regular_file(ec) || it->path().extension() != ".dcss") continue;
            if (dcss_room(it->path()) != st) continue;
            CalcSave v;
            v.path = it->path();
            v.t = it->last_write_time(ec);
            // 30.11.2026 (S93): Play_Dev began as a copy of the dev's launch folder (25.11), its saves with it: a save there with
            // the name, size and time of one taken already is that save - asked once, so the newest 10 stay 10 saves
            std::error_code fe;   // its own: an error here must not end the walk of the folder
            if (!seen.insert(path_u8(it->path().filename()) + strfmt("|%llu|%lld", (unsigned long long)it->file_size(fe),
                                                                     (long long)v.t.time_since_epoch().count())).second)
                continue;
            const std::string stem = path_u8(it->path().stem());
            std::string name = stem;
            if (stem.rfind("quicksave", 0) == 0) {
                const std::string n = stem.substr(9);
                if (n.empty()) name = "slot 0";
                else if (n.find_first_not_of("0123456789") == std::string::npos) name = "slot " + n;
            }
            // its time as the player reads it
            const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(v.t - fs::file_time_type::clock::now() +
                                                                                              std::chrono::system_clock::now());
            const time_t tt = std::chrono::system_clock::to_time_t(sys);
            tm lt{};
            localtime_s(&lt, &tt);
            v.label = strfmt("%s %s, %02d.%02d %02d:%02d", d.second.c_str(), name.c_str(), lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min);
            out.push_back(v);
        }
    }
    std::sort(out.begin(), out.end(), [](const CalcSave& a, const CalcSave& b) { return a.t > b.t; });
    return out;
}

std::string CalcRequest::key() const {
    std::error_code ec;
    const auto t = fs::last_write_time(save, ec);
    const uintmax_t n = fs::file_size(save, ec);
    std::string e;
    for (auto& kv : env) e += kv.first + "=" + kv.second + "\n";
    const uint32_t h = fnv1a32((const uint8_t*)e.data(), e.size());
    return strfmt("%s|%lld|%llu|%s|%d|%08X", path_u8(save).c_str(), (long long)t.time_since_epoch().count(), (unsigned long long)n,
                  mode.c_str(), frames, h);
}

RoomCalc::~RoomCalc() {
    {
        std::lock_guard<std::mutex> g(mu_);
        stop_ = true;
        jobs_.clear();
        for (void* p : procs_) TerminateProcess((HANDLE)p, 1);
    }
    cv_.notify_all();
    for (std::thread& t : th_)
        if (t.joinable()) t.join();
}

void RoomCalc::setup(const CalcSetup& s, const fs::path& work) {
    std::lock_guard<std::mutex> g(mu_);
    set_ = s;
    work_ = work;
    if (th_.empty())
        for (int i = 0; i < 2; i++) th_.emplace_back([this] { run(); });
}

std::string RoomCalc::key(const CalcRequest& q) const {
    const std::string qk = q.key();
    std::lock_guard<std::mutex> g(mu_);
    return set_.stamp + "|" + qk;
}

std::string RoomCalc::ask(const CalcRequest& q, Prio p) {
    const std::string qk = q.key();   // reads the save's time and size: not under the lock
    std::string k;
    {
        std::lock_guard<std::mutex> g(mu_);
        k = set_.stamp + "|" + qk;
        if (!set_.ok || asked_.count(k) || done_.count(k)) return k;
        if (p == VIEW || p == BASE)   // a newer request of the view (of the base) replaces its waiting one
            for (auto it = jobs_.begin(); it != jobs_.end();)
                if (it->p == p) { asked_.erase(it->key); it = jobs_.erase(it); }
                else ++it;
        Job j{k, q, p, CalcSetup(), fs::path()};
        if (p == VIEW) jobs_.push_front(j);
        else if (p == BASE || p == DECIDE) {   // after the view's (the base's, the decisions'), before the sweep
            auto it = jobs_.begin();
            while (it != jobs_.end() && (it->p == VIEW || (p == DECIDE && (it->p == BASE || it->p == DECIDE)))) ++it;
            jobs_.insert(it, j);
        } else {
            jobs_.push_back(j);
            sweep_asked_++;
        }
        asked_.insert(k);
    }
    cv_.notify_one();
    return k;
}

std::shared_ptr<const CalcAnswer> RoomCalc::get(const std::string& key, bool* pending) const {
    std::lock_guard<std::mutex> g(mu_);
    if (pending) *pending = asked_.count(key) > 0;
    const auto it = done_.find(key);
    return it == done_.end() ? nullptr : it->second;
}

int RoomCalc::waiting() const {
    std::lock_guard<std::mutex> g(mu_);
    return (int)asked_.size();
}

int RoomCalc::sweep_waiting() const {
    std::lock_guard<std::mutex> g(mu_);
    return sweep_asked_;
}

void RoomCalc::drop_sweep() {
    std::lock_guard<std::mutex> g(mu_);
    for (auto it = jobs_.begin(); it != jobs_.end();)
        if (it->p == SWEEP) { asked_.erase(it->key); it = jobs_.erase(it); sweep_asked_--; }
        else ++it;
}

void RoomCalc::drop_decide() {
    std::lock_guard<std::mutex> g(mu_);
    for (auto it = jobs_.begin(); it != jobs_.end();)
        if (it->p == DECIDE) { asked_.erase(it->key); it = jobs_.erase(it); }
        else ++it;
}

void RoomCalc::run() {
    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> g(mu_);
            cv_.wait(g, [this] { return stop_ || !jobs_.empty(); });
            if (stop_) return;
            j = jobs_.front();
            jobs_.pop_front();
            j.set = set_;   // the setup may change while it runs (a new copy of the game)
            j.work = work_;
            running_++;
        }
        auto a = std::make_shared<CalcAnswer>();
        work(j, *a);
        {
            std::lock_guard<std::mutex> g(mu_);
            running_--;
            asked_.erase(j.key);
            if (j.p == SWEEP) sweep_asked_--;
            if (stop_) return;
            if (!done_.count(j.key)) order_.push_back(j.key);
            done_[j.key] = a;
            while (done_.size() > 600 && !order_.empty()) {   // a sweep of every rule of a few rooms; the oldest go
                done_.erase(order_.front());
                order_.pop_front();
            }
        }
        done_n_++;
    }
}

void RoomCalc::work(const Job& j, CalcAnswer& a) {
    static std::mutex copy_mu;   // two jobs of one save: one copies, the other waits
    std::error_code ec;
    const uint32_t hs = fnv1a32((const uint8_t*)j.key.data(), j.key.size());
    const std::string sp = path_u8(j.q.save);
    const uint32_t hp = fnv1a32((const uint8_t*)sp.data(), sp.size());
    const fs::path sdir = j.work / "saves", qdir = j.work / "q";
    fs::create_directories(sdir, ec);
    fs::create_directories(qdir, ec);
    const fs::path copy = sdir / strfmt("%08X.dcss", hp);
    {   // the player may save while the game reads: a copy of the save (and its .story) is what is asked from
        std::lock_guard<std::mutex> g(copy_mu);
        const auto st = fs::last_write_time(j.q.save, ec);
        const auto ct = fs::last_write_time(copy, ec);
        if (ec || ct < st || fs::file_size(copy, ec) != fs::file_size(j.q.save, ec)) {
            ec.clear();
            fs::copy_file(j.q.save, copy, fs::copy_options::overwrite_existing, ec);
            if (ec) { a.err = "cannot copy the save: " + ec.message(); return; }
            const fs::path story = fs::path(j.q.save.wstring() + L".story"), cs = fs::path(copy.wstring() + L".story");
            if (fs::is_regular_file(story, ec)) fs::copy_file(story, cs, fs::copy_options::overwrite_existing, ec);
            else fs::remove(cs, ec);
        }
        // 08.11.2026: a save made before 09.2026 has no room in its header (0): the game in the calculation does not know the
        // room then, and its bake and its rules by room stay silent (in play it knows the room from the disc). The copy is the
        // studio's: the room of its memory goes into the copy's header, as a newer save has it (the player's save stays as it is)
        uint32_t h[4] = {0, 0, 0, 0};
        {
            std::ifstream f(copy, std::ios::binary);
            if (!f.read((char*)h, sizeof h)) h[0] = 0;
        }
        const auto it = h[0] == 0x53534344u && h[3] == 0 ? j.set.room_index.find(dcss_room(copy)) : j.set.room_index.end();
        if (it != j.set.room_index.end()) {
            std::fstream f(copy, std::ios::in | std::ios::out | std::ios::binary);
            const uint32_t id = (uint32_t)it->second + 1;
            if (f && f.seekp(12)) f.write((const char*)&id, sizeof id);
        }
    }
    const fs::path req = qdir / strfmt("%08X.json", hs), ans = qdir / strfmt("%08X.answer.json", hs), log = qdir / strfmt("%08X.log", hs);
    fs::remove(ans, ec);
    json q = json::object();
    q["base"] = path_u8(copy);
    q["mode"] = j.q.mode;
    q["frames"] = j.q.frames;
    json env = json::object();
    for (auto& kv : j.set.dev) env[kv.first] = kv.second;
    for (auto& kv : j.q.env) env[kv.first] = kv.second;
    q["env"] = env;
    q["answer"] = path_u8(ans);
    q["log"] = path_u8(log);
    if (!write_text(req, q.dump(1))) { a.err = "cannot write the request"; return; }
    // the environment: the studio's without keys of the game, the dev's keys, the request
    std::wstring blk;
    {
        wchar_t* e = GetEnvironmentStringsW();
        for (const wchar_t* p = e; p && *p; p += wcslen(p) + 1)
            if (_wcsnicmp(p, L"DC_", 3) && _wcsnicmp(p, L"PSX_", 4) && _wcsnicmp(p, L"SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=", 37)) {
                blk += p;
                blk.push_back(L'\0');
            }
        if (e) FreeEnvironmentStringsW(e);
        for (auto& kv : j.set.dev) { blk += wide(kv.first) + L"=" + wide(kv.second); blk.push_back(L'\0'); }
        blk += L"SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=0";   // 09.11.2026 (S28): the copy never reads the player's gamepad
        blk.push_back(L'\0');
        blk += L"DC_ROOM_CALC=" + req.wstring();
        blk.push_back(L'\0');
        blk.push_back(L'\0');
    }
    std::wstring cmd = L"\"" + j.set.exe.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    const auto t0 = std::chrono::steady_clock::now();
    if (!CreateProcessW(j.set.exe.wstring().c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, &blk[0],
                        j.set.workdir.wstring().c_str(), &si, &pi)) {
        a.err = strfmt("cannot start the game's copy (error %lu)", GetLastError());
        return;
    }
    CloseHandle(pi.hThread);
    {
        std::lock_guard<std::mutex> g(mu_);
        procs_.insert(pi.hProcess);
    }
    const DWORD w = WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 0;
    if (w != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
    GetExitCodeProcess(pi.hProcess, &code);
    {
        std::lock_guard<std::mutex> g(mu_);
        procs_.erase(pi.hProcess);
    }
    CloseHandle(pi.hProcess);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (w != WAIT_OBJECT_0) { a.err = "the game did not answer in 30 s"; return; }
    if (code != 0) {
        a.err = code == 2 ? "the game did not load the save" : code == 3 ? "the game did not read the request"
              : code == 4 ? "the game did not write its answer" : strfmt("the game stopped (exit %lu)", code);
        return;
    }
    calc_read_answer(ans, a);
    a.seconds = sec;
    a.save = sp;
    if (a.ok && !keep_) {   // kept only when something went wrong (to look into), or for checks
        fs::remove(req, ec);
        fs::remove(ans, ec);
        fs::remove(log, ec);
    }
}

}  // namespace dc
