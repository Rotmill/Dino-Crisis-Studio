// 06.11.2026 (plan room_display 4.6, DC_ROOM_CALC v1 of the main session; player: "these are the ones the studio must show the
// fixes act on. In the studio"): what the game's walk does to every polygon of a room, computed by a copy of the dev game
// without a screen - RoomBake/game/DinoCrisisME_RoomTest.exe with DC_ROOM_CALC=<request.json>, the dev's launch folder as its
// working folder (read only), no window, 0.1-0.4 s a request, one request a process. The studio asks from a COPY of a save of
// the room (the player may save while it reads) with the rules set in Display on top of the dev's keys
// (RoomBake/game/dc_env.txt); answers are kept by (save, mode, keys), nothing is asked twice.
#pragma once
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "core.h"
#include "roombake.h"

namespace dc {

// the 19 reasons of an answer's "drop" (plan 4.6), in the answer's order; 08.11.2026: the bake's two (M3 bake_hide, M4
// bake_model) come only when the game calculates with the bake (DC_ROOM_BAKE_CALC=1)
constexpr int kCalcWhyN = 19;
extern const char* const kCalcWhy[kCalcWhyN];
int calc_why_index(const std::string& w);   // -1 - not one of them
// what decided a reason: 0 a rule of the game, 1 the camera (the back, nearer than the console draws, out of the 4:3 picture),
// 2 a mod's mesh (the calculation skips them), 3 the bake hides it, 4 the room model draws it (M4: the walk's copy is left out)
int calc_why_kind(int w);
const char* calc_why_plain(int w);          // the reason in plain words (the UI)
// 09.11.2026 (S28): the reasons of a drop the rules' decisions are made of and the rule each is put to (zf_decisions.py
// DROP_RULE): a polygon the game never drew in Modern because of a rule of versions or twins
constexpr int kCalcDecWhyN = 5;
extern const char* const kCalcDecWhy[kCalcDecWhyN];
extern const char* const kCalcDecRule[kCalcDecWhyN];

struct CalcPoly {
    PolyKey k;                              // (gp, t | q, i)
    uint32_t rec = 0;                       // its address in the game's memory
    int part = -1, ock = -1;                // the record of the section table (-1 - none), of the console's set
    uint8_t nv = 0, drawn = 0, con = 0, ext = 0, semi = 0, back = 0;
    std::string src;                        // who put it out: walk, obj, placed, fill, story...
    float w = 0, box[4] = {0, 0, 0, 0};     // the nearest depth, the frame on the screen
    uint8_t drop[kCalcWhyN] = {};           // per reason: its triangles that fell out
    uint8_t inst = 1;                       // instances: two records of the table may draw one group (k20 and k22 of room 7);
                                            // the studio's polygon is the group's, so they are one: drawn when one of them is
    // 09.11.2026 (S28, the player's (a) "the calculation on saves"): what the game's depth and twin rules decided for it, from
    // its drawn instances only (the answer's "zf" and "dup"; zf_decisions.py of the main session): zseen - one of them has
    // either, zlv - the console's level DC_ZF_CONSOLE pulled it by (0 - none), zmm - the same along its front in mm, zfront -
    // one with "zf" drawn by its face (not only by its back), dupm - a twin pushed behind its winner (1 "order", 2 "console");
    // dsum - its triangles that fell out by the rules of versions and twins (kCalcDecWhy), summed over the instances, dhas -
    // the reasons it has, dord - the order they first came in over its instances (the game writes an instance's in the order
    // of kCalcWhy; 255 - none), dseq - how many came
    uint8_t zseen = 0, zlv = 0, zfront = 0, dupm = 0, dhas = 0, dseq = 0;
    double zmm = 0;
    uint16_t dsum[kCalcDecWhyN] = {};
    uint8_t dord[kCalcDecWhyN] = {255, 255, 255, 255, 255};
    uint32_t why_mask() const;
};

struct CalcAnswer {
    bool ok = false;
    std::string err;                        // why there is none
    int exit = -1;
    int room = -1;                          // the room's library number
    std::string mode;
    int frames = 0, stable_from = -1;
    bool stable = false;
    int record = -1, shot = -1;             // the camera record (index into the room's cameras) and its shot number
    uint32_t cam_addr = 0;                  // the record's address in the game's memory (& 0x1FFFFF)
    float h = 0, ofx = 0, ofy = 0, wsx = 1;
    int draw_offset[2] = {0, 0};
    int polys_n = 0, drawn_polys = 0, drawn_tris = 0, console_set = 0;
    std::vector<CalcPoly> polys;
    std::map<PolyKey, int> by;              // polygon -> its index in polys
    double seconds = 0;                     // how long the game took
    std::string save;                       // the save it was asked from (the player's file)
    const CalcPoly* find(const PolyKey& k) const;
};
bool calc_read_answer(const fs::path& p, CalcAnswer& a);

// 09.11.2026 (S28, the player's (a) "the calculation on saves"): the rules' decisions of a room from the game's answers on
// its saves, as zf_decisions.py of the main session makes the export's: a polygon DC_ZF_CONSOLE pulled by the console's
// level - pull by the largest mm of the answers (0.5 at least, to a tenth; push when the game drew it only by its back), a
// twin pushed behind its winner - twin_lose 2 mm (DC_ROOM_DUP_ORDER, else DC_ZF_CONSOLE), a polygon the game never drew in
// Modern because of a rule of versions or twins - drop (the reason of the most triangles; of two alike - the one seen
// first); both modes, every shot. The answers in the order of the saves (each in Original, then Modern); one with no
// polygons (the game did not draw the room) gives none
struct CalcDecIn { const CalcAnswer* a = nullptr; bool modern = false; };
std::vector<ExpDecision> calc_decisions(const std::vector<CalcDecIn>& in);
bool calc_dec_rule(const std::string& rule);              // DC_ZF_CONSOLE, DC_ROOM_DUP_ORDER or one of kCalcDecRule
bool calc_dec_has(const std::vector<ExpDecision>& dec);   // a decision of these rules among them (an export with them: no calculation)
std::string calc_dec_fnv(const std::vector<ExpDecision>& dec);   // their FNV, 8 hex digits (a bake keeps it)

// where the calculation runs and with what
struct CalcSetup {
    bool ok = false;
    std::string err;
    fs::path exe, env_txt, workdir;          // the game's copy, its keys file, the dev's launch folder
    std::map<std::string, std::string> dev;  // the dev's keys
    std::string note;                        // the keys file's first line (when it was made, the exe)
    std::string stamp;                       // the copy's exe and keys file as they are (a new one - new answers)
    std::vector<std::pair<fs::path, std::string>> save_dirs;   // folders of saves and their names ("Dev", "Game", "RoomBake")
    std::map<std::string, int> room_index;   // "201" -> the game's number of the room (rooms_lba.txt of the dev's library), 08.11.2026
};
CalcSetup calc_setup(const fs::path& roombake);

// the room of a save as the bake names it ("10D"); "" - not a save of the game
std::string dcss_room(const fs::path& p);
struct CalcSave {
    fs::path path;
    std::string label;                      // "Dev slot 43, 06.11 14:32"
    fs::file_time_type t{};
};
std::vector<CalcSave> calc_saves(const CalcSetup& s, const std::string& st);   // newest first

struct CalcRequest {
    fs::path save;                           // the player's save (copied before use)
    std::string mode = "orig";               // orig | modern
    std::map<std::string, std::string> env;  // on top of the dev's keys
    int frames = 24;
    std::string key() const;                 // the cache key: the save (path, time, size), mode, frames, FNV of env
};

// runs requests in the background, two at a time: the view's request first (a newer one replaces the view's that still
// waits), then the base of a comparison, the sweep last (a rule each)
class RoomCalc {
public:
    // 09.11.2026 (S28): DECIDE - the rules' decisions of the room's saves (ui_rooms.cpp calc_dec_tick), after the base and
    // before the sweep, none replaced by a newer one
    enum Prio { VIEW, BASE, SWEEP, DECIDE };
    RoomCalc() = default;
    ~RoomCalc();
    RoomCalc(const RoomCalc&) = delete;
    RoomCalc& operator=(const RoomCalc&) = delete;
    void setup(const CalcSetup& s, const fs::path& work);   // work: the studio's own folder for copies, requests, answers
    const CalcSetup& setup() const { return set_; }
    std::string key(const CalcRequest& q) const;     // the cache key: the copy of the game as set up and the request
    std::string ask(const CalcRequest& q, Prio p);   // its key; nothing asked when asked or answered already
    // the answer of a key: null - not yet (pending: asked and not answered)
    std::shared_ptr<const CalcAnswer> get(const std::string& key, bool* pending = nullptr) const;
    int waiting() const;                         // jobs asked and not answered
    int sweep_waiting() const;                   // of them the sweep's
    void drop_sweep();                           // forget the sweep's jobs not started
    void drop_decide();                          // forget the decisions' jobs not started (09.11.2026, S28)
    int done_n() const { return done_n_; }       // answers so far (the UI redraws on a new one)
    void keep(bool k) { keep_ = k; }             // checks (--dec-probe, S28): the requests and answers stay in work\q
private:
    std::atomic<bool> keep_{false};
    struct Job { std::string key; CalcRequest q; Prio p = SWEEP; CalcSetup set; fs::path work; };
    void run();
    void work(const Job& j, CalcAnswer& a);      // j.set, j.work: the setup as it was when the job started
    CalcSetup set_;
    fs::path work_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;
    std::set<std::string> asked_;
    std::map<std::string, std::shared_ptr<const CalcAnswer>> done_;
    std::deque<std::string> order_;              // done_ by age (the oldest goes first)
    int sweep_asked_ = 0;
    std::vector<std::thread> th_;
    std::set<void*> procs_;                      // the games running (stopped when the studio closes)
    bool stop_ = false;
    int running_ = 0;
    std::atomic<int> done_n_{0};
};

}  // namespace dc
