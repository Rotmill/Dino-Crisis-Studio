// 10.10.2026 (player: "room scripts as readable events: condition -> actions; add, remove, reorder, chains; everything
// that changes is seen and edited in the viewport; as simple as possible"): the scenario of a room script next to the 3D
// view. Events = subroutines (room start, camera views, zones, started or run by other events); commands = readable lines
// (scn_ops.h), IF / ELSE / REPEAT blocks indented; the picked command's fields below; markers of the event in the 3D view.
// The model is the script text (script.txt): every edit goes tree -> atoms -> text, saved and built as before.
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <sstream>

#include "i18n.h"
#include "placement.h"
#include "scn_ops.h"
#include "scn_scenes.h"
#include "script.h"
#include "species.h"
#include "synth.h"
#include "ui.h"
#include "ui_names.h"

namespace dc {

namespace {

std::string akey(const ScriptAtom& a) { return a.old >= 0 ? strfmt("@%04X", (unsigned)a.old) : strfmt("#%d", a.nid); }

bool has_key(const std::vector<ScnNode>& ns, const std::vector<ScriptAtom>& at, const std::string& key) {
    for (const ScnNode& n : ns) {
        if ((n.atom >= 0 && akey(at[n.atom]) == key) || (n.atom2 >= 0 && akey(at[n.atom2]) == key)) return true;
        if (has_key(n.a, at, key) || has_key(n.b, at, key)) return true;
    }
    return false;
}

bool is_jump(const ScriptAtom& a) {
    if (a.kind != ScriptAtom::OP || a.b.empty()) return false;
    const uint8_t op = a.b[0];
    return op == 0x0C || op == 0x0E || op == 0x0B || op == 0x17 || op == 0x09 || op == 0x0A;
}

struct Row {
    int depth = 0;
    bool else_line = false;            // the ELSE line of an IF
    std::vector<ScnNode>* list = nullptr;
    int idx = 0;
    ScnNode& node() const { return (*list)[idx]; }
};

// 14.10.2026 (player: "a constructor a non-programmer understands - and all of it there when wanted"): a scene block
// (scn_scenes.h) is one line with plain fields; More opens its commands as lines like any others
bool scene_closed(const RoomEdit& E, const ScnNode& n) {
    ScnScene t;
    return n.k == ScnNode::IF && n.atom >= 0 && !E.scn_open.count(akey(E.scn_atoms[n.atom])) && scn_scene_detect(E.scn_atoms, n, t);
}

void rows_of(const RoomEdit& E, std::vector<ScnNode>& ns, int depth, std::vector<Row>& out) {
    for (int i = 0; i < (int)ns.size(); i++) {
        ScnNode& n = ns[i];
        if (n.k == ScnNode::DATA) continue;
        out.push_back({depth, false, &ns, i});
        if (n.k == ScnNode::IF) {
            if (scene_closed(E, n)) continue;
            rows_of(E, n.a, depth + 1, out);
            if (n.atom2 >= 0) {
                out.push_back({depth, true, &ns, i});
                rows_of(E, n.b, depth + 1, out);
            }
        } else if (n.k == ScnNode::LOOP) {
            rows_of(E, n.a, depth + 1, out);
        }
    }
}

// every atom of a node and its blocks
void atoms_of(const ScnNode& n, std::vector<int>& out) {
    if (n.atom >= 0) out.push_back(n.atom);
    if (n.atom2 >= 0) out.push_back(n.atom2);
    for (int c : n.cond) out.push_back(c);
    for (auto& x : n.a) atoms_of(x, out);
    for (auto& x : n.b) atoms_of(x, out);
}

// 14.10.2026: markers of an event: the lines inside a closed scene block stay out, the block's own points (the raptor,
// where it lands, the camera) hang on its If line
void scene_marks(const RoomEdit& E, const std::vector<ScnNode>& ns, std::set<int>& hidden, std::map<int, std::vector<ScnPoint>>& pts) {
    for (auto& n : ns) {
        if (scene_closed(E, n)) {
            std::vector<int> in;
            atoms_of(n, in);
            for (int i : in) if (i != n.atom) hidden.insert(i);
            pts[n.atom] = scn_scene_points(E.scn_atoms, n);
            continue;
        }
        scene_marks(E, n.a, hidden, pts);
        scene_marks(E, n.b, hidden, pts);
    }
}

std::string row_key(const RoomEdit& E, const Row& r) {
    const ScnNode& n = r.node();
    const std::string k = akey(E.scn_atoms[n.atom]);
    return r.else_line ? "else:" + k : k;
}

// where a node sits: its list and index, found by the key of its atom
bool find_node(std::vector<ScnNode>& ns, const RoomEdit& E, const std::string& key, std::vector<ScnNode>*& list, int& idx) {
    for (int i = 0; i < (int)ns.size(); i++) {
        ScnNode& n = ns[i];
        if (n.atom >= 0 && akey(E.scn_atoms[n.atom]) == key) { list = &ns; idx = i; return true; }
        if (find_node(n.a, E, key, list, idx) || find_node(n.b, E, key, list, idx)) return true;
    }
    return false;
}

// 02.11.2026 (4.2 rest, b2b fixes): the lines a line of the event takes with it when it is deleted or cut - a chance block's If
// its three setup lines and the line after it that picks the object picked before the block again (scn_chance_lines; `before`
// as the event's lines go up to the block); its percent in pc (-1: the line alone)
std::vector<std::string> lines_with(const RoomEdit& E, std::vector<ScnNode>& nodes, const std::string& key, int* pc) {
    std::vector<std::string> more;
    std::vector<ScnNode>* list = nullptr;
    int idx = 0, p = -1;
    if (key.rfind("else:", 0) != 0 && find_node(nodes, E, key, list, idx) && (p = scn_chance_at(E.scn_atoms, *list, idx)) >= 0) {
        std::pair<int, int> before(0, 0);
        std::vector<Row> rows;
        rows_of(E, nodes, 0, rows);
        for (const Row& r : rows) {
            if (r.list == list && r.idx == idx - 3) break;
            if (r.else_line || r.node().k != ScnNode::CMD) continue;
            const ScriptAtom& a = E.scn_atoms[r.node().atom];
            if (a.kind == ScriptAtom::OP && a.b.size() >= 4 && a.b[0] == 0x22) before = {a.b[1], a.b[2]};
        }
        for (int j : scn_chance_lines(E.scn_atoms, *list, idx, before)) more.push_back(akey(E.scn_atoms[(*list)[j].atom]));
    }
    if (pc) *pc = p;
    return more;
}

// 02.11.2026 (4.2 rest, b2b fixes; scn_block_add's, also for a pasted chance block): a chance block at list[pos..last] (its If at
// last) makes its random number on "With global 0" - a later line of the event that acts on the object picked before the block
// (before another "With") gets that object picked again right after the If
void chance_repick(RoomEdit& E, std::vector<ScnNode>& nodes, std::vector<ScnNode>* list, int pos, int last) {
    std::vector<Row> rows;
    rows_of(E, nodes, 0, rows);
    int sc = 0, sn = 0, j = -1;
    std::pair<int, int> before(0, 0);
    bool need = false;
    for (int i = 0; i < (int)rows.size() && !need; i++) {
        const Row& r = rows[i];
        if (r.else_line) continue;
        const ScnNode& n = r.node();
        if (j < 0 && r.list == list && r.idx == pos) before = {sc, sn};
        if (j < 0 && r.list == list && r.idx == last) { j = i; continue; }
        if (n.k == ScnNode::CMD) {
            const ScriptAtom& a = E.scn_atoms[n.atom];
            const bool sel = a.kind == ScriptAtom::OP && a.b.size() >= 4 && a.b[0] == 0x22;
            if (j >= 0 && sel) break;
            const ScnOp* o = scn_op(a);
            if (j >= 0 && o && o->needs_object) need = true;
            if (sel) { sc = a.b[1]; sn = a.b[2]; }
        } else if (j >= 0 && n.k == ScnNode::IF) {
            for (int c : n.cond) {
                const ScnOp* o = scn_op(E.scn_atoms[c]);
                need = need || (o && o->needs_object);
            }
        }
    }
    if (need && before != std::make_pair(1, 0)) {
        ScriptAtom a;
        a.kind = ScriptAtom::OP;
        a.b = {0x22, (uint8_t)before.first, (uint8_t)before.second, 0};
        a.nid = script_next_nid(E.scn_atoms);
        E.scn_atoms.push_back(std::move(a));
        ScnNode s;
        s.atom = (int)E.scn_atoms.size() - 1;
        list->insert(list->begin() + last + 1, s);
    }
}

// the node that holds a list (to move out of it), with the list it is in
bool parent_of(std::vector<ScnNode>& ns, const std::vector<ScnNode>* child, std::vector<ScnNode>*& plist, int& pidx) {
    for (int i = 0; i < (int)ns.size(); i++) {
        ScnNode& n = ns[i];
        if (&n.a == child || &n.b == child) { plist = &ns; pidx = i; return true; }
        if (parent_of(n.a, child, plist, pidx) || parent_of(n.b, child, plist, pidx)) return true;
    }
    return false;
}

// 01.11.2026: to the grid of the view's step (snap_corner: 10, 100 or 500 mm)
int16_t snap_step(float v, int step) { return (int16_t)manip_snap(v, step); }   // 02.11.2026 (S1.2): manip.h's grid

// 01.11.2026 (player: "Ctrl+C, Ctrl+V ... the standard commands of any editor"): lines of a script on the clipboard - their
// atoms as JSON (the bytes in hex, the references with their targets), the tree of the line by the atoms' places in that list
int nib(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

std::string hex_of(const Bytes& b) {
    std::string s;
    for (uint8_t v : b) s += strfmt("%02X", v);
    return s;
}

bool bytes_of(const std::string& s, Bytes& b) {
    b.clear();
    if (s.size() % 2 || s.size() > 131072) return false;
    for (size_t i = 0; i < s.size(); i += 2) {
        const int h = nib(s[i]), l = nib(s[i + 1]);
        if (h < 0 || l < 0) return false;
        b.push_back((uint8_t)(h * 16 + l));
    }
    return true;
}

json atom_to_json(const ScriptAtom& a) {
    json syms = json::array();
    for (const ScriptSym& y : a.syms) syms.push_back(json::array({y.at, (int)y.type, y.target, y.tnew}));
    json j = {{"k", (int)a.kind}, {"old", a.old}, {"len", a.old_len}, {"nid", a.nid}, {"b", hex_of(a.b)}, {"tf", a.text_from},
              {"syms", syms}, {"sub", a.sub}};
    if (!a.from.empty()) j["from"] = a.from;
    return j;
}

// a wrong value throws (the caller catches)
bool atom_from_json(const json& j, ScriptAtom& a) {
    const int k = j.at("k").get<int>();
    if (k < 0 || k > ScriptAtom::STRING || !bytes_of(j.at("b").get<std::string>(), a.b)) return false;
    a.kind = (ScriptAtom::Kind)k;
    a.old = j.at("old").get<int64_t>();
    a.old_len = j.at("len").get<uint32_t>();
    a.nid = j.at("nid").get<int>();
    a.text_from = j.at("tf").get<uint32_t>();
    a.sub = j.at("sub").get<int>();
    a.from = j.count("from") ? j["from"].get<std::string>() : std::string();
    a.syms.clear();
    for (const json& y : j.at("syms")) {
        ScriptSym s;
        s.at = y.at(0).get<int>();
        s.type = (uint8_t)y.at(1).get<int>();
        s.target = y.at(2).get<uint32_t>();
        s.tnew = y.at(3).get<int>();
        if (s.at < 0 || s.type > 2 || s.at + (s.type == 2 ? 4 : 2) > (int)a.b.size()) return false;
        a.syms.push_back(s);
    }
    return true;
}

json node_to_json(const ScnNode& n, const std::map<int, int>& loc) {
    auto li = [&](int g) { auto it = loc.find(g); return it == loc.end() ? -1 : it->second; };
    json c = json::array(), A = json::array(), B = json::array();
    for (int x : n.cond) c.push_back(li(x));
    for (auto& x : n.a) A.push_back(node_to_json(x, loc));
    for (auto& x : n.b) B.push_back(node_to_json(x, loc));
    json j = {{"k", (int)n.k}, {"a", li(n.atom)}, {"a2", li(n.atom2)}, {"cond", c}, {"A", A}, {"B", B}};
    return j;
}

// glob: the places of the clipboard's atoms in the atom list (its index -> the list's); false - an index out of range
bool node_from_json(const json& j, const std::vector<int>& glob, ScnNode& n, int depth = 0) {
    auto gi = [&](const json& v, bool opt, int& out) {
        const int l = v.get<int>();
        if (l < 0) { out = -1; return opt; }
        if (l >= (int)glob.size()) return false;
        out = glob[l];
        return true;
    };
    const int k = j.at("k").get<int>();
    if (depth > 64 || k < ScnNode::CMD || k > ScnNode::LOOP) return false;
    n = ScnNode();
    n.k = (ScnNode::Kind)k;
    if (!gi(j.at("a"), false, n.atom) || !gi(j.at("a2"), true, n.atom2)) return false;
    for (const json& c : j.at("cond")) {
        int g = -1;
        if (!gi(c, false, g)) return false;
        n.cond.push_back(g);
    }
    for (const json& c : j.at("A")) {
        n.a.emplace_back();
        if (!node_from_json(c, glob, n.a.back(), depth + 1)) return false;
    }
    for (const json& c : j.at("B")) {
        n.b.emplace_back();
        if (!node_from_json(c, glob, n.b.back(), depth + 1)) return false;
    }
    return true;
}

// the atom of `atoms` a reference points at (a new one by its number, one of the game by its place); -1 - none of them
int sym_target(const std::vector<ScriptAtom>& atoms, const ScriptSym& y) {
    for (int i = 0; i < (int)atoms.size(); i++)
        if (y.tnew >= 0 ? atoms[i].nid == y.tnew : atoms[i].old >= 0 && (uint32_t)atoms[i].old == y.target) return i;
    return -1;
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): the ready blocks of "+ Add" (scn_scenes.h) by their names in the interface
const char* blk_label(int kind) {
    switch (kind) {
    case BLK_WAIT: return T("Wait", "Ждать");
    case BLK_FLAG_SET: return T("Set flag", "Поднять флаг");
    case BLK_FLAG_CLEAR: return T("Clear flag", "Снять флаг");
    case BLK_MESSAGE: return T("Message", "Сообщение");
    case BLK_ITEM_GIVE: return T("Give item", "Дать предмет");
    case BLK_ITEM_TAKE: return T("Take item", "Забрать предмет");
    case BLK_CAMERA: return T("Camera shot", "Кадр камеры");
    case BLK_CHANCE: return T("With chance", "С шансом");
    case BLK_MUSIC: return T("Room music", "Музыка комнаты");   // 02.11.2026 (4.2 rest, 17f)
    }
    return "";
}

// 02.11.2026 (4.2 rest, 17f): a room file's code as the game's lines hold it (stage << 8 | room: ST10A - 0x10A); -1 - not a room
int room_code_of(const DiscFile& f) {
    if (f.stem.size() != 5 || f.stem.compare(0, 2, "ST") != 0 || !isxdigit((unsigned char)f.stem[2]) || !isxdigit((unsigned char)f.stem[3]) ||
        !isxdigit((unsigned char)f.stem[4]))
        return -1;
    return (int)strtol(f.stem.c_str() + 2, nullptr, 16);
}

// the texts a message block offers: the ones the room's messages, message zones and examine zones show, each once
std::vector<ScriptSym> blk_texts(const std::vector<ScriptAtom>& at) {
    std::vector<ScriptSym> out;
    std::set<std::string> seen;
    for (const ScriptAtom& a : at) {
        if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
        const int f = a.b[0] == 0x21 ? 4 : a.b[0] == 0x28 && a.b[2] == 1 ? 28 : a.b[0] == 0x28 && a.b[2] == 7 ? 40 : -1;
        for (const ScriptSym& y : a.syms)
            if (f >= 0 && y.at == f && y.type == 2 && seen.insert(y.tnew >= 0 ? strfmt("#%d", y.tnew) : strfmt("@%X", y.target)).second)
                out.push_back(y);
    }
    return out;
}

// 02.11.2026 (b2 fixes, finding 25): the lines are English templates (scn_ops.cpp) - a name put into one is English as well (the
// modder's own names as typed)
template <class F>
std::string in_english(F&& f) {
    const int keep = g_lang;
    g_lang = LANG_EN;
    std::string s = f();
    g_lang = keep;
    return s;
}

// 02.11.2026 (b2 fixes, finding 12): a place in the room among a line's xyz fields - the one position field shows it and the line
// says it in metres; a speed or a spin stays numbers
bool scn_place_field(const char* name) {
    static const char* places[] = {"place", "point", "target", "eye", "camera target", "camera eye"};
    for (const char* pn : places)
        if (strcmp(name, pn) == 0) return true;
    return false;
}

// a new flag block's flag until another is picked: a lasting signal of the room no line of it uses (10.12.2026, S121: flag bank 3,
// bits 63 .. 32 as the enemy scenes take theirs - scn_scenes.cpp room_signal_free; before it the first bit 0..255 no flag line
// tested or set: a signal of one tick in the game, often the done flag of a move, past the bank's 64 bits when 0..63 were taken);
// -1 - every one taken
int blk_free_signal(const std::vector<ScriptAtom>& at) {
    const int b = room_signal_free(at);
    return b < 0 ? -1 : 3000 + b;
}

// the items a block gives or takes: the ones the game holds as a flag - the program's item table says so (CLI itemtable: a = 1,
// the bit of flag bank 11 in b - the item's own number, the same bit for a second record of one item), each bit once, in the
// table's order. Ammo, healing, weapons, plugs and the DDK discs are counted (a = 0): no script of the game sets them
struct BlkItem { int id = 0, bit = 0; };
std::vector<BlkItem> blk_items() {   // read each time (112 records of the loaded exe): another image brings its own table
    std::vector<BlkItem> v;
    std::set<int> bits;
    const json t = exe_items_json();
    if (t.contains("items"))
        for (const json& e : t["items"]) {
            const int id = e.value("id", 0), a = e.value("a", 0), b = e.value("b", 0);
            if (a == 1 && b > 0 && b < 256 && !e.value("name", std::string()).empty() && bits.insert(b).second) v.push_back({id, b});
        }
    return v;
}

// an item by the flag bit it is held by (its name, else the bit)
std::string blk_item_title(const std::vector<BlkItem>& items, int bit) {
    for (const BlkItem& it : items)
        if (it.bit == bit) return item_name(it.id);
    return strfmt(T("Item flag %d", "Флаг предмета %d"), bit);
}

// a fixed camera of the game (an eye and a target, as the 3D view's camera corner takes them): the form's preview looks through it
bool blk_fixed_cam(const CameraRec& r) {
    const uint8_t* p = r.raw;
    return p[0] == 1 && (s16(p + 52) != s16(p + 44) || s16(p + 54) != s16(p + 46) || s16(p + 56) != s16(p + 48));
}

}  // namespace

// 02.11.2026 (4.2 rest, F16): a field's label under a line in the UI's language - the names of scn_ops.cpp stay English in the
// lines, the templates and the CLI (and every rule that goes by a name: scn_place_field, "mode", "from room"). 02.11.2026 (b2b
// fixes): each label a word of its own (op, action; id, number; set, state were one word each); a room piece is "кусок"
const char* scn_label(const char* en) {
    static const char* const tr[][2] = {
        {"accel", "ускорение"}, {"action", "действие"}, {"actor", "актёр"}, {"ai", "ИИ"}, {"area", "область"}, {"areas", "области"},
        {"attach", "крепление"}, {"attach to", "к чему"}, {"bank", "банк"}, {"blend frames", "кадры смешивания"}, {"box", "ящик"},
        {"camera eye", "глаз камеры"}, {"camera shot", "кадр камеры"}, {"camera target", "цель камеры"}, {"card", "карта"},
        {"chance", "шанс"}, {"channel", "канал"}, {"clip", "реплика"}, {"colour", "цвет"}, {"count", "количество"},
        {"death flag", "флаг смерти"}, {"depth", "глубина"}, {"direction", "направление"}, {"distance step", "шаг расстояния"},
        {"done flag", "флаг готовности"}, {"door scene", "сцена двери"}, {"eye", "глаз"}, {"eye accel", "ускорение глаза"},
        {"eye heading", "курс глаза"}, {"eye speed", "скорость глаза"}, {"eye speed (0 = cut)", "скорость глаза (0 = склейка)"},
        {"eye turn", "поворот глаза"}, {"field", "поле"}, {"flag", "флаг"}, {"flags", "флаги"}, {"floor", "пол"}, {"foot", "нога"},
        {"frames", "кадры"}, {"from", "из"}, {"from field", "из поля"}, {"from frame", "с кадра"}, {"from number", "из номера"},
        {"from room", "из комнаты"}, {"glide (mode 0) / camera (mode 9)", "плавность (режим 0) / камера (режим 9)"}, {"group", "группа"},
        {"hidden", "тайник"}, {"hp", "здоровье"}, {"id", "код"}, {"item", "предмет"}, {"kind", "вид"}, {"light", "свет"},
        {"list", "список"}, {"lock", "замок"}, {"mask", "маска"}, {"material", "материал"}, {"max distance", "предел расстояния"},
        {"mode", "режим"}, {"model", "модель"}, {"model piece", "кусок модели"}, {"motion", "движение"}, {"motions", "движения"},
        {"music", "музыка"}, {"needs flag 0/", "нужен флаг 0/"}, {"number", "номер"}, {"object", "объект"}, {"on", "включение"},
        {"op", "операция"}, {"operand", "операнд"}, {"order", "порядок"}, {"pan (64 = middle)", "панорама (64 = середина)"},
        {"param", "параметр"}, {"param 2", "параметр 2"}, {"param 4", "параметр 4"}, {"param 5", "параметр 5"}, {"param 6", "параметр 6"},
        {"param 7", "параметр 7"}, {"parent", "родитель"}, {"pattern", "шаблон"}, {"pause", "пауза"}, {"pickup", "подбор"},
        {"piece", "кусок"}, {"pitch step", "шаг наклона"}, {"place", "место"}, {"places", "места"}, {"plugs", "штекеры"},
        {"point", "точка"}, {"points", "точки"}, {"quad", "четырёхугольник"}, {"roll", "крен"}, {"room", "комната"},
        {"save prompt", "вопрос о сохранении"}, {"scene sub", "подпрограмма сцены"}, {"set", "переключатель"}, {"shift", "сдвиг"},
        {"slot", "слот"}, {"sort", "сортировка"}, {"speed", "скорость"}, {"speed sideways", "скорость вбок"}, {"spin", "вращение"},
        {"stage", "этап"}, {"state", "состояние"}, {"step", "шаг"}, {"sub", "подпрограмма"}, {"taken flag", "флаг «взят»"},
        {"target", "цель"}, {"target accel", "ускорение цели"}, {"target heading", "курс цели"}, {"target speed", "скорость цели"},
        {"target speed (0 = cut)", "скорость цели (0 = склейка)"}, {"target turn", "поворот цели"}, {"text", "текст"}, {"tilt", "наклон"},
        {"turn", "поворот"}, {"type", "тип"}, {"unlock flag", "флаг отпирания"}, {"value", "значение"}, {"var", "переменная"},
        {"variant", "вариант"}, {"visible", "видимость"}, {"volume", "громкость"}, {"wall", "стена"}, {"what", "что"},
        {"which", "какая"}, {"yaw step", "шаг поворота"}, {"zone", "зона"}};
    for (auto& p : tr)
        if (!strcmp(p[0], en)) return T(p[0], p[1]);
    return en;
}

// ---------------------------------------------------------------- model
bool App::scenario_sync(Loaded& L) {
    RoomEdit& E = L.ed;
    if (!E.scn_im_ok) {
        std::string err;
        if (!script_decompose(L.c.blocks[L.c.room_block].data, L.c.room, E.scn_im, err)) { E.scn_err = err; return false; }
        E.scn_im_ok = true;
    }
    if (E.scn_from == E.script && (!E.scn_atoms.empty() || !E.scn_err.empty())) return E.scn_err.empty();
    std::vector<ScriptAtom> atoms;
    std::string err;
    E.scn_from = E.script;
    if (!script_from_text(E.scn_im, E.script, atoms, err)) {
        E.scn_err = err;
        E.scn_atoms.clear();
        E.scn = Scenario();
        return false;
    }
    E.scn_atoms = std::move(atoms);
    E.scn = scn_parse(E.scn_im, E.scn_atoms);
    E.scn_err.clear();
    scenario_refresh(L);
    scenario_view_sync(L);
    return true;
}

// 02.11.2026 (4.2 rest, F16): the subroutines by what starts them - one naming for the Script view (its list, the Sub combos, the
// lines) and the pieces panel. The Script view's model when it is in step with the text, else the text itself (script.txt:
// "sub N", then "@XXXX" / "#N" lines with the bytes) - a studio scene's name only from the model.
// 09.12.2026 (S115, the main session from the player: "rename the subroutines and the rest that is unclear into normal names?
// Yes"): scn_routine_names (scenario.h) - ui: the lists' names (a run zone's "Zone 9: Regina enters", else by what starts it:
// "Event 14 (started by Room start)", "Event 13 (part of Zone 9: Regina enters)"), else the names the lines say a routine by
// ("Room start", "Camera N", "Event N": a zone's line says its zone already). 10.12.2026 (S117, the player: "all in English. It
// must be"): in English, whatever the UI's language
std::map<int, std::string> App::sub_titles(Loaded& L, bool ui) {
    RoomEdit& E = L.ed;
    std::set<int> cam;
    for (size_t k = 0; k < L.c.room.cameras.size(); k++) cam.insert(L.c.room.cameras[k].raw[2]);
    const bool model = E.scn_im_ok && E.scn_from == E.script && E.scn_err.empty() && !E.scn_atoms.empty();
    std::map<int, std::string> t;
    if (model) {
        t = scn_routine_names(E.scn_atoms, (int)script_dir_atoms(E.scn_im, E.scn_atoms).size(), cam, ui);
    } else {   // the text's commands, each in the routine of the "sub N" over it; a reference (->@XXXX 2 bytes, $@XXXX 4) as zeros
        std::vector<ScriptAtom> at;
        int n = 0, cur = -1;
        std::istringstream all(E.script);
        std::string line;
        while (std::getline(all, line)) {
            std::istringstream ss(line.substr(0, line.find(';')));
            std::string tok;
            if (!(ss >> tok)) continue;
            int k = -1;
            if (tok == "sub" && ss >> k) {
                n = std::max(n, k + 1);
                cur = k;
                continue;
            }
            if (tok[0] != '@' && tok[0] != '#') continue;
            ScriptAtom a;
            a.kind = ScriptAtom::OP;
            a.sub = cur;
            while (ss >> tok) {
                if (tok.size() == 2 && isxdigit((unsigned char)tok[0]) && isxdigit((unsigned char)tok[1])) a.b.push_back((uint8_t)strtol(tok.c_str(), nullptr, 16));
                else if (tok.rfind("->", 0) == 0) a.b.insert(a.b.end(), 2, 0);
                else if (tok[0] == '$') a.b.insert(a.b.end(), 4, 0);
                else break;
            }
            at.push_back(std::move(a));
        }
        t = scn_routine_names(at, n, cam, ui);
    }
    if (model)
        for (auto& g : E.scn.regions) {   // 14.10.2026: an event that is a studio scene - by its name
            if (g.subs.empty()) continue;
            for (auto& nd : g.nodes) {
                ScnScene sc;
                if (!scn_scene_detect(E.scn_atoms, nd, sc)) continue;
                const std::string sn = !ui ? std::string(scn_scene_name(sc.kind))
                                       : sc.kind == SCENE_LEAP_IN ? T("Raptor leaps in (window scene)", "Раптор запрыгивает (сцена окна)")
                                                                  : T("Raptor comes in (door scene)", "Раптор входит (сцена двери)");
                for (int k : g.subs) t[k] = sn;
                break;
            }
        }
    return t;
}

bool App::scenario_commit(Loaded& L) {
    RoomEdit& E = L.ed;
    if (E.script_newer) {   // 01.11.2026 (review): a newer Studio's script.txt - this one would write it wrong
        E.msg = T("Not applied: script.txt is from a newer Studio", "Не применено: script.txt из более новой студии");
        E.scn_from.clear();
        scenario_sync(L);
        return false;
    }
    scn_scenes_fix(E.scn, E.scn_atoms);   // 14.10.2026: inside a scene block the copies of the raptor's place follow it
    std::vector<ScriptAtom> atoms = E.scn_atoms;
    std::string err;
    Bytes sec;
    if (!scn_flatten(E.scn, atoms, err) || !script_assemble(E.scn_im, atoms, sec, err)) {
        E.msg = "Not applied: " + err;
        E.scn_from.clear();   // back to the text as it was
        scenario_sync(L);
        return false;
    }
    E.scn_atoms = std::move(atoms);
    E.scn = scn_parse(E.scn_im, E.scn_atoms);
    E.script = script_atoms_text(E.scn_im, E.scn_atoms, L.c.file->stem);
    E.scn_from = E.script;
    E.dirty_script = E.script != E.script_orig;
    E.msg.clear();
    scenario_refresh(L);
    scenario_view_sync(L);
    return true;
}

// the enemy models and the item models of the view where the scenario puts them. The rule is the one of the build: a command
// that differs from the game's wins over the placement panel (its values come back when the command is as in the game)
void App::scenario_view_sync(Loaded& L) {
    RoomEdit& E = L.ed;
    bool remesh = false;
    std::set<int64_t> seen;
    for (const ScriptAtom& a : E.scn_atoms) {
        if (a.kind != ScriptAtom::OP || a.old < 0 || a.b.size() < 16 || (a.b[0] != 0x20 && a.b[0] != 0x5B)) continue;
        const int i = E.scn_im.find((uint32_t)a.old);
        if (i < 0 || E.scn_im.atoms[i].b == a.b) continue;
        const int at = a.b[0] == 0x20 ? 8 : 4, rt = a.b[0] == 0x20 ? 14 : 10;
        const std::string op = strfmt("%02X", a.b[0]);
        for (json& e : E.enemies) {
            if (e.value("offset", -1) != a.old || e.value("op", std::string()) != op || !e.count("x")) continue;
            if (!E.scn_mirror.count(a.old)) E.scn_mirror[a.old] = {{"x", e["x"]}, {"y", e.value("y", 0)}, {"z", e["z"]}, {"rotation", e.value("rotation", 0)}};
            const int x = (int16_t)le16(&a.b[at]), y = (int16_t)le16(&a.b[at + 2]), z = (int16_t)le16(&a.b[at + 4]), r = (int16_t)le16(&a.b[rt]);
            if (e["x"] != x || e.value("y", 0) != y || e["z"] != z || e.value("rotation", 0) != r) {
                e["x"] = x; e["y"] = y; e["z"] = z; e["rotation"] = r;
                remesh = true;
            }
            seen.insert(a.old);
        }
    }
    for (auto it = E.scn_mirror.begin(); it != E.scn_mirror.end();) {   // back as in the game: the panel's values again
        if (seen.count(it->first)) { ++it; continue; }
        for (json& e : E.enemies)
            if (e.value("offset", -1) == it->first)
                for (auto& kv : it->second.items()) e[kv.key()] = kv.value();
        it = E.scn_mirror.erase(it);
        remesh = true;
    }
    std::string sig;   // item models are placed from the script text: rebuilt when an item zone changed
    for (const ScriptAtom& a : E.scn_atoms)
        if (a.kind == ScriptAtom::OP && a.b.size() >= 36 && a.b[0] == 0x28 && a.b[2] == 4) {
            sig += akey(a);
            for (uint8_t v : a.b) sig += (char)v;
        }
    if (sig != E.scn_view_sig) { remesh = remesh || !E.scn_view_sig.empty(); E.scn_view_sig = sig; }
    if (remesh && sel_.k == K_SCRIPT && L.c.file == sel_.f && !scn_paged_) room_mesh(L, true);   // (S125) paging: the run's room
}

// markers of the shown event: enemies, zones and the other places of its commands (the picked one white)
// 01.11.2026 (review): why a new command does not fit - every task slot or zone number is taken (it shared the last one and
// said so after; Enemies and Items turn their adds over a limit off the same way)
static const char* scn_full_why(const std::vector<ScriptAtom>& at, const ScnOp& o) {
    const ScriptAtom t = scn_new_atom(o);
    if (t.b.size() < 3 || (t.b[0] != 0x01 && t.b[0] != 0x28)) return nullptr;
    std::set<int> slots = {0, 9}, zones;
    for (auto& x : at) {
        if (x.kind != ScriptAtom::OP || x.b.size() < 4) continue;
        if (x.b[0] == 0x01) slots.insert(x.b[1]);
        if (x.b[0] == 0x28) {
            zones.insert(x.b[1]);
            if (x.b[2] == 3 && x.b.size() >= 29) slots.insert(x.b[28]);
        }
    }
    bool slot = false, zone = false;
    for (int k = 1; k <= 8; k++) slot = slot || !slots.count(k);
    for (int k = 0; k < 28; k++) zone = zone || !zones.count(k);
    if (t.b[0] == 0x28 && !zone) return T("All 28 zone numbers are taken: remove a zone first", "Все 28 номеров зон заняты: сначала убери зону");
    if ((t.b[0] == 0x01 || t.b[2] == 3) && !slot)
        return T("Every task slot (1-8) is taken: free one first", "Все слоты задач (1-8) заняты: сначала освободи один");
    return nullptr;
}

// 08.11.2026 (S22d, PLAN_43 S8): the Script's commands that have a place, as a view's menu adds them at its point - by categories
// with Enemy appears (kind -1: the Script view's own menu, and Script line of the other pages' menus), or the ones of a group of the
// Room tab (3 doors, 4 zones, 5 lights, 6 effects and sounds, 7 event shots). here: the Script page's menu (its panel adds them, as
// before); else the Script page is asked (room_add_): the line goes to the top of Room start, the page opens with it picked
void App::scn_add_items(Loaded& L, int kind, const float at[3], bool on_floor, bool here) {
    if (!scenario_sync(L)) {
        ImGui::TextDisabled("%s", "The room's script does not read: fix it in Script (Text)");
        return;
    }
    RoomEdit& E = L.ed;
    auto fits = [&](const ScnOp& o) {
        const ScriptAtom t = scn_new_atom(o);
        if (scn_quad_at(t) < 0 && scn_points(t).empty()) return false;
        if (kind < 0) return true;
        const int op = t.b.empty() ? -1 : t.b[0];
        if (kind == 3) return door_line(t);
        if (kind == 4) return scn_quad_at(t) >= 0 && t.b.size() > 2 && t.b[2] >= 1 && t.b[2] <= 11 && t.b[2] != 4;
        if (kind == 5) return op == 0x5F;
        if (kind == 6) return op == 0x42 || op == 0x55;
        return op == 0x2E || op == 0x4C;
    };
    auto pick = [&](const ScnOp* o, int scene) {
        if (here) {   // the Script page: its panel adds it at the point (scn_click_ is the menu's point)
            scn_page_back_ = K_NONE;   // (S187, the review) its own: no page to go back to
            for (int k = 0; k < 3; k++) scn_click_[k] = at[k];
            add_floor_ = on_floor;
            if (o) scn_here_op_ = o;
            else scn_here_scene_ = scene;
            scn_click_on_ = true;
            return;
        }
        RoomAdd a;
        a.k = K_SCRIPT;
        a.what = o ? 3 : 4;
        a.op = o;
        a.id = scene;
        for (int k = 0; k < 3; k++) a.at[k] = at[k];
        a.floor = on_floor;
        room_add_ask(L, a);
    };
    auto op_line = [&](const ScnOp* o) {
        const char* why = scn_full_why(E.scn_atoms, *o);   // over a limit - off, with why
        if (ImGui::MenuItem(o->name, nullptr, false, !why)) pick(o, -1);
        if (why && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why);
    };
    if (!here) {   // where it goes
        bool rs = false;
        for (const ScnRegion& r : E.scn.regions)
            for (int k : r.subs) rs = rs || k == 0;
        ImGui::TextDisabled("%s", rs ? "To the top of Room start" : "To the top of the event Script shows");
    }
    if (kind >= 0) {
        for (int c = SC_FLOW; c < SC_COUNT; c++)
            for (const ScnOp* o : scn_ops_of((ScnCat)c))
                if (c != SC_COND && fits(*o)) op_line(o);
        return;
    }
    for (int c = SC_FLOW; c < SC_COUNT; c++) {   // the commands that have a place (a zone - around the point)
        if (c == SC_COND) continue;
        std::vector<const ScnOp*> ops;
        for (const ScnOp* o : scn_ops_of((ScnCat)c))
            if (fits(*o)) ops.push_back(o);
        if (ops.empty() || !ImGui::BeginMenu(scn_cat_name(c))) continue;
        for (const ScnOp* o : ops) op_line(o);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu(T("Enemy appears", "Появление врага"))) {
        const bool ready = lib_.ready.load();
        for (int k = 0; k < SCENE_COUNT; k++) {
            ScnScene probe;
            std::string why;
            const bool ok = scn_scene_defaults(E.scn_atoms, k, probe, why, at);
            if (ImGui::MenuItem(k == SCENE_LEAP_IN ? "Raptor leaps in here" : "Raptor comes in through the nearest door", nullptr, false, ok && ready))
                pick(nullptr, k);
            if ((!ok || !ready) && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", !ok ? why.c_str() : T("The game's raptors are still being read - a moment", "Рапторы игры ещё читаются - минуту"));
        }
        ImGui::EndMenu();
    }
}


void App::scenario_refresh(Loaded& L) {
    // 08.11.2026 (S22a): the Script view's lines only on its page (the Room tab reads the script on every page: its sync must not
    // draw the Script's marks over another page's)
    if (!(sel_.k == K_SCRIPT && sel_.f == L.c.file)) return;
    RoomEdit& E = L.ed;
    std::vector<float> lines;
    if (scn_paged_ && scr_on_ && scr_.f == L.c.file) lines = disp_lines_;   // 13.12.2026 (S125): paging through - the run's room's own
    if (E.scn_ev < 0 || E.scn_ev >= (int)E.scn.regions.size()) { v3d_.set_lines(lines); return; }
    // 13.12.2026 (S125, the player: "the points where to come, where to turn are not marked apart from the cameras' points, the
    // objects'... by colour at least"; "I must go into it, pick something in it, so that the points show"): the marks of every
    // event the game starts at once - the one shown lit, the others dim (a click on one opens its event); a point by what it is:
    // where an actor walks or looks - lime, a camera's eye and target - blue (the line it looks along too), the others (a place,
    // a sound, a light) - cyan; the picked one white, the one under the mouse yellow; the actors' marks by role as before
    std::vector<int> ids;
    for (auto& n : E.scn.regions[E.scn_ev].nodes) atoms_of(n, ids);
    const std::set<int> cur(ids.begin(), ids.end());
    std::set<int> hidden;
    std::map<int, std::vector<ScnPoint>> spts;
    for (int g = 0; g < (int)E.scn.regions.size(); g++) {
        if (g != E.scn_ev && E.scn.regions[g].subs.empty()) continue;
        if (g != E.scn_ev)
            for (auto& n : E.scn.regions[g].nodes) atoms_of(n, ids);
        scene_marks(E, E.scn.regions[g].nodes, hidden, spts);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    json en = json::array(), zo = json::array(), en2 = json::array(), zo2 = json::array();
    std::vector<int> en_roles, zo_kinds, en2_roles, zo2_kinds;   // 01.11.2026: the colour of each actor's mark (role_color), of each zone
    int sel_en = -1, sel_zo = -1, hov_en = -1, hov_zo = -1;
    std::vector<float> ln_dim;   // (S125) the other events' lines: at under half their colour, after the lit ones
    for (int i : ids) {
        const ScriptAtom& a = E.scn_atoms[i];
        if (a.kind != ScriptAtom::OP || a.b.empty() || hidden.count(i)) continue;
        const bool picked = akey(a) == E.scn_sel;
        const bool hot = !picked && akey(a) == scn_hov_key_;   // 01.11.2026 (review): under the mouse
        const bool scene = spts.count(i) > 0;
        const bool lit = picked || hot || cur.count(i) > 0;
        std::vector<float>& ln_out = lit ? lines : ln_dim;
        auto seg = [&](float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b) {
            ln_out.insert(ln_out.end(), {x0, y0, z0, r, g, b, x1, y1, z1, r, g, b});
        };
        if (scn_quad_at(a) >= 0) {
            json q = json::array();
            for (int k = 0; k < 4; k++) q.push_back({(int)(int16_t)le16(&a.b[4 + k * 4]), (int)(int16_t)le16(&a.b[6 + k * 4])});
            if (picked) sel_zo = (int)zo.size();
            if (hot) hov_zo = (int)zo.size();
            (lit ? zo : zo2).push_back({{"zone", q}, {"floor", (int)a.b[22]}});
            (lit ? zo_kinds : zo2_kinds).push_back(a.b[2] == 0 ? 1 : a.b[2] == 4 || a.b[2] == 8 ? 2 : 0);   // a door, an item or a box, others
        }
        const std::vector<ScnPoint> pts = scene ? spts[i] : scn_points(a);
        float prev[3] = {0, 0, 0};
        for (size_t k = 0; k < pts.size(); k++) {
            const ScnPoint& p = pts[k];
            const ScriptAtom& h = p.atom >= 0 ? E.scn_atoms[p.atom] : a;   // a scene's points are in its lines
            const float x = (int16_t)le16(&h.b[p.at]), y = (int16_t)le16(&h.b[p.at + 2]), z = (int16_t)le16(&h.b[p.at + 4]);
            if (p.turn_at >= 0) {   // an actor stands there: the enemy marker (pole, ring, where it looks)
                if (picked) sel_en = (int)en.size();
                if (hot) hov_en = (int)en.size();
                (lit ? en : en2).push_back({{"x", (int)x}, {"y", (int)y}, {"z", (int)z}, {"rotation", (int)(int16_t)le16(&h.b[p.turn_at])}});
                // by role, as enemy_role without the catalog: a person (kind 1), a scene's actor (a scene, the AI bit 0x80,
                // a character command of a scene), an enemy
                const bool actor_op = h.b[0] == 0x20 || h.b[0] == 0x59 || h.b[0] == 0x5B;
                (lit ? en_roles : en2_roles)
                    .push_back(actor_op && h.b.size() > 2 && h.b[2] == 1 ? 1
                               : scene || !actor_op || (h.b[0] == 0x20 && h.b.size() > 5 && (h.b[5] & 0x80)) ? 2 : 0);
            } else {   // a point: a cross and a short pole - (S125) by what it is; white picked, yellow under the mouse
                const bool pt_walk = h.b[0] == 0x3A || h.b[0] == 0x3D || h.b[0] == 0x5A;   // where an actor walks to, looks at
                const bool pt_cam = h.b[0] == 0x2E || h.b[0] == 0x4C || h.b[0] == 0x5B;    // a camera's eye, its target
                float r = pt_walk ? 0.55f : pt_cam ? 0.35f : 0.3f, g = pt_walk ? 1.0f : pt_cam ? 0.5f : 0.9f, b = pt_walk ? 0.3f : pt_cam ? 1.0f : 0.95f;
                if (picked) r = g = b = 1.0f;
                else if (hot) {
                    r = 1.0f;
                    g = 0.86f;
                    b = 0.27f;
                }
                seg(x - 250, y, z, x + 250, y, z, r, g, b);
                seg(x, y, z - 250, x, y, z + 250, r, g, b);
                seg(x, y, z, x, y - 600, z, r, g, b);
            }
            // eye and target of a camera: the line it looks along ((S125) bluish, as its points)
            if (k > 0 && (a.b[0] == 0x2E || a.b[0] == 0x4C || (a.b[0] == 0x5B && k == 2) || (scene && p.atom == pts[k - 1].atom)))
                seg(prev[0], prev[1], prev[2], x, y, z, 0.3f, 0.4f, 0.75f);
            prev[0] = x; prev[1] = y; prev[2] = z;
        }
    }
    placement_overlay_sel(en, 0, sel_en, lines, &en_roles, hov_en);
    placement_overlay_sel(zo, 3, sel_zo, lines, &zo_kinds, hov_zo);
    placement_overlay_sel(en2, 0, -1, ln_dim, &en2_roles, -1);   // (S125) the other events' marks, dim
    placement_overlay_sel(zo2, 3, -1, ln_dim, &zo2_kinds, -1);
    for (size_t k = 0; k + 5 < ln_dim.size(); k += 6)
        for (size_t ch = 3; ch < 6; ch++) ln_dim[k + ch] *= 0.45f;
    lines.insert(lines.end(), ln_dim.begin(), ln_dim.end());
    v3d_.set_lines(lines);
    scn_hov_drawn_ = scn_hov_key_;
}

// 01.11.2026 (review UX7): the line of a key picked in the event that has it (the holders of the actor slots, the steps of
// the history); false - no event has it
// 02.11.2026 (4.2 rest, b2b_wording, finding 24): the number in Texts (texts.json; All texts "ROOM/N") of the game's text a text
// field points at: the room's text that starts there (a text of the game that starts in data too), else as the line's form finds
// it (its text atom, after the codes of the window); -1: a new text, or one Texts does not list
static int sym_text_index(const Loaded& L, const std::vector<ScriptAtom>& atoms, const ScriptSym& sy) {
    if (sy.tnew >= 0) return -1;
    for (size_t k = 0; k < L.c.room.strings.size(); k++)
        if (L.c.room.strings[k].off - L.c.room.script_off == sy.target) return (int)k;
    for (const ScriptAtom& s2 : atoms) {
        if (s2.kind != ScriptAtom::STRING || s2.old < 0 || sy.target < (uint32_t)s2.old || sy.target >= (uint32_t)s2.old + s2.old_len) continue;
        for (size_t k = 0; k < L.c.room.strings.size(); k++)
            if (L.c.room.strings[k].off - L.c.room.script_off == (uint32_t)s2.old + s2.text_from) return (int)k;
        return -1;
    }
    return -1;
}

// 02.11.2026 (4.2 rest, b2b_wording, finding 24): Edit in All texts - the row of text ti of this room on that page (off while the
// room's texts are not saved: the page shows the saved ones)
bool App::texts_jump_button(Loaded& L, int ti) {
    const bool unsaved = false;   // 16.11.2026 (S71): All texts shows the room's unsaved texts too (texts_live_sync); L.ed.dirty_texts before
    ImGui::BeginDisabled(unsaved);
    const bool go = ImGui::SmallButton(T("Edit in All texts", "Править во всех текстах"));
    ImGui::EndDisabled();
    if (txj_probe_ > 0 && txj_probe_ < 100) {   // --text-jump-probe: where it was drawn
        const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
        txj_rect_[0] = r0.x; txj_rect_[1] = r0.y; txj_rect_[2] = r1.x; txj_rect_[3] = r1.y;
        txj_rect_frame_ = frame_no;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", unsaved ? T("Save first: All texts shows the saved texts", "Сначала сохрани в mods: «Все тексты» показывают сохранённое")
                                        : T("Its row on the All texts page (CSV for a translation)", "Его строка на странице «Все тексты» (CSV для перевода)"));
    if (go) {
        tx_back_ = TxBack{sel_, L.ed.scn_ev, L.ed.scn_sel};   // 02.11.2026 (4.2 rest, b2b fixes): the page's "< Back to"
        texts_jump(L.c.file->stem + "/" + std::to_string(ti));
    }
    return go;
}

// 02.11.2026 (4.2 rest, b2b_wording, finding 24): --text-line N (checks; --select ROOM --item script) - the first line of the
// room's script that shows room text N picked, its form open (the shot: its words in the list with the font's signs); with
// --text-jump-probe its Edit in All texts clicked by ImGui's own mouse (txj_feed), then the row All texts picked. <shot>.textjump.txt
void App::txj_tick() {
    if (txj_probe_ <= 0 || txj_probe_ >= 100) return;
    auto say = [&](const std::string& s) {
        txj_log_ += s;
        write_text(u8path(shot_path + ".textjump.txt"), txj_log_);
    };
    auto finish = [&]() { txj_probe_ = 98; txj_at_ = frame_no; };   // the mouse away (txj_feed), then the shot
    auto flat = [](std::string s) {
        for (char& c : s) if (c == '\n') c = '|';
        return s;
    };
    if (txj_probe_ == 98) {
        if (frame_no - txj_at_ >= 3) txj_probe_ = 100;
        return;
    }
    const int f = frame_no - txj_at_;
    if (txj_probe_ == 1) {
        Loaded* L = sel_.f ? load(sel_.f) : nullptr;
        if (!L || !L->c.is_room || sel_.k != K_SCRIPT) {
            if (frame_no > shot_after) { say("not a room's Script view (--item script)\n"); finish(); }
            return;
        }
        if (frame_no < 60) return;
        ensure_edit(*L);
        RoomEdit& E = L->ed;
        if (!scenario_sync(*L)) {
            if (frame_no > shot_after) { say("the script does not read\n"); finish(); }
            return;
        }
        std::string key, now, before;
        for (const ScriptAtom& a : E.scn_atoms) {
            const ScnOp* o = a.kind == ScriptAtom::OP ? scn_op(a) : nullptr;
            for (size_t k = 0; o && key.empty() && k < o->fields.size(); k++) {
                if (o->fields[k].t != FT_TEXT) continue;
                for (const ScriptSym& sy : a.syms)
                    if (key.empty() && sy.at == o->fields[k].at && sym_text_index(*L, E.scn_atoms, sy) == txj_text_) {
                        key = scn_key(a);
                        now = script_text_quote(E.scn_atoms, sy, 48, true);
                        before = script_text_quote(E.scn_atoms, sy, 48);
                    }
            }
            if (!key.empty()) break;
        }
        const std::string id = L->c.file->stem + "/" + std::to_string(txj_text_);
        if (key.empty() || !scn_show_line(*L, key)) {
            say(strfmt("%s: no line shows text %s; the text fields:\n", L->c.file->stem.c_str(), id.c_str()));
            int n = 0;
            for (const ScriptAtom& a : E.scn_atoms) {
                const ScnOp* o = a.kind == ScriptAtom::OP ? scn_op(a) : nullptr;
                for (size_t k = 0; o && k < o->fields.size() && n < 40; k++)
                    if (o->fields[k].t == FT_TEXT)
                        for (const ScriptSym& sy : a.syms)
                            if (sy.at == o->fields[k].at && n++ < 40)
                                say(strfmt("  %s target %04X tnew %d -> text %d %s\n", scn_key(a).c_str(), sy.target, sy.tnew, sym_text_index(*L, E.scn_atoms, sy),
                                           script_text_quote(E.scn_atoms, sy, 40, true).c_str()));
            }
            finish();
            return;
        }
        say(strfmt("%s: line %s shows text %s\n  the text: %s\n  the line's words in the list now: %s\n  (before, the codes left out: %s)\n",
                   L->c.file->stem.c_str(), key.c_str(), id.c_str(), txj_text_ < (int)E.texts.size() ? flat(E.texts[txj_text_]).c_str() : "?", now.c_str(),
                   before.c_str()));
        scn_scroll_ = true;   // the line in sight in the list
        txj_probe_ = 2;
        txj_at_ = frame_no;
        return;
    }
    if (txj_probe_ == 2) {   // the form drawn: its button
        if (txj_rect_frame_ < frame_no - 2) {
            if (f > 120) { say("the button Edit in All texts was not drawn\n"); finish(); }
            return;
        }
        say(strfmt("the line's form shows the button \"%s\"\n", T("Edit in All texts", "Править во всех текстах")));
        if (!txj_click_) { finish(); return; }
        if (txj_back_) {   // 02.11.2026 (b2b fixes): where it comes from; All texts filtered so that the row would be hidden
            if (Loaded* L = load(sel_.f)) { txj_ev_ = L->ed.scn_ev; txj_line_ = L->ed.scn_sel; }
            snprintf(tx_flt_, sizeof tx_flt_, "%s", "no such text");
            say(strfmt("from event %d, line %s; All texts' filter set to \"%s\"\n", txj_ev_, txj_line_.c_str(), tx_flt_));
        }
        txj_probe_ = 3;
        txj_at_ = frame_no;
        return;
    }
    if (txj_probe_ == 3) {   // clicked (txj_feed: pressed at f 2, let go at f 3)
        if (f < 8) return;
        say(strfmt("clicked: the page now %s\n", sel_folder_ == kPageTexts ? "All texts" : "NOT All texts"));
        if (sel_folder_ != kPageTexts) { finish(); return; }
        txj_probe_ = 4;
        txj_at_ = frame_no;
        return;
    }
    if (txj_probe_ == 4) {   // All texts read and the request taken: the row picked
        if (!tx_loaded_ || !tx_pick_req_.empty()) {
            if (f > 1800) { say("All texts not read\n"); finish(); }
            return;
        }
        const bool ok = tx_pick_ >= 0 && tx_pick_ < (int)tx_rows_.size();
        say(strfmt("All texts: the row picked %s%s\n", ok ? tx_rows_[tx_pick_].id.c_str() : "none", ok ? (": " + flat(tx_rows_[tx_pick_].text)).c_str() : ""));
        if (!txj_back_) { finish(); return; }
        say(strfmt("the filter \"%s\" kept: %s; the row in view under it: %s; the bar's Back: %s\n", tx_flt_, tx_flt_[0] ? "yes" : "NO",
                   ok && tx_focus_ == tx_pick_ ? "yes" : "NO", tx_back_.to.f ? "yes" : "NO"));
        txj_probe_ = 5;
        txj_at_ = frame_no;
        return;
    }
    if (txj_probe_ == 5) {   // 02.11.2026 (b2b fixes): Alt+Left (txj_feed: pressed at f 2, let go at f 3)
        if (f < 8) return;
        Loaded* L = sel_.f && sel_.k == K_SCRIPT ? load(sel_.f) : nullptr;
        const bool ok = L && L->ed.scn_ev == txj_ev_ && L->ed.scn_sel == txj_line_;
        say(strfmt("Alt+Left: %s, event %d, line %s: %s\n", L ? (L->c.file->stem + " Script view").c_str() : "NOT a Script view", L ? L->ed.scn_ev : -1,
                   L ? L->ed.scn_sel.c_str() : "-", ok ? "as it was" : "NOT as it was"));
        finish();
    }
}

void App::txj_feed() {
    if (txj_probe_ == 98) { ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX); return; }   // done: the mouse away, the shot clean
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no - txj_at_;
    if (txj_probe_ == 5) {   // 02.11.2026 (b2b fixes): --text-jump-back - All texts' Alt+Left
        if (f == 1) io.AddKeyEvent(ImGuiMod_Alt, true);
        if (f == 2) io.AddKeyEvent(ImGuiKey_LeftArrow, true);
        if (f == 3) { io.AddKeyEvent(ImGuiKey_LeftArrow, false); io.AddKeyEvent(ImGuiMod_Alt, false); }
        return;
    }
    if (txj_probe_ != 3) return;
    const float x = (txj_rect_[0] + txj_rect_[2]) * 0.5f, y = (txj_rect_[1] + txj_rect_[3]) * 0.5f;
    if (f == 1 || f == 2) io.AddMousePosEvent(x, y);
    if (f == 2) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (f == 3) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
}

bool App::scn_show_line(Loaded& L, const std::string& key) {
    RoomEdit& E = L.ed;
    if (key.empty() || !scenario_sync(L)) return false;
    for (int r = 0; r < (int)E.scn.regions.size(); r++)
        if (!E.scn.regions[r].subs.empty() && has_key(E.scn.regions[r].nodes, E.scn_atoms, key)) {
            E.scn_ev = r;
            E.scn_sel = key;
            scenario_refresh(L);
            return true;
        }
    return false;
}

// 01.11.2026 (player: "Ctrl+C, Ctrl+V ... the standard commands of any editor"): the picked line of the shown event for the
// clipboard - a scene block by its plain fields (pasted, it is a new scene: its own actor, flags, task), any other line by its
// atoms and tree with the texts its lines show (a pasted copy gets texts of its own)
json App::scn_clip_make(Loaded& L, std::string& why) {
    RoomEdit& E = L.ed;
    std::vector<ScnNode>* list = nullptr;
    int idx = 0;
    if (E.scn_sel.rfind("else:", 0) == 0) { why = T("Else is copied with its IF line", "Else копируется вместе со строкой IF"); return nullptr; }
    if (E.scn_ev < 0 || E.scn_ev >= (int)E.scn.regions.size() || E.scn_sel.empty() || !find_node(E.scn.regions[E.scn_ev].nodes, E, E.scn_sel, list, idx)) {
        why = T("Pick a line first", "Сначала выбери строку");
        return nullptr;
    }
    const ScnNode& n = (*list)[idx];
    // (review: "Duplicate of a line always said the lines paste only into their room") the disc and the window, as clip_put
    // gives them - Ctrl+D pastes what this makes
    json j = {{"what", "lines"}, {"room", L.c.file->stem}, {"disc", path_u8(disc_.image_path.filename())}, {"app", clip_app()}};
    ScnScene sc;
    if (n.k == ScnNode::IF && scn_scene_detect(E.scn_atoms, n, sc)) {
        auto v3 = [](const int* v) { return json::array({v[0], v[1], v[2]}); };
        j["scene"] = {{"kind", sc.kind}, {"dkind", (int)sc.dkind}, {"variant", (int)sc.variant}, {"ai", (int)sc.ai}, {"hp", (int)sc.hp},
                      {"model", sc.model}, {"motions", sc.motions}, {"turn", sc.turn}, {"from", sc.from}, {"place", v3(sc.place)},
                      {"land", v3(sc.land)}, {"eye", v3(sc.eye)}, {"target", v3(sc.target)}};
        return j;
    }
    // 02.11.2026 (4.2 rest, b2b fixes): a chance block's If with the three lines before it that make its random number ("pre":
    // pasted before the If; the paste picks the object again after it where the lines there need it, as + Add does)
    std::vector<int> ids, pre;
    if (scn_chance_at(E.scn_atoms, *list, idx) >= 0)
        for (int k = idx - 3; k < idx; k++) pre.push_back((*list)[k].atom);
    ids = pre;
    atoms_of(n, ids);
    std::map<int, int> loc;
    json at = json::array(), tx = json::array();
    for (int g : ids) {
        if (E.scn_atoms[g].kind == ScriptAtom::DIR) { why = T("Cannot copy this line", "Не копируется: эта строка служебная"); return nullptr; }
        loc[g] = (int)at.size();
        at.push_back(atom_to_json(E.scn_atoms[g]));
    }
    if (!pre.empty()) {
        json pj = json::array();
        for (int g : pre) pj.push_back(loc[g]);
        j["pre"] = pj;
    }
    std::set<int> texts;   // the texts its lines show (they are at the end of the script, outside the line)
    std::set<uint32_t> parts;
    for (int g : ids)
        for (const ScriptSym& y : E.scn_atoms[g].syms) {
            if (y.type != 2) continue;
            const int t = sym_target(E.scn_atoms, y);
            if (t >= 0 && !loc.count(t) && E.scn_atoms[t].kind == ScriptAtom::STRING && texts.insert(t).second) tx.push_back(atom_to_json(E.scn_atoms[t]));
            if (t >= 0 || y.tnew >= 0) continue;
            // (review) a text of the game that begins inside another's (its words from there on, past the colour and window
            // codes): the copy gets those words of its own
            for (const ScriptAtom& s : E.scn_atoms) {
                if (s.kind != ScriptAtom::STRING || s.old < 0 || y.target <= (uint32_t)s.old) continue;
                const uint32_t cut = y.target - (uint32_t)s.old;
                if (cut >= s.old_len || cut % 2 || !parts.insert(y.target).second) continue;
                ScriptAtom p = s;
                p.b.erase(p.b.begin(), p.b.begin() + std::min<size_t>(cut, p.b.size()));
                p.old = y.target;
                p.old_len = s.old_len - cut;
                p.text_from = s.text_from > cut ? s.text_from - cut : 0;
                p.syms.clear();
                tx.push_back(atom_to_json(p));
                break;
            }
        }
    j["atoms"] = at;
    j["texts"] = tx;
    j["node"] = node_to_json(n, loc);
    return j;
}

// the clipboard's lines into the shown event where + Add puts a new line (beside: right after the picked one - Ctrl+D). The
// copy gets its own zone number, task slot, actor slot, death and taken flags while the original still has them in the script
// (a cut line keeps its own); a scene - a new scene event started from there, as Add > Enemy appears
bool App::scn_clip_paste(Loaded& L, const json& j, std::string& why, bool beside) {
    RoomEdit& E = L.ed;
    try {
        if (!j.is_object() || j.value("what", std::string()) != "lines") {
            why = j.is_null() ? std::string(T("Nothing copied yet", "Ещё ничего не скопировано")) : T("Not pasted: ", "Не вставлено: ") + clip_kind(j);
            return false;
        }
        const std::string room = j.value("room", std::string());
        if (room != L.c.file->stem || j.value("disc", std::string()) != path_u8(disc_.image_path.filename())) {
            why = strfmt(T("Not pasted: these lines paste only into %s", "Не вставлено: эти строки вставляются только в %s"), room.c_str());
            return false;
        }
        if (E.script_newer) { why = T("Not applied: script.txt is from a newer Studio", "Не применено: script.txt из более новой студии"); return false; }
        if (E.scn_ev < 0 || E.scn_ev >= (int)E.scn.regions.size()) { why = T("Pick an event first", "Сначала выбери событие"); return false; }
        ScnRegion& G = E.scn.regions[E.scn_ev];
        std::vector<ScnNode>* list = nullptr;
        int pos = 0, idx = 0;
        const bool found = !E.scn_sel.empty() && find_node(G.nodes, E, E.scn_sel, list, idx);
        const bool after_scene = found && scene_closed(E, (*list)[idx]);
        if (j.count("scene")) {
            const json& s = j["scene"];
            ScnScene sc;
            if (!scn_scene_defaults(E.scn_atoms, s.at("kind").get<int>() == SCENE_LEAP_IN ? SCENE_LEAP_IN : SCENE_COME_IN, sc, why)) return false;
            sc.dkind = (uint8_t)s.at("dkind").get<int>();
            sc.variant = (uint8_t)s.at("variant").get<int>();
            sc.ai = (uint8_t)s.at("ai").get<int>();
            sc.hp = (uint16_t)s.at("hp").get<int>();
            sc.model = s.at("model").get<uint32_t>();
            sc.motions = s.at("motions").get<uint32_t>();
            sc.turn = s.at("turn").get<int>();
            sc.from = s.at("from").get<std::string>();
            for (int k = 0; k < 3; k++) {
                sc.place[k] = s.at("place").at(k).get<int>();
                sc.land[k] = s.at("land").at(k).get<int>();
                sc.eye[k] = s.at("eye").at(k).get<int>();
                sc.target[k] = s.at("target").at(k).get<int>();
            }
            if (!flags_ready_.load()) { why = T("Wait: the game's flags are still being read", "Дождись: флаги игры ещё читаются"); return false; }
            sc.death_flag = new_flag(true);
            if (sc.death_flag < 0) { why = T("No free death flag is left in the game", "В игре не осталось свободных флагов смерти"); return false; }
            if (!scn_scene_add(E.scn, E.scn_atoms, E.scn_ev, after_scene ? std::string() : E.scn_sel, sc, 30, why)) {
                E.scn_from.clear();   // what it added before it stopped: the model from the text again
                scenario_sync(L);
                return false;
            }
            if (!scenario_commit(L)) { why = E.msg; return false; }
            int nr = -1, top = -1;   // the new event: the last subroutine
            for (int r = 0; r < (int)E.scn.regions.size(); r++)
                for (int k : E.scn.regions[r].subs) if (k > top) { top = k; nr = r; }
            if (nr >= 0) {
                E.scn_ev = nr;
                for (auto& n : E.scn.regions[nr].nodes) {
                    ScnScene t;
                    if (scn_scene_detect(E.scn_atoms, n, t)) { E.scn_sel = akey(E.scn_atoms[n.atom]); break; }
                }
            }
            scn_scroll_ = true;
            scenario_refresh(L);
            return true;
        }
        if (beside || after_scene) {
            if (!found) { why = T("Pick a line first", "Сначала выбери строку"); return false; }
            pos = idx + 1;
        } else {
            list = nullptr;
            scn_insert_point(G, E.scn_atoms, E.scn_sel, list, pos);
        }
        if (!list) { why = T("No place for it in this event", "В этом событии ему нет места"); return false; }
        std::vector<ScriptAtom> clip, texts;
        for (const json& a : j.at("atoms")) {
            clip.emplace_back();
            if (!atom_from_json(a, clip.back())) throw 1;
        }
        for (const json& a : j.at("texts")) {
            texts.emplace_back();
            if (!atom_from_json(a, texts.back()) || texts.back().kind != ScriptAtom::STRING) throw 1;
        }
        if (clip.empty()) throw 1;
        const int base = (int)E.scn_atoms.size(), tbase = base + (int)clip.size();
        std::vector<int> glob;
        for (int i = 0; i < (int)clip.size(); i++) glob.push_back(base + i);
        ScnNode nn;
        if (!node_from_json(j.at("node"), glob, nn) || nn.atom < 0) throw 1;
        std::vector<ScnNode> pre;   // 02.11.2026 (4.2 rest, b2b fixes): a chance block's setup lines, before its If
        if (j.count("pre"))
            for (const json& q : j.at("pre")) {
                const int li = q.get<int>();
                if (li < 0 || li >= (int)glob.size()) throw 1;
                ScnNode pn;
                pn.atom = glob[li];
                pre.push_back(pn);
            }
        // (review) a line they point at that the Studio added and the copy has not: only in the window that copied them, while
        // the line is there
        for (const ScriptAtom& a : clip)
            for (const ScriptSym& y : a.syms) {
                if (y.tnew < 0 || sym_target(clip, y) >= 0 || (y.type == 2 && sym_target(texts, y) >= 0)) continue;
                if (j.value("app", std::string()) != clip_app()) {
                    why = T("Not pasted: these lines point at lines added in another window", "Не вставлено: строки ссылаются на строки, добавленные в другом окне");
                    return false;
                }
                if (sym_target(E.scn_atoms, y) < 0) { why = T("Not pasted: a line they point at is gone", "Не вставлено: строки, на которую они ссылаются, уже нет"); return false; }
            }
        // what the script holds: zone numbers, task slots, actor slots; death and taken flags of its enemies and items, and
        // every death flag its lines read
        std::set<int> zones, tasks = {0, 9}, actors, deaths_own, deaths_all, takens;
        for (const ScriptAtom& x : E.scn_atoms) {
            if (x.kind != ScriptAtom::OP || x.b.size() < 4) continue;
            const uint8_t op = x.b[0];
            if (op == 0x01) tasks.insert(x.b[1]);
            if (op == 0x28) {
                zones.insert(x.b[1]);
                if (x.b[2] == 3 && x.b.size() >= 29) tasks.insert(x.b[28]);
                if (x.b[2] == 4 && x.b.size() >= 34) takens.insert(le16(&x.b[32]));
            }
            if ((op == 0x20 || op == 0x59 || op == 0x5B) && x.b.size() >= 20) actors.insert(x.b[1]);
            if (op == 0x20 && x.b.size() >= 20) { deaths_own.insert(x.b[4]); deaths_all.insert(x.b[4]); }
            if ((op == 0x18 || op == 0x26 || op == 0x14 || op == 0x25) && x.b[1] == 4) deaths_all.insert(x.b[2]);
        }
        // the clipboard's own: old -> new (-1: keeps its own). 01.11.2026 (review): a roster dinosaur's and a follower's actor slot
        // too, the task slot of a Start event (it keeps its own when none is free), each item "always there" (taken flag 0) a
        // flag of its own
        std::map<int, int> zmap, tmap, amap, dmap, kmap;
        std::set<int> tzone;
        int k0n = 0;
        for (const ScriptAtom& a : clip) {
            if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
            if (a.b[0] == 0x28) {
                if (zones.count(a.b[1])) zmap[a.b[1]] = -1;
                if (a.b[2] == 3 && a.b.size() >= 29 && tasks.count(a.b[28])) { tmap[a.b[28]] = -1; tzone.insert(a.b[28]); }
                if (a.b[2] == 4 && a.b.size() >= 34) {
                    if (le16(&a.b[32]) == 0) k0n++;
                    else if (takens.count(le16(&a.b[32]))) kmap[le16(&a.b[32])] = -1;
                }
            }
            if (a.b[0] == 0x01 && a.b[1] >= 1 && a.b[1] <= 8) tmap[a.b[1]] = -1;
            if ((a.b[0] == 0x20 || a.b[0] == 0x59 || a.b[0] == 0x5B) && a.b.size() >= 20) {
                amap[a.b[1]] = -1;   // the holders below decide
                if (a.b[0] == 0x20 && a.b[4] && deaths_own.count(a.b[4])) dmap[a.b[4]] = -1;
            }
        }
        if (!amap.empty()) {   // the slots of the enemies' panel too (new ones by the slot the build gives them)
            const RoomLimits rl = room_limits(L, true);
            for (const auto& h : rl.holders) actors.insert(h.slot);
            for (auto it = amap.begin(); it != amap.end();) it = actors.count(it->first) ? std::next(it) : amap.erase(it);
        }
        if ((!dmap.empty() || !kmap.empty() || k0n) && !flags_ready_.load()) {
            why = T("Wait: the game's flags are still being read", "Дождись: флаги игры ещё читаются");
            return false;
        }
        for (auto& [o, v] : zmap) {
            for (int k = 0; k < 28 && v < 0; k++) if (!zones.count(k)) { v = k; zones.insert(k); }
            if (v < 0) { why = T("No free zone number (a room has 28): remove a zone first", "Нет свободного номера зоны (в комнате их 28): сначала убери зону"); return false; }
        }
        for (auto& [o, v] : tmap) {
            for (int k = 1; k <= 8 && v < 0; k++) if (!tasks.count(k)) { v = k; tasks.insert(k); }
            if (v < 0 && tzone.count(o)) { why = T("No free task slot (a room runs 8 at most)", "Нет свободного слота задачи (в комнате их 8)"); return false; }
        }
        for (auto& [o, v] : amap) {
            for (int k = 9; k >= 0 && v < 0; k--) if (!actors.count(k)) { v = k; actors.insert(k); }
            if (v < 0) { why = T("No free actor slot (a room has 10)", "Нет свободного слота актёра (в комнате их 10)"); return false; }
        }
        if (!dmap.empty()) {
            std::set<int> used = flags_used(true);
            used.insert(deaths_all.begin(), deaths_all.end());
            for (auto& [o, v] : dmap) {
                for (int b = 255; b >= 1 && v < 0; b--) if (!used.count(b)) { v = b; used.insert(b); }
                if (v < 0) { why = T("No free death flag is left in the game", "В игре не осталось свободных флагов смерти"); return false; }
            }
        }
        std::vector<int> k0;   // the flags of the items "always there", in their order
        if (!kmap.empty() || k0n) {
            std::set<int> used = flags_used(false);
            used.insert(takens.begin(), takens.end());
            auto pick = [&](int& v) {
                for (int b = flags_bits7_ - 1; b >= 1 && v < 0; b--) if (!used.count(b)) { v = b; used.insert(b); }
                return v >= 0;
            };
            for (auto& [o, v] : kmap)
                if (!pick(v)) { why = T("No free taken flag is left in the game", "В игре не осталось свободных флагов «взят»"); return false; }
            for (int n = 0; n < k0n; n++) {
                int v = -1;
                if (!pick(v)) { why = T("No free taken flag is left in the game", "В игре не осталось свободных флагов «взят»"); return false; }
                k0.push_back(v);
            }
        }
        auto re = [](const std::map<int, int>& m, int v) { auto it = m.find(v); return it == m.end() || it->second < 0 ? v : it->second; };
        // the copies: new atoms (fresh numbers), references inside the copy - to the copy, to its texts - to their copies
        std::vector<ScriptAtom> nc = clip, ntx = texts;
        int nid = script_next_nid(E.scn_atoms);
        size_t k0i = 0;
        for (auto& a : nc) { a.old = -1; a.old_len = 0; a.sub = -1; a.nid = nid++; }
        for (auto& a : ntx) { a.old = -1; a.old_len = 0; a.sub = -1; a.nid = nid++; }
        for (auto& a : nc) {
            for (ScriptSym& y : a.syms) {
                const int t = sym_target(clip, y);
                if (t >= 0) { y.tnew = nc[t].nid; continue; }
                const int s = y.type == 2 ? sym_target(texts, y) : -1;
                if (s >= 0) y.tnew = ntx[s].nid;
            }
            if (a.kind != ScriptAtom::OP || a.b.size() < 4) continue;
            uint8_t* b = a.b.data();
            const uint8_t op = b[0];
            if (op == 0x28) {
                b[1] = (uint8_t)re(zmap, b[1]);
                if (b[2] == 3 && a.b.size() >= 29) b[28] = (uint8_t)re(tmap, b[28]);
                if (b[2] == 4 && a.b.size() >= 34) put16(&b[32], (uint16_t)(le16(&b[32]) == 0 ? k0.at(k0i++) : re(kmap, le16(&b[32]))));
            }
            if ((op == 0x20 || op == 0x59 || op == 0x5B) && a.b.size() >= 20) b[1] = (uint8_t)re(amap, b[1]);
            if (op == 0x20 && a.b.size() >= 20) b[4] = (uint8_t)re(dmap, b[4]);
            // the actor of a line (2 = actors: Pick, Show / hide, Remove, Attach; the one Change by value reads; the one Regina
            // borrows motions of) and the task a line starts, stops, pauses, resumes
            if ((op == 0x22 || op == 0x48 || op == 0x2F || op == 0x54) && b[1] == 2) b[2] = (uint8_t)re(amap, b[2]);
            if (op == 0x51 && a.b.size() >= 5 && b[3] == 2) b[4] = (uint8_t)re(amap, b[4]);
            if (op == 0x68 && b[2] == 1) b[1] = (uint8_t)re(amap, b[1]);
            if (op == 0x01 || op == 0x06 || op == 0x07 || op == 0x08) b[1] = (uint8_t)re(tmap, b[1]);
            if ((op == 0x18 || op == 0x26 || op == 0x14 || op == 0x25) && b[1] == 4) b[2] = (uint8_t)re(dmap, b[2]);
        }
        for (auto& a : nc) E.scn_atoms.push_back(std::move(a));
        for (auto& a : ntx) E.scn_atoms.push_back(std::move(a));
        // 02.11.2026 (4.2 rest, b2b fixes): a chance block duplicated - after the line that picks the object again behind it
        if (beside && !pre.empty() && pos == idx + 1)
            for (const std::string& k : lines_with(E, G.nodes, E.scn_sel, nullptr))
                if (pos < (int)list->size() && (*list)[pos].atom >= 0 && akey(E.scn_atoms[(*list)[pos].atom]) == k) pos++;
        const int at0 = std::min(pos, (int)list->size());
        list->insert(list->begin() + at0, nn);
        list->insert(list->begin() + at0, pre.begin(), pre.end());
        if (!pre.empty() && scn_chance_at(E.scn_atoms, *list, at0 + (int)pre.size()) >= 0) chance_repick(E, G.nodes, list, at0, at0 + (int)pre.size());
        for (int i = 0; i < (int)ntx.size(); i++) {   // the texts at the end of the script, as a new message's
            ScnNode dn;
            dn.k = ScnNode::DATA;
            dn.atom = tbase + i;
            E.scn.regions.back().nodes.push_back(dn);
        }
        const std::string sel = E.scn_sel;
        E.scn_sel = akey(E.scn_atoms[nn.atom]);
        if (!scenario_commit(L)) { E.scn_sel = sel; why = E.msg; return false; }
        scn_scroll_ = true;
        scenario_refresh(L);
        return true;
    } catch (...) {
        E.scn_from.clear();   // whatever was half done: the model from the text again
        scenario_sync(L);
        why = T("Not pasted: the clipboard does not read", "Не вставлено: буфер не читается");
        return false;
    }
}

// 01.11.2026: checks (--scn-clip-sweep) - every line of every event of the room copied and duplicated (Ctrl+C, Ctrl+D through
// the clipboard's text), the script put back after each. A copy's bytes may differ from its line's only where the paste gives
// it its own (zone number, task slot, actor slot, death and taken flags) and in references; the report - <shot>.clip.txt
void App::scn_clip_sweep(Loaded& L) {
    RoomEdit& E = L.ed;
    const Scenario scn0 = E.scn;
    const std::vector<ScriptAtom> atoms0 = E.scn_atoms;
    const std::string script0 = E.script, from0 = E.scn_from, sel0 = E.scn_sel, msg0 = E.msg;
    const bool dirty0 = E.dirty_script;
    const int ev0 = E.scn_ev;
    auto put_back = [&]() {
        E.scn = scn0;
        E.scn_atoms = atoms0;
        E.script = script0;
        E.scn_from = from0;
        E.scn_sel = sel0;
        E.msg = msg0;
        E.dirty_script = dirty0;
        E.scn_ev = ev0;
    };
    int lines = 0, copied = 0, pasted = 0, scenes = 0, texts = 0, own = 0, odd = 0, shared = 0;
    std::map<std::string, std::pair<int, std::string>> fails;   // why -> how many, the first line
    std::string rep;
    auto fail = [&](const std::string& why, int ev, const std::string& key) {
        auto& f = fails[why];
        if (!f.first++) f.second = strfmt("event %d, line %s", ev, key.c_str());
    };
    for (int ev = 0; ev < (int)scn0.regions.size(); ev++) {
        put_back();
        std::vector<Row> rows;
        rows_of(E, E.scn.regions[ev].nodes, 0, rows);
        std::vector<std::string> keys;
        for (const Row& r : rows) keys.push_back(row_key(E, r));
        for (const std::string& key : keys) {
            put_back();
            E.scn_ev = ev;
            E.scn_sel = key;
            lines++;
            std::string why;
            const json j0 = scn_clip_make(L, why);
            if (j0.is_null()) { fail(why, ev, key); continue; }
            copied++;
            std::vector<ScriptAtom> src;   // the line's atoms in the order of its tree
            {
                std::vector<ScnNode>* list = nullptr;
                int idx = 0;
                std::vector<int> ids;
                if (find_node(E.scn.regions[ev].nodes, E, key, list, idx)) atoms_of((*list)[idx], ids);
                for (int g : ids) src.push_back(E.scn_atoms[g]);
            }
            json j = json::parse(j0.dump());   // as the clipboard holds it (the disc is scn_clip_make's, as Ctrl+D pastes it)
            j["dcme_clipboard"] = 1;
            j["title"] = key;
            if (!scn_clip_paste(L, j, why, true)) { fail(why, ev, key); continue; }
            pasted++;
            if (j.count("scene")) { scenes++; continue; }
            if (!j["texts"].empty()) texts++;
            std::vector<ScnNode>* list = nullptr;
            int idx = 0;
            std::vector<int> ids;
            if (E.scn_ev < 0 || E.scn_ev >= (int)E.scn.regions.size() || !find_node(E.scn.regions[E.scn_ev].nodes, E, E.scn_sel, list, idx)) {
                fail("the copy is not in the script", ev, key);
                continue;
            }
            atoms_of((*list)[idx], ids);
            bool same = ids.size() == src.size(), mine = false;
            for (size_t k = 0; same && k < ids.size(); k++) {
                const ScriptAtom& a = E.scn_atoms[ids[k]];
                const ScriptAtom& b = src[k];
                if (a.kind != b.kind || a.b.size() != b.b.size()) { same = false; break; }
                std::vector<uint8_t> may(b.b.size(), 0);   // 1 - a reference, 2 - a number of its own
                for (const ScriptSym& y : b.syms)
                    for (int q = 0; q < (y.type == 2 ? 4 : 2) && y.at + q < (int)may.size(); q++) may[y.at + q] = 1;
                if (b.kind == ScriptAtom::OP && b.b.size() >= 4) {
                    const uint8_t op = b.b[0];
                    if (op == 0x28) {
                        may[1] = 2;
                        if (b.b[2] == 3 && b.b.size() >= 29) may[28] = 2;
                        if (b.b[2] == 4 && b.b.size() >= 34) may[32] = may[33] = 2;
                    }
                    if ((op == 0x20 || op == 0x59 || op == 0x5B) && b.b.size() >= 20) may[1] = 2;
                    if (op == 0x20 && b.b.size() >= 20) may[4] = 2;
                    if ((op == 0x22 || op == 0x48 || op == 0x2F || op == 0x54) && b.b[1] == 2) may[2] = 2;
                    if (op == 0x51 && b.b.size() >= 5 && b.b[3] == 2) may[4] = 2;
                    if (op == 0x68 && b.b[2] == 1) may[1] = 2;
                    if (op == 0x01 || op == 0x06 || op == 0x07 || op == 0x08) may[1] = 2;
                    if ((op == 0x18 || op == 0x26 || op == 0x14 || op == 0x25) && b.b[1] == 4) may[2] = 2;
                }
                for (size_t q = 0; q < b.b.size(); q++) {
                    if (a.b[q] == b.b[q]) continue;
                    if (!may[q]) { same = false; break; }
                    mine = mine || may[q] == 2;
                }
            }
            if (mine) own++;
            if (!same && ++odd <= 8) rep += strfmt("  odd copy: event %d, line %s\n", ev, key.c_str());
            for (int g : ids)   // (review) a text the copy still shares with its line (one of the game's, by its place)
                for (const ScriptSym& y : E.scn_atoms[g].syms)
                    if (y.type == 2 && y.tnew < 0)
                        for (const ScriptAtom& s : E.scn_atoms)
                            if (s.kind == ScriptAtom::STRING && s.old >= 0 && y.target >= (uint32_t)s.old && y.target < (uint32_t)s.old + s.old_len) {
                                shared++;
                                break;
                            }
        }
    }
    put_back();
    scenario_refresh(L);
    scenario_view_sync(L);
    std::string head = strfmt("%s: events %d, lines %d, copied %d, duplicated %d (scenes as new events %d, with texts %d, with "
                              "numbers of their own %d, sharing a text with their line %d), odd copies %d\n", L.c.file->stem.c_str(),
                              (int)scn0.regions.size(), lines, copied, pasted, scenes, texts, own, shared, odd);
    for (auto& [why, f] : fails) head += strfmt("  %d x %s (first: %s)\n", f.first, why.c_str(), f.second.c_str());
    if (!shot_path.empty()) write_text(u8path(shot_path + ".clip.txt"), head + rep);
}

// 02.11.2026 (4.2 rest, 17f): the songs of the Room music block. The program's table at 0x8009E1DC (func_8005E034): a pointer
// per group to its list of file numbers (u16; the lists lie before the table, a list ends where the next one starts), variant
// k of a group loads file k from another group's music and file k | 8 within the group (k = 0 there: nothing); a file number -
// an entry {lba, size, ...} of the game's file table at 0x80099310. Each music file of the disc the lists name at k < 8 whose
// first song lies at the start of the song buffer (part 1; the k | 8 files hold the variant's own songs only), once, by its
// first value; variant 0 gives way to a later variant of the same file whose k | 8 file is there (the game's own values:
// 011 ME00MT01, 0B1 MT_0C, 0D1 MT_0F). Named as the tree names the song (the library: the first file holding it, its place)
const std::vector<App::BlkTune>& App::blk_tunes() {
    if (blk_tunes_ok_ || !lib_.ready.load() || !disc_.is_open()) return blk_tunes_;
    blk_tunes_ok_ = true;
    blk_tunes_.clear();
    blk_tunes_groups_ = 0;
    const ExeImage& x = exe();
    const uint32_t base = 0x8009E1DCu;
    std::vector<uint32_t> ptr;
    for (int g = 0; g < 256; g++) {
        const uint32_t a = base + 4u * g;
        if (!x.has(a, 4)) break;
        const uint32_t p = x.u32(a);
        if (p >= base || !x.has(p, 2)) break;   // the table ends (the next word is no list of it)
        ptr.push_back(p);
    }
    std::map<uint32_t, const DiscFile*> by_lba;
    for (const DiscFile& f : disc_.files)
        if (f.cat == "sound\\bgm") by_lba[f.lba] = &f;
    auto file_at = [&](int g, int k) -> const DiscFile* {
        uint32_t end = base;
        for (uint32_t p : ptr)
            if (p > ptr[g] && p < end) end = p;
        const uint32_t a = ptr[g] + 2u * (uint32_t)k;
        if (a + 2 > end || !x.has(a, 2)) return nullptr;
        const uint32_t e = 0x80099310u + 12u * le16(x.ptr(a));
        if (!x.has(e, 4)) return nullptr;
        auto it = by_lba.find(x.u32(e));
        return it == by_lba.end() ? nullptr : it->second;
    };
    // a file's first song record with address 0 in the song buffer, counted among its song records (FileContent::seqs);
    // -1 - none (only the header sector is read)
    std::map<const DiscFile*, int> first;
    auto first_song = [&](const DiscFile* f) {
        auto it = first.find(f);
        if (it != first.end()) return it->second;
        int r = -1, q = 0;
        uint8_t sec[2048];
        if (disc_.read_user(f->lba, sec))
            for (int off = 0; off + 16 <= 2048 && r < 0; off += 16) {
                const uint32_t t = le32(sec + off), sz = le32(sec + off + 4), dest = le32(sec + off + 8);
                if (t > 20 || sz == 0 || sz > f->size) break;
                if (t == 5) {
                    if (dest == 0) r = q;
                    q++;
                }
            }
        return first[f] = r;
    };
    std::map<std::pair<const DiscFile*, int>, int> song_at;   // the tree's songs by their places
    for (int i = 0; i < (int)lib_.songs.size(); i++) {
        const LibSong& sg = lib_.songs[i];
        song_at[{sg.at.f, sg.at.part}] = i;
        for (const LibPlace& pl : sg.also) song_at[{pl.f, pl.part}] = i;
    }
    std::map<int, int> tune_of;   // a song of the library -> its row
    std::set<const DiscFile*> seen;
    for (int g = 0; g < (int)ptr.size(); g++) {
        if (!file_at(g, 0)) continue;   // not a list of music files: not this program's table
        blk_tunes_groups_++;
        for (int k = 0; k < 8; k++) {
            const DiscFile* f = file_at(g, k);
            if (!f || seen.count(f)) continue;
            const int q = first_song(f);
            if (q < 0) continue;
            seen.insert(f);
            int kk = k;
            if (k == 0)
                for (int k2 = 1; k2 < 8 && kk == 0; k2++)
                    if (file_at(g, k2) == f && file_at(g, k2 | 8)) kk = k2;
            auto s = song_at.find({f, q});
            if (s == song_at.end()) continue;
            const LibSong& sg = lib_.songs[s->second];
            auto t = tune_of.find(s->second);
            if (t == tune_of.end()) {
                t = tune_of.emplace(s->second, (int)blk_tunes_.size()).first;
                blk_tunes_.emplace_back();
                blk_tunes_.back().name = strfmt("%s %02d", sg.at.f->stem.c_str(), sg.index);
            }
            blk_tunes_[t->second].files.push_back({(g << 4) | kk, f, q});
        }
    }
    std::stable_sort(blk_tunes_.begin(), blk_tunes_.end(), [](const BlkTune& a, const BlkTune& b) { return a.name < b.name; });
    return blk_tunes_;
}

// the song a music value starts: its file's first song, rendered as the tree's song player renders it (the song record checked
// to lie at the start of the song buffer)
bool App::scn_music_play(int value, bool speakers, size_t* frames) {
    for (const BlkTune& t : blk_tunes())
        for (const BlkTune::File& fl : t.files) {
            if (fl.value != (value & 0x0FFF)) continue;
            FileContent c;
            SongPcm sp;
            if (!analyze(disc_, *fl.f, c) || fl.seq >= (int)c.seqs.size() || c.seqs[fl.seq].entry < 0 || c.ents[c.seqs[fl.seq].entry].dest != 0 ||
                !render_song(c, fl.seq, sp) || sp.pcm.size() < 2)
                return false;
            scn_mus_play_ = fl.value;
            scn_mus_what_ = strfmt("%s song %d (the tree: %s)", fl.f->name.c_str(), fl.seq, t.name.c_str());
            if (frames) *frames = sp.pcm.size() / 2;
            if (speakers) audio_.play(sp.pcm, 2, 44100);
            return true;
        }
    return false;
}

// 02.11.2026 (4.2 rest, b2b): the list's Delete of a line. A chance block's If (one row "With chance N %", its setup lines dimmed
// over it) goes with its three setup lines and the line after it that picks the object picked before the block again (its
// builder's, scn_chance_lines) - one change, one undo step; any other line alone, as before
bool App::scn_delete_line(Loaded& L, const std::string& key, int* pc) {
    RoomEdit& E = L.ed;
    if (pc) *pc = -1;
    if (E.scn_ev < 0 || E.scn_ev >= (int)E.scn.regions.size()) return false;
    ScnRegion& G = E.scn.regions[E.scn_ev];
    int p = -1;
    const std::vector<std::string> more = lines_with(E, G.nodes, key, &p);   // the keys of the lines that go with it
    if (!scn_remove(E.scn, E.scn_atoms, E.scn_ev, key)) return false;
    for (const std::string& k : more) scn_remove(E.scn, E.scn_atoms, E.scn_ev, k);
    E.scn_sel.clear();
    if (!scenario_commit(L)) return true;
    if (p >= 0) E.hist_next = strfmt(T("Delete chance block %d %%", "Удаление: С шансом %d %%"), p);   // (b2b fixes) no capital mid-phrase
    if (pc) *pc = p;
    return true;
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): a ready block into the shown event where "+ Add" puts a new line (after a closed scene
// block when that is picked) - one step of the history. Picked after it: a chance block (what goes inside it is added next), any
// other block its last line (the next block follows it)
bool App::scn_block_add(Loaded& L, const ScnBlock& b0, const char* words, std::string& why) {
    RoomEdit& E = L.ed;
    if (E.script_newer) { why = T("Not applied: script.txt is from a newer Studio", "Не применено: script.txt из более новой студии"); return false; }
    if (E.scn_ev < 0 || E.scn_ev >= (int)E.scn.regions.size()) { why = T("Pick an event first", "Сначала выбери событие"); return false; }
    ScnRegion& G = E.scn.regions[E.scn_ev];
    if (b0.kind == BLK_CAMERA) {
        if (b0.camera < 0 || b0.camera >= (int)L.c.room.cameras.size()) { why = T("The room has no such camera", "В комнате нет такой камеры"); return false; }
        for (int k : G.subs)
            for (const CameraRec& c : L.c.room.cameras)
                if (c.raw[2] == k) {
                    why = T("Not in a camera event: the shot would stop it (both run in task slot 9)",
                            "Не в событии камеры: кадр остановит его (оба идут в слоте задачи 9)");
                    return false;
                }
    }
    // the place: the picked line when the list shows it (a line inside a closed scene block is not one), else the event's end
    std::string key;
    {
        std::vector<Row> rows;
        rows_of(E, G.nodes, 0, rows);
        for (const Row& r : rows)
            if (row_key(E, r) == E.scn_sel) key = E.scn_sel;
    }
    std::vector<ScnNode>* list = nullptr;
    int pos = 0, idx = 0;
    if (!key.empty() && find_node(G.nodes, E, key, list, idx) && scene_closed(E, (*list)[idx])) pos = idx + 1;
    else {
        list = nullptr;
        scn_insert_point(G, E.scn_atoms, key, list, pos);
    }
    if (!list) { why = T("No place for it in this event", "В этом событии ему нет места"); return false; }
    ScnBlock b = b0;
    const size_t n0 = E.scn_atoms.size();
    int text_atom = -1;
    if (b.kind == BLK_MESSAGE && words) {   // a new text at the end of the script, as a new message's
        if (!*words) { why = T("Type the words of the message", "Впиши слова сообщения"); return false; }
        ScriptAtom st;
        st.kind = ScriptAtom::STRING;
        std::vector<uint16_t> codes;
        std::string err;
        if (!encode_text(words, codes, err) || !script_set_text(st, codes, err)) { why = T("Not added: ", "Не добавлено: ") + err; return false; }
        st.nid = script_next_nid(E.scn_atoms);
        E.scn_atoms.push_back(std::move(st));
        text_atom = (int)E.scn_atoms.size() - 1;
        b.text = ScriptSym();
        b.text.tnew = E.scn_atoms[text_atom].nid;
    }
    std::vector<ScnNode> ns;
    std::string err;
    if (!scn_block_build(E.scn_atoms, b, ns, err) || ns.empty()) {
        E.scn_atoms.resize(n0);
        why = T("Not added: ", "Не добавлено: ") + err;
        return false;
    }
    pos = std::min(pos, (int)list->size());
    list->insert(list->begin() + pos, ns.begin(), ns.end());
    const int last = pos + (int)ns.size() - 1;
    const std::string sel_key = akey(E.scn_atoms[(*list)[last].atom]);
    if (b.kind == BLK_CHANCE) chance_repick(E, G.nodes, list, pos, last);   // the object picked before it, again after the If
    if (text_atom >= 0) {
        ScnNode dn;
        dn.k = ScnNode::DATA;
        dn.atom = text_atom;
        E.scn.regions.back().nodes.push_back(dn);
    }
    const std::string sel0 = E.scn_sel;
    E.scn_sel = sel_key;
    if (!scenario_commit(L)) { E.scn_sel = sel0; why = E.msg; return false; }
    E.hist_next = b.kind == BLK_CHANCE ? strfmt(T("Add chance block %d %%", "Добавление: С шансом %d %%"), std::clamp(b.chance, 1, 99))
                                       : T("Add ", "Добавление: ") + std::string(blk_label(b.kind));   // 02.11.2026 (b2 fixes): a noun in Russian
    scn_scroll_ = true;
    scenario_refresh(L);
    return true;
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): the small form of a ready block: what it needs in view, the rest under More; where it
// goes in its first line (as "+ Add" puts it); Add off with why until it can be added
bool App::scn_block_form(Loaded& L, const std::string& into) {
    RoomEdit& E = L.ed;
    ScnBlock& b = scn_blk_;
    const float w = ImGui::GetFontSize() * 17;
    ImGui::TextUnformatted(blk_label(b.kind));
    // 02.11.2026 (4.2 rest, b2b fixes): when Room music plays is said here (beside its preview it read as what the button does)
    if (b.kind == BLK_MUSIC) ImGui::TextDisabled("%s%s", into.c_str(), T("; plays from the next entry", "; играет со следующего входа"));
    else ImGui::TextDisabled("%s", into.c_str());
    const char* why = nullptr;   // what Add needs first
    switch (b.kind) {
    case BLK_WAIT: {
        ImGui::SetNextItemWidth(w * 0.5f);
        if (scn_blk_secs_) {
            ImGui::DragFloat("##blks", &scn_blk_s_, 0.05f, 0.1f, 2000.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            b.frames = std::max(1, (int)lroundf(scn_blk_s_ * 30));
        } else {
            ImGui::DragInt("##blkf", &b.frames, 1.0f, 1, 60000, "%d", ImGuiSliderFlags_AlwaysClamp);
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(w * 0.5f - ImGui::GetStyle().ItemSpacing.x);
        const char* units[2] = {T("frames", "кадров"), T("seconds", "секунд")};
        int u = scn_blk_secs_ ? 1 : 0;
        if (ImGui::Combo("##blku", &u, units, 2)) {
            scn_blk_secs_ = u == 1;
            if (scn_blk_secs_) scn_blk_s_ = b.frames / 30.0f;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("30 frames = 1 second", "30 кадров = 1 секунда"));
        break;
    }
    case BLK_FLAG_SET:
    case BLK_FLAG_CLEAR: {
        // a free lasting signal of the room until another is picked (S121); a room's signals are its own: in another room the
        // one offered or a bank 3 one picked gives way to a free one of that room (a flag of another bank picked stays)
        const std::string room = sel_.f ? sel_.f->stem : std::string();
        if (b.flag >= 0 && scn_blk_flag_room_ != room && (scn_blk_flag_auto_ || b.flag / 1000 == 3)) b.flag = -1;
        scn_blk_flag_room_ = room;
        if (b.flag < 0) {
            b.flag = blk_free_signal(E.scn_atoms);
            scn_blk_flag_auto_ = true;
        }
        if (flag_pick("##blkflag", b.flag, 0, 12, 0, w)) scn_blk_flag_auto_ = false;
        if (b.flag < 0) why = T("No free room signal is left (bank 3, bits 32..63): pick a flag", "Свободных сигналов комнаты не осталось (банк 3, биты 32..63): выбери флаг");
        break;
    }
    case BLK_MESSAGE: {
        const std::vector<ScriptSym> texts = blk_texts(E.scn_atoms);
        int cur = -1;   // the picked text of the room (by its place or number); none - a new text
        for (int i = 0; i < (int)texts.size() && !scn_blk_new_text_; i++)
            if (texts[i].tnew == b.text.tnew && (texts[i].tnew >= 0 || texts[i].target == b.text.target)) cur = i;
        if (cur < 0) scn_blk_new_text_ = true;
        const std::string pv = cur < 0 ? std::string(T("New text", "Новый текст")) : script_text_quote(E.scn_atoms, texts[cur], 56, true);
        ImGui::SetNextItemWidth(w);
        if (ImGui::BeginCombo("##blktext", pv.c_str(), ImGuiComboFlags_HeightLargest)) {
            if (ImGui::Selectable(T("New text", "Новый текст"), cur < 0)) scn_blk_new_text_ = true;
            for (int i = 0; i < (int)texts.size(); i++) {
                ImGui::PushID(i);
                if (ImGui::Selectable(script_text_quote(E.scn_atoms, texts[i], 72, true).c_str(), i == cur)) {
                    b.text = texts[i];
                    scn_blk_new_text_ = false;
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("A text of this room, or a new one", "Текст этой комнаты или новый"));
        if (cur >= 0)   // 02.11.2026 (4.2 rest, b2b_wording, finding 24): the picked text of the room in All texts (the form closes)
            if (const int ti = sym_text_index(L, E.scn_atoms, texts[cur]); ti >= 0 && texts_jump_button(L, ti)) ImGui::CloseCurrentPopup();
        if (scn_blk_new_text_) {
            ImGui::SetNextItemWidth(w);
            ImGui::InputText("##blkwords", scn_blk_words_, sizeof scn_blk_words_);
            if (!scn_blk_words_[0]) why = T("Type the words of the message", "Впиши слова сообщения");
        }
        if (ImGui::TreeNode(T("More###blkmore", "Ещё###blkmore"))) {
            checkbox(T("Pause the game", "Пауза игры"), &b.pause);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("On: the game waits until the player closes it. Off: the scene goes on under it",
                                          "Вкл: игра ждёт, пока игрок его закроет. Выкл: сцена идёт дальше под ним"));
            ImGui::TreePop();
        }
        break;
    }
    case BLK_ITEM_GIVE:
    case BLK_ITEM_TAKE: {
        const std::vector<BlkItem> items = blk_items();
        if (std::none_of(items.begin(), items.end(), [&](const BlkItem& it) { return it.bit == b.item; })) b.item = items.empty() ? 0 : items[0].bit;
        if (items.empty()) why = T("The game's items are not read yet", "Предметы игры ещё не прочитаны");
        ImGui::SetNextItemWidth(w);
        if (ImGui::BeginCombo("##blkitem", items.empty() ? "" : blk_item_title(items, b.item).c_str(), ImGuiComboFlags_HeightLargest)) {
            int g = -2;
            for (const BlkItem& it : items) {
                if (item_group(it.id) != g) {
                    g = item_group(it.id);
                    ImGui::SeparatorText(g == kItemKey ? T("Keys and cards", "Ключи и карты") : g == kItemDisc ? T("Discs", "Диски") : T("Key items", "Ключевые предметы"));
                }
                ImGui::PushID(it.bit);
                if (ImGui::Selectable(item_name(it.id).c_str(), it.bit == b.item)) b.item = it.bit;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The key items the game holds as a flag: its scripts give and take only these",
                                      "Ключевые предметы, которые игра держит флагом: её скрипты дают и забирают только их"));
        break;
    }
    case BLK_CAMERA: {
        const std::vector<CameraRec> cams = cams_now(L.c);
        if (cams.empty()) { why = T("The room has no cameras", "В комнате нет камер"); break; }
        b.camera = std::clamp(b.camera, 0, (int)cams.size() - 1);
        if (ImGui::IsWindowAppearing() && !blk_fixed_cam(cams[b.camera]))   // a camera with a view to show first
            for (int k = 0; k < (int)cams.size(); k++)
                if (blk_fixed_cam(cams[k])) { b.camera = k; break; }
        // 02.11.2026 (b2 fixes, finding 11): by its game number, as the Cameras editor, the view's list and the events ("Camera 2");
        // its record in the room's list - the row's tooltip
        // 02.11.2026 (4.2 rest, b2b_wording, e): another view of the same game camera - "(2)", as the Cameras editor and the view's
        // list count them (the records of one view, the same eye and target, share its name; a moving camera has none)
        auto dup_of = [&](int k) {
            std::vector<int> views;   // the first record of each view of this number up to k
            for (int j = 0; j <= k && blk_fixed_cam(cams[k]); j++) {
                if (cams[j].raw[2] != cams[k].raw[2] || !blk_fixed_cam(cams[j])) continue;
                int found = -1;
                for (int v = 0; v < (int)views.size() && found < 0; v++)
                    if (memcmp(cams[views[v]].raw + 44, cams[j].raw + 44, 14) == 0) found = v;
                if (found < 0) { views.push_back(j); found = (int)views.size() - 1; }
                if (j == k) return found + 1;
            }
            return 1;
        };
        auto title = [&](int k) {
            std::string t = strfmt(T("Camera %d", "Камера %d"), (int)cams[k].raw[2]);
            if (const int d = dup_of(k); d > 1) t += strfmt(" (%d)", d);
            if (!blk_fixed_cam(cams[k])) t += T(" (moving)", " (подвижная)");
            return t;
        };
        auto look = [&](int k) {   // the 3D view through it (a moving camera has no fixed eye to look from)
            if (!blk_fixed_cam(cams[k])) return;
            const uint8_t* p = cams[k].raw;
            const float eye[3] = {(float)s16(p + 52), (float)s16(p + 54), (float)s16(p + 56)};
            const float tgt[3] = {(float)s16(p + 44), (float)s16(p + 46), (float)s16(p + 48)};
            v3d_.look_from(eye, tgt);
            view_cam_ = k;
            view_regina_ = false;
        };
        ImGui::SetNextItemWidth(w - ImGui::GetFrameHeight() * 2.6f);
        if (ImGui::BeginCombo("##blkcam", title(b.camera).c_str(), ImGuiComboFlags_HeightLargest)) {
            for (int k = 0; k < (int)cams.size(); k++) {
                ImGui::PushID(k);
                if (ImGui::Selectable(title(k).c_str(), k == b.camera)) {
                    b.camera = k;
                    look(k);
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Record %d of the room's cameras", "Запись %d камер комнаты"), k);
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if (scn_blk_form_look_) {   // checks: the form opened for the shot shows the camera's view as View does
            look(b.camera);
            // 02.11.2026 (4.2 rest, b2b_wording, e): and its list as the combo names it (<shot>.blkcams.txt)
            std::string s;
            for (int k = 0; k < (int)cams.size(); k++) s += strfmt("%d %s\n", k, title(k).c_str());
            if (!shot_path.empty()) write_text(u8path(shot_path + ".blkcams.txt"), s);
        }
        scn_blk_form_look_ = false;
        ImGui::SameLine();
        const bool fixed = blk_fixed_cam(cams[b.camera]);
        ImGui::BeginDisabled(!fixed);
        if (ImGui::Button(T("View###blkview", "Вид###blkview"))) look(b.camera);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", fixed ? T("The 3D view through this camera", "3D-вид через эту камеру")
                                          : T("A moving camera: no view to show", "Подвижная камера: показать нечего"));
        float s = b.frames / 30.0f;
        ImGui::SetNextItemWidth(w * 0.5f);
        if (ImGui::DragFloat("##blkcs", &s, 0.05f, 0.1f, 2000.0f, T("%.2f s", "%.2f с"), ImGuiSliderFlags_AlwaysClamp)) b.frames = std::max(1, (int)lroundf(s * 30));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("How long the shot holds, then the room's camera again", "Сколько длится кадр, потом снова камера комнаты"));
        if (ImGui::TreeNode(T("More###blkmore", "Ещё###blkmore"))) {
            checkbox(T("Player waits", "Игрок ждёт"), &b.hands_off);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("Control off and the enemies standing by during the shot", "Управление выключено, враги ждут, пока идёт кадр"));
            checkbox(T("Glide back", "Плавный возврат"), &b.glide);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("Back to the room's camera with a glide, not a cut", "Назад к камере комнаты плавно, а не сменой"));
            ImGui::TreePop();
        }
        break;
    }
    case BLK_CHANCE:
        ImGui::SetNextItemWidth(w);
        ImGui::SliderInt("##blkpc", &b.chance, 1, 99, "%d %%", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", T("The lines put inside it run this many times in 100", "Строки внутри него идут столько раз из 100"));
        break;
    case BLK_MUSIC: {
        // 02.11.2026 (4.2 rest, 17f): the songs as the tree names them, the picked one through the song player; More - the start
        // as the player comes in, the file (several files can start one song), the room (this one unless another is picked)
        const std::vector<BlkTune>& tunes = blk_tunes();
        if (ImGui::IsWindowAppearing() || b.room < 0) b.room = room_code_of(*L.c.file);
        if (tunes.empty()) {
            why = !lib_.ready.load() ? T("The music is still being read", "Музыка ещё читается")
                                     : T("The program's music table is not read", "Таблица музыки программы не прочитана");
            ImGui::TextDisabled("%s", why);
            break;
        }
        int cur = -1, cur_file = 0;   // the picked song and its file (by the value)
        for (int t = 0; t < (int)tunes.size() && cur < 0; t++)
            for (int k = 0; k < (int)tunes[t].files.size(); k++)
                if (tunes[t].files[k].value == (b.music & 0x0FFF)) { cur = t; cur_file = k; break; }
        if (cur < 0) b.music = 0x0FFF;
        // 30.11.2026 (S94, the player: "windows with lists must stretch... as I like"): its bottom edge drags the songs' list taller
        // or lower (at first all of them, at most 9.5 rows as before), a double click: that again
        const float mus_row = ImGui::GetTextLineHeightWithSpacing();
        const float mus_h = list_h("blkmus", rows_h((int)tunes.size() + 1, mus_row), mus_row * 9.5f);
        const ImVec2 mus0 = ImGui::GetCursorScreenPos();
        if (ImGui::BeginListBox("##blkmus", ImVec2(w, mus_h))) {
            if (ImGui::Selectable(T("None###musnone", "Нет###musnone"), cur < 0)) b.music = 0x0FFF;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The room loads and starts no music of its own (0FFF)", "Комната не грузит и не запускает свою музыку (0FFF)"));
            for (int t = 0; t < (int)tunes.size(); t++) {
                ImGui::PushID(t);
                if (ImGui::Selectable(tunes[t].name.c_str(), t == cur, ImGuiSelectableFlags_AllowDoubleClick)) {
                    b.music = tunes[t].files[0].value;
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !scn_music_play(b.music, true)) say_no(E, T("This song cannot be played", "Эту мелодию не сыграть"));
                }
                if (t == cur && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
                if (ImGui::IsItemHovered()) {   // 02.11.2026 (4.2 rest, b2b fixes): the file it loads and the tree's name of the song, tied
                    std::string tip = strfmt(T("%s, song %d (in the tree: %s)", "%s, мелодия %d (в дереве: %s)"), tunes[t].files[0].f->name.c_str(),
                                             tunes[t].files[0].seq, tunes[t].name.c_str());
                    if (tunes[t].files.size() > 1) tip += strfmt(T(" (+%d files: More)", " (+%d файлов: Ещё)"), (int)tunes[t].files.size() - 1);
                    ImGui::SetTooltip("%s", tip.c_str());
                }
                ImGui::PopID();
            }
            ImGui::EndListBox();
        }
        list_grip("blkmus", mus0.x, mus0.y + mus_h, w, mus_h);
        const bool on = cur >= 0 && scn_mus_play_ == (b.music & 0x0FFF) && audio_.playing();
        ImGui::BeginDisabled(cur < 0);
        // 02.11.2026 (4.2 rest, b2b fixes): the studio's one preview toggle (the tree's song player): "Play" read as the game's action
        if (ImGui::Button(on ? "||###blkplay" : ">###blkplay", ImVec2(40, 0))) {
            if (on) {
                audio_.stop();
                scn_mus_play_ = -1;
            } else if (!scn_music_play(b.music, true)) say_no(E, T("This song cannot be played", "Эту мелодию не сыграть"));
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            if (cur < 0) ImGui::SetTooltip("%s", T("Pick a song first", "Сначала выбери мелодию"));
            else {
                const BlkTune::File& fl = tunes[cur].files[cur_file];
                ImGui::SetTooltip(T("Listen in the studio: %s, song %d", "Послушать в студии: %s, мелодия %d"), fl.f->name.c_str(), fl.seq);
            }
        }
        if (ImGui::TreeNode(T("More###blkmore", "Ещё###blkmore"))) {
            checkbox(T("Starts as the player comes in", "Играет с входа игрока"), &b.on_entry);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", T("On: the game starts it with a fade in. Off: a Music line of the room's script starts it",
                                          "Вкл: игра запускает её с нарастанием. Выкл: её запускает строка Music скрипта комнаты"));
            if (cur >= 0 && tunes[cur].files.size() > 1) {
                ImGui::SetNextItemWidth(w * 0.6f);
                if (ImGui::BeginCombo(T("File###blkmusf", "Файл###blkmusf"), tunes[cur].files[cur_file].f->name.c_str())) {
                    for (int k = 0; k < (int)tunes[cur].files.size(); k++) {
                        ImGui::PushID(k);
                        if (ImGui::Selectable(tunes[cur].files[k].f->name.c_str(), k == cur_file)) b.music = tunes[cur].files[k].value;
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Music value %03X", "Значение музыки %03X"), tunes[cur].files[k].value);
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", T("The files that start this song differ in their other songs", "Файлы, которые запускают эту мелодию, различаются другими мелодиями"));
            }
            ImGui::SetNextItemWidth(w * 0.6f);
            if (ImGui::BeginCombo(T("Room###blkmusr", "Комната###blkmusr"), room_label(b.room).c_str(), ImGuiComboFlags_HeightLargest)) {
                for (const DiscFile& f : disc_.files) {
                    const int rc = f.cat == "rooms" ? room_code_of(f) : -1;
                    if (rc < 0) continue;
                    ImGui::PushID(rc);
                    if (ImGui::Selectable(room_label(f).c_str(), rc == b.room)) b.room = rc;
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Whose music it sets: this room or another one", "Чью музыку задаёт: этой комнаты или другой"));
            ImGui::TreePop();
        }
        break;
    }
    default: break;
    }
    scn_blk_form_look_ = false;
    ImGui::Spacing();
    ImGui::BeginDisabled(why != nullptr);
    const bool add = ImGui::Button(T("Add###blkadd", "Добавить###blkadd"));
    ImGui::EndDisabled();
    if (why && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why);
    ImGui::SameLine();
    if (ImGui::Button(T("Cancel###blkcancel", "Отмена###blkcancel"))) ImGui::CloseCurrentPopup();
    grip_at_["blkcancel"] = {(ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f, (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f};   // (S94) --grow-probe
    if (!add || why) return false;
    std::string no;
    if (!scn_block_add(L, b, b.kind == BLK_MESSAGE && scn_blk_new_text_ ? scn_blk_words_ : nullptr, no)) {
        say_no(E, no);
        return false;
    }
    ImGui::CloseCurrentPopup();
    return true;
}

// 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): checks (--scn-blocks-probe) - each ready block put into Room start of the shown room as its
// form puts it (at the end; one chance block after the first line), the script built, its text read back and built again: the
// same bytes, the same lines of the event, the block found there again; the model put back after each. Then a Wait block added and
// recorded as the frame records a change - one undo step - and undone: the script as before. The report - <shot>.scn_blocks.txt
void App::scn_blocks_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    const Scenario scn0 = E.scn;
    const std::vector<ScriptAtom> atoms0 = E.scn_atoms;
    const std::string script0 = E.script, from0 = E.scn_from, sel0 = E.scn_sel, msg0 = E.msg;
    const bool dirty0 = E.dirty_script;
    const int ev0 = E.scn_ev;
    auto put_back = [&]() {
        E.scn = scn0;
        E.scn_atoms = atoms0;
        E.script = script0;
        E.scn_from = from0;
        E.scn_sel = sel0;
        E.msg = msg0;
        E.dirty_script = dirty0;
        E.scn_ev = ev0;
        E.hist_next.clear();
    };
    auto room_start = [](const Scenario& s) {
        for (int r = 0; r < (int)s.regions.size(); r++)
            for (int k : s.regions[r].subs)
                if (k == 0) return r;
        return -1;
    };
    // the lines of an event in order, indented by depth; the bytes a reference holds read 00 (the built bytes compare the targets)
    std::function<void(const std::vector<ScriptAtom>&, const std::vector<ScnNode>&, int, std::vector<std::string>&, std::vector<const ScnNode*>*)> lines_of;
    lines_of = [&](const std::vector<ScriptAtom>& at, const std::vector<ScnNode>& ns, int d, std::vector<std::string>& out, std::vector<const ScnNode*>* nodes) {
        auto hx = [&](int i) {
            Bytes b = at[i].b;
            for (const ScriptSym& y : at[i].syms)
                for (int q = 0; q < (y.type == 2 ? 4 : 2) && y.at + q < (int)b.size(); q++) b[y.at + q] = 0;
            return hex_of(b);
        };
        for (const ScnNode& n : ns) {
            if (n.k == ScnNode::DATA) continue;
            std::string s(d * 2, ' ');
            if (n.k == ScnNode::IF) {
                s += "if";
                for (int c : n.cond) s += " " + hx(c);
                s += " " + hx(n.atom);
            } else s += (n.k == ScnNode::LOOP ? "loop " : "") + hx(n.atom);
            out.push_back(s);
            if (nodes) nodes->push_back(&n);
            lines_of(at, n.a, d + 1, out, nodes);
            if (n.atom2 >= 0) {
                out.push_back(std::string(d * 2, ' ') + (n.k == ScnNode::IF ? "else " : "end ") + hx(n.atom2));
                if (nodes) nodes->push_back(&n);
            }
            if (n.k == ScnNode::IF) lines_of(at, n.b, d + 1, out, nodes);
        }
    };
    std::string rep = strfmt("%s: ready blocks (02.11.2026, STUDIO_REVIEW_1101 4.2.17)\n", L.c.file->stem.c_str());
    const int rs = room_start(scn0);
    if (rs < 0) {
        rep += "no Room start event\n";
        if (!shot_path.empty()) write_text(u8path(shot_path + ".scn_blocks.txt"), rep);
        return;
    }
    // values that fit the room
    const std::vector<ScriptSym> texts = blk_texts(atoms0);
    const std::vector<BlkItem> items = blk_items();
    const std::vector<CameraRec> cams = cams_now(L.c);
    int cam = -1;
    for (int k = 0; k < (int)cams.size() && cam < 0; k++)
        if (blk_fixed_cam(cams[k])) cam = k;
    if (cam < 0 && !cams.empty()) cam = 0;
    std::string first, before_obj;   // the first line of Room start; the line right before one that acts on the picked object
    bool obj_global0 = false;          // the object picked there is global 0 (then nothing to pick again)
    {
        std::vector<Row> rows;
        rows_of(E, E.scn.regions[rs].nodes, 0, rows);
        if (!rows.empty()) first = row_key(E, rows[0]);
        int sc = 0, sn = 0;
        for (int i = 1; i < (int)rows.size() && before_obj.empty(); i++) {
            const Row &p = rows[i - 1], &r = rows[i];
            if (!p.else_line && p.node().k == ScnNode::CMD) {
                const ScriptAtom& a = E.scn_atoms[p.node().atom];
                if (a.kind == ScriptAtom::OP && a.b.size() >= 4 && a.b[0] == 0x22) { sc = a.b[1]; sn = a.b[2]; }
            }
            if (p.else_line || r.else_line || p.list != r.list || p.node().k != ScnNode::CMD) continue;
            bool need = false;
            if (r.node().k == ScnNode::CMD) {
                const ScnOp* o = scn_op(E.scn_atoms[r.node().atom]);
                need = o && o->needs_object && E.scn_atoms[r.node().atom].b[0] != 0x22;
            } else if (r.node().k == ScnNode::IF)
                for (int c : r.node().cond) {
                    const ScnOp* o = scn_op(E.scn_atoms[c]);
                    need = need || (o && o->needs_object);
                }
            if (need) { before_obj = row_key(E, p); obj_global0 = sc == 1 && sn == 0; }
        }
    }
    std::vector<std::string> l0;   // the lines of Room start as the room has them
    lines_of(atoms0, scn0.regions[rs].nodes, 0, l0, nullptr);
    auto bare = [](std::string s) { return s.erase(0, s.find_first_not_of(' ')); };   // the line without its indent
    struct Case { ScnBlock b; const char* words; std::string what, sel; bool restore = false; };   // restore: the object picked again
    std::vector<Case> cases;
    auto mk = [](int kind) { ScnBlock b; b.kind = kind; return b; };
    { ScnBlock b = mk(BLK_WAIT); b.frames = 45; cases.push_back({b, nullptr, "45 frames", ""}); }
    { ScnBlock b = mk(BLK_FLAG_SET); b.flag = blk_free_signal(atoms0); cases.push_back({b, nullptr, strfmt("flag %d/%d", b.flag / 1000, b.flag % 1000), ""}); }
    { ScnBlock b = mk(BLK_FLAG_CLEAR); b.flag = 2; cases.push_back({b, nullptr, "flag 0/2", ""}); }
    if (!texts.empty()) { ScnBlock b = mk(BLK_MESSAGE); b.text = texts[0]; cases.push_back({b, nullptr, "a text of the room, paused", ""}); }
    { ScnBlock b = mk(BLK_MESSAGE); b.pause = false; cases.push_back({b, "Probe message", "a new text, not paused", ""}); }
    if (!items.empty()) {
        ScnBlock b = mk(BLK_ITEM_GIVE);
        b.item = items[0].bit;
        cases.push_back({b, nullptr, strfmt("%s, flag 11/%d (of %d items held as a flag)", item_name(items[0].id).c_str(), b.item, (int)items.size()), ""});
        b.kind = BLK_ITEM_TAKE;
        cases.push_back({b, nullptr, strfmt("%s, flag 11/%d", item_name(items[0].id).c_str(), b.item), ""});
    }
    if (cam >= 0) {
        ScnBlock b = mk(BLK_CAMERA);
        b.camera = cam;
        b.frames = 60;
        cases.push_back({b, nullptr, strfmt("camera record %d, 2 s, player waits", cam), ""});
        b.hands_off = false;
        b.glide = true;
        cases.push_back({b, nullptr, strfmt("camera record %d, 2 s, glide back", cam), ""});
    }
    { ScnBlock b = mk(BLK_CHANCE); b.chance = 25; cases.push_back({b, nullptr, "25 %, at the end", ""}); }
    if (!first.empty()) { ScnBlock b = mk(BLK_CHANCE); b.chance = 60; cases.push_back({b, nullptr, "60 %, after the first line", first}); }
    if (!before_obj.empty()) {
        ScnBlock b = mk(BLK_CHANCE);
        b.chance = 10;
        cases.push_back({b, nullptr, "10 %, right before a line that acts on the picked object (after " + before_obj + ")", before_obj, !obj_global0});
    }
    ScnRoomNames rn;
    scn_room_names(atoms0, rn);
    int good = 0, bad = 0;
    for (const Case& c : cases) {
        put_back();
        E.scn_ev = rs;
        E.scn_sel = c.sel;
        const std::string head = strfmt("%s (%s): ", scn_block_name(c.b.kind), c.what.c_str());
        // the block's own lines as it builds them (a new text's reference reads 00 anyway)
        std::vector<ScriptAtom> tmp = atoms0;
        std::vector<ScnNode> want_ns;
        ScnBlock bb = c.b;
        if (c.words) bb.text.tnew = 1 << 30;
        std::string err;
        scn_block_build(tmp, bb, want_ns, err);
        std::vector<std::string> want;
        lines_of(tmp, want_ns, 0, want, nullptr);
        std::string why;
        if (!scn_block_add(L, c.b, c.words, why)) {
            rep += head + "FAIL - not added: " + why + "\n";
            bad++;
            continue;
        }
        Bytes sec, sec2;
        const bool built = script_assemble(E.scn_im, E.scn_atoms, sec, err);
        std::vector<ScriptAtom> back;   // the text read back, built again, its tree again
        const bool read = script_from_text(E.scn_im, E.script, back, err) && script_assemble(E.scn_im, back, sec2, err);
        const Scenario s2 = read ? scn_parse(E.scn_im, back) : Scenario();
        const int r1 = room_start(E.scn), r2 = room_start(s2);
        std::vector<std::string> l1, l2;
        std::vector<const ScnNode*> n1;
        if (r1 >= 0) lines_of(E.scn_atoms, E.scn.regions[r1].nodes, 0, l1, &n1);
        if (r2 >= 0) lines_of(back, s2.regions[r2].nodes, 0, l2, nullptr);
        int at = -1;   // where the block's lines are in the lines read back (at any depth)
        for (size_t i = 0; i + want.size() <= l2.size() && at < 0; i++) {
            bool m = true;
            for (size_t k = 0; k < want.size() && m; k++) m = bare(l2[i + k]) == want[k];
            if (m) at = (int)i;
        }
        int pc = -1;   // a chance block found by its shape in the lines read back (at any depth)
        std::function<void(const std::vector<ScnNode>&)> find_pc = [&](const std::vector<ScnNode>& ns) {
            for (int i = 0; i < (int)ns.size(); i++) {
                pc = std::max(pc, scn_chance_at(back, ns, i));
                find_pc(ns[i].a);
                find_pc(ns[i].b);
            }
        };
        if (c.b.kind == BLK_CHANCE && r2 >= 0) find_pc(s2.regions[r2].nodes);
        const bool same_bytes = built && read && sec == sec2, same_lines = !l1.empty() && l1 == l2;
        const bool count_ok = l1.size() == l0.size() + want.size() || (c.b.kind == BLK_CHANCE && l1.size() == l0.size() + want.size() + 1);
        // a chance block: one more line - the object picked again after its If (a later line acts on it)
        const bool restored = c.b.kind == BLK_CHANCE && l1.size() == l0.size() + want.size() + 1;
        const bool ok = built && read && same_bytes && same_lines && count_ok && at >= 0 && (c.b.kind != BLK_CHANCE || pc == std::clamp(c.b.chance, 1, 99)) &&
                        (!c.restore || restored);
        (ok ? good : bad)++;
        rep += head + (ok ? "OK" : "FAIL") +
               strfmt(" - %d line(s) at line %d of Room start (%d lines now); script section %d bytes; built %s, read back %s, same bytes %s, "
                      "same lines %s",
                      (int)want.size(), at, (int)l1.size(), (int)sec.size(), built ? "yes" : "no", read ? "yes" : "no", same_bytes ? "yes" : "no",
                      same_lines ? "yes" : "no");
        if (c.b.kind == BLK_CHANCE) rep += strfmt(", found again as With chance %d %%%s", pc, restored ? ", the object picked again after it" : "");
        if (!err.empty() && !ok) rep += ", " + err;
        rep += "\n";
        // its lines: the words and the bytes (a reference reads 00 here, its target is built in)
        ScnCtx nm;
        scn_ctx_bind(nm, rn);
        nm.text = [&](const ScriptSym& sy) { return script_text_quote(E.scn_atoms, sy, 48, true); };   // (b2b_wording) the font's signs
        nm.flag = [this](int k) { return in_english([&] { return flag_name(k); }); };
        nm.sub = [](int k) { return strfmt("subroutine %d", k); };
        const int extra = restored ? 1 : 0;
        for (int i = at; at >= 0 && i < at + (int)want.size() + extra && i < (int)n1.size(); i++) {
            const ScnNode& n = *n1[i];
            std::string t;
            if (n.k == ScnNode::IF) {
                std::vector<const ScriptAtom*> ca;
                for (int k : n.cond) ca.push_back(&E.scn_atoms[k]);
                t = scn_if_phrase(ca, E.scn_atoms[n.atom], nm);
            } else {
                const ScriptAtom& a = E.scn_atoms[n.atom];
                t = scn_line_phrase(a, nm);
                if (a.kind == ScriptAtom::OP && a.b.size() >= 4 && a.b[0] == 0x22) { nm.sel_cat = a.b[1]; nm.sel_num = a.b[2]; }
            }
            rep += strfmt("    %-44s | %s\n", t.c_str(), l1[i].c_str());
        }
    }
    // one undo step: a Wait block added as from its form, the change recorded as the frame records it, then undone
    put_back();
    E.scn_ev = rs;
    E.scn_sel.clear();
    room_flush(L);   // anything not recorded yet (nothing: the probe starts on the room as read)
    const size_t u0 = E.undo.size();
    ScnBlock wb = mk(BLK_WAIT);
    wb.frames = 30;
    std::string why;
    const bool added = scn_block_add(L, wb, nullptr, why);
    const bool changed = E.script != script0;
    room_flush(L);
    const std::string want_name = T("Add ", "Добавление: ") + std::string(blk_label(BLK_WAIT));
    const bool one = added && changed && E.undo.size() == u0 + 1 && E.undo.back().what == want_name;
    const std::string step = E.undo.empty() ? std::string() : E.undo.back().what;
    const size_t u1 = E.undo.size();
    hist_undo();
    const bool undone = E.script == script0;
    E.redo.clear();
    rep += strfmt("undo: Wait added %s, history steps %d -> %d (\"%s\"), one step %s; undone: the script as before %s\n", added ? "yes" : ("no: " + why).c_str(),
                  (int)u0, (int)u1, step.c_str(), one ? "yes" : "NO", undone ? "yes" : "NO");
    if (one && undone) good++;
    else bad++;
    put_back();
    scenario_refresh(L);
    scenario_view_sync(L);
    rep += strfmt("model put back: %s\nresult: %d ok, %d failed\n", E.script == script0 ? "yes" : "NO", good, bad);
    if (!shot_path.empty()) write_text(u8path(shot_path + ".scn_blocks.txt"), rep);
}

namespace {
// 02.11.2026 (4.2 rest, b2b): checks - the lines of an event in order as hex (a reference reads 00), indented by depth, as
// scn_blocks_probe lists them
void probe_lines(const std::vector<ScriptAtom>& at, const std::vector<ScnNode>& ns, int d, std::vector<std::string>& out) {
    auto hx = [&](int i) {
        Bytes b = at[i].b;
        for (const ScriptSym& y : at[i].syms)
            for (int q = 0; q < (y.type == 2 ? 4 : 2) && y.at + q < (int)b.size(); q++) b[y.at + q] = 0;
        return hex_of(b);
    };
    for (const ScnNode& n : ns) {
        if (n.k == ScnNode::DATA) continue;
        std::string s(d * 2, ' ');
        if (n.k == ScnNode::IF) {
            s += "if";
            for (int c : n.cond) s += " " + hx(c);
            s += " " + hx(n.atom);
        } else s += (n.k == ScnNode::LOOP ? "loop " : "") + hx(n.atom);
        out.push_back(s);
        probe_lines(at, n.a, d + 1, out);
        if (n.atom2 >= 0) out.push_back(std::string(d * 2, ' ') + (n.k == ScnNode::IF ? "else " : "end ") + hx(n.atom2));
        if (n.k == ScnNode::IF) probe_lines(at, n.b, d + 1, out);
    }
}

int probe_room_start(const Scenario& s) {
    for (int r = 0; r < (int)s.regions.size(); r++)
        for (int k : s.regions[r].subs)
            if (k == 0) return r;
    return -1;
}
}  // namespace

// 02.11.2026 (4.2 rest, 17f): checks (--scn-music-probe) - the songs the Room music block offers (the program's table read,
// each song by the tree's name, its files and values), music blocks put into Room start as the form puts them: the script built,
// its text read back and built again (the same bytes, the block's line found there), the play button's song rendered as the
// song player renders it (not sent to the speakers), one undo step. The model put back after each. <shot>.scn_music.txt
void App::scn_music_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    const Scenario scn0 = E.scn;
    const std::vector<ScriptAtom> atoms0 = E.scn_atoms;
    const std::string script0 = E.script, from0 = E.scn_from, sel0 = E.scn_sel, msg0 = E.msg;
    const bool dirty0 = E.dirty_script;
    const int ev0 = E.scn_ev;
    auto put_back = [&]() {
        E.scn = scn0;
        E.scn_atoms = atoms0;
        E.script = script0;
        E.scn_from = from0;
        E.scn_sel = sel0;
        E.msg = msg0;
        E.dirty_script = dirty0;
        E.scn_ev = ev0;
        E.hist_next.clear();
    };
    std::string rep = strfmt("%s: Room music block (02.11.2026, 4.2 rest, 17f)\n", L.c.file->stem.c_str());
    const std::vector<BlkTune>& tunes = blk_tunes();
    int nfiles = 0;
    for (const BlkTune& t : tunes) nfiles += (int)t.files.size();
    rep += strfmt("library ready %s; program's table: %d groups; songs offered %d (files %d)\n", lib_.ready.load() ? "yes" : "no", blk_tunes_groups_,
                  (int)tunes.size(), nfiles);
    for (const BlkTune& t : tunes) {
        rep += "  " + t.name + ":";
        for (const BlkTune::File& fl : t.files) rep += strfmt(" %03X=%s#%d", fl.value, fl.f->stem.c_str(), fl.seq);
        rep += "\n";
    }
    const int rs = probe_room_start(scn0);
    const int here = room_code_of(*L.c.file);
    int good = 0, bad = 0;
    if (rs < 0 || tunes.empty()) {
        rep += rs < 0 ? "no Room start event\n" : "no songs\n";
        bad++;
    } else {
        std::vector<std::string> l0;
        probe_lines(atoms0, scn0.regions[rs].nodes, 0, l0);
        struct Case { ScnBlock b; std::string what; };
        std::vector<Case> cases;
        auto mk = [&](int value, bool entry, int room) { ScnBlock b; b.kind = BLK_MUSIC; b.music = value; b.on_entry = entry; b.room = room; return b; };
        cases.push_back({mk(tunes[0].files[0].value, true, here), tunes[0].name + ", this room, starts as the player comes in"});
        for (const BlkTune& t : tunes)
            if (t.files.size() > 1) {
                cases.push_back({mk(t.files[1].value, false, here), t.name + " from its 2nd file " + t.files[1].f->stem + " (More), Music line starts it"});
                break;
            }
        cases.push_back({mk(0x0FFF, true, here), "None, this room"});
        cases.push_back({mk(tunes.back().files[0].value, true, 0x106), tunes.back().name + ", room ST106 (More)"});
        for (const Case& c : cases) {
            put_back();
            E.scn_ev = rs;
            E.scn_sel.clear();
            std::vector<ScriptAtom> tmp = atoms0;
            std::vector<ScnNode> want_ns;
            std::string err, why;
            scn_block_build(tmp, c.b, want_ns, err);
            std::vector<std::string> want;
            probe_lines(tmp, want_ns, 0, want);
            if (!scn_block_add(L, c.b, nullptr, why)) {
                rep += c.what + ": FAIL - not added: " + why + "\n";
                bad++;
                continue;
            }
            Bytes sec, sec2;
            const bool built = script_assemble(E.scn_im, E.scn_atoms, sec, err);
            std::vector<ScriptAtom> back;
            const bool read = script_from_text(E.scn_im, E.script, back, err) && script_assemble(E.scn_im, back, sec2, err);
            const Scenario s2 = read ? scn_parse(E.scn_im, back) : Scenario();
            const int r1 = probe_room_start(E.scn), r2 = probe_room_start(s2);
            std::vector<std::string> l1, l2;
            if (r1 >= 0) probe_lines(E.scn_atoms, E.scn.regions[r1].nodes, 0, l1);
            if (r2 >= 0) probe_lines(back, s2.regions[r2].nodes, 0, l2);
            int at = -1;
            for (size_t i = 0; i < l2.size() && at < 0 && want.size() == 1; i++)
                if (l2[i].substr(l2[i].find_first_not_of(' ')) == want[0]) at = (int)i;
            const bool ok = built && read && sec == sec2 && !l1.empty() && l1 == l2 && l1.size() == l0.size() + 1 && at >= 0;
            (ok ? good : bad)++;
            rep += strfmt("%s: %s - line %d of Room start (%d lines now): %s; built %s, read back %s, same bytes %s, same lines %s\n", c.what.c_str(),
                          ok ? "OK" : "FAIL", at, (int)l1.size(), want.empty() ? "-" : want[0].c_str(), built ? "yes" : "no", read ? "yes" : "no",
                          built && read && sec == sec2 ? "yes" : "no", l1 == l2 ? "yes" : "no");
        }
        // the play button: the song of three values as the song player renders it (not sent to the speakers)
        for (int i : {0, (int)tunes.size() / 2, (int)tunes.size() - 1}) {
            size_t frames = 0;
            const int v = tunes[i].files[0].value;
            const bool played = scn_music_play(v, false, &frames);
            (played ? good : bad)++;
            rep += strfmt("play %03X (%s): %s - %s, %.1f s\n", v, tunes[i].name.c_str(), played ? "OK" : "FAIL", played ? scn_mus_what_.c_str() : "-",
                          frames / 44100.0);
        }
        // one undo step: a block added as from its form, the change recorded as the frame records it, then undone
        put_back();
        E.scn_ev = rs;
        E.scn_sel.clear();
        room_flush(L);
        const size_t u0 = E.undo.size();
        std::string why;
        const bool added = scn_block_add(L, mk(tunes[0].files[0].value, true, here), nullptr, why);
        room_flush(L);
        const std::string want_name = T("Add ", "Добавление: ") + std::string(blk_label(BLK_MUSIC));
        const bool one = added && E.undo.size() == u0 + 1 && E.undo.back().what == want_name;
        const std::string step = E.undo.empty() ? std::string() : E.undo.back().what;
        const size_t u1 = E.undo.size();
        hist_undo();
        const bool undone = E.script == script0;
        E.redo.clear();
        (one && undone ? good : bad)++;
        rep += strfmt("undo: added %s, history steps %d -> %d (\"%s\"), one step %s; undone: the script as before %s\n", added ? "yes" : ("no: " + why).c_str(),
                      (int)u0, (int)u1, step.c_str(), one ? "yes" : "NO", undone ? "yes" : "NO");
    }
    put_back();
    scenario_refresh(L);
    scenario_view_sync(L);
    if (!tunes.empty()) scn_blk_.music = tunes[0].files[0].value;   // the form opened for the shot shows a song picked
    rep += strfmt("model put back: %s\nresult: %d ok, %d failed\n", E.script == script0 ? "yes" : "NO", good, bad);
    if (!shot_path.empty()) write_text(u8path(shot_path + ".scn_music.txt"), rep);
}

// 02.11.2026 (4.2 rest, b2b): checks (--scn-chance-del-probe) - chance blocks put into Room start (one with a Wait inside, one
// right before a line that acts on the picked object - its builder picks the object again after the If), the If deleted as the
// list's Delete does it (the setup lines and that line with it: Room start as before, one undo step, undone: the block back),
// one setup line deleted alone (only it goes), a Wait deleted alone. <shot>.scn_chance_del.txt
void App::scn_chance_del_probe(Loaded& L) {
    RoomEdit& E = L.ed;
    const Scenario scn0 = E.scn;
    const std::vector<ScriptAtom> atoms0 = E.scn_atoms;
    const std::string script0 = E.script, from0 = E.scn_from, sel0 = E.scn_sel, msg0 = E.msg;
    const bool dirty0 = E.dirty_script;
    const int ev0 = E.scn_ev;
    auto put_back = [&]() {
        E.scn = scn0;
        E.scn_atoms = atoms0;
        E.script = script0;
        E.scn_from = from0;
        E.scn_sel = sel0;
        E.msg = msg0;
        E.dirty_script = dirty0;
        E.scn_ev = ev0;
        E.hist_next.clear();
    };
    std::string rep = strfmt("%s: deleting a chance block (02.11.2026, 4.2 rest, b2b)\n", L.c.file->stem.c_str());
    const int rs = probe_room_start(scn0);
    int good = 0, bad = 0;
    auto lines_now = [&]() {
        std::vector<std::string> l;
        const int r = probe_room_start(E.scn);
        if (r >= 0) probe_lines(E.scn_atoms, E.scn.regions[r].nodes, 0, l);
        return l;
    };
    if (rs < 0) {
        rep += "no Room start event\n";
        bad++;
    } else {
        const std::vector<std::string> l0 = lines_now();
        // the line right before one that acts on the picked object (scn_blocks_probe's 10 % case)
        std::string before_obj;
        {
            std::vector<Row> rows;
            rows_of(E, E.scn.regions[rs].nodes, 0, rows);
            int sc = 0, sn = 0;
            for (int i = 1; i < (int)rows.size() && before_obj.empty(); i++) {
                const Row &p = rows[i - 1], &r = rows[i];
                if (!p.else_line && p.node().k == ScnNode::CMD) {
                    const ScriptAtom& a = E.scn_atoms[p.node().atom];
                    if (a.kind == ScriptAtom::OP && a.b.size() >= 4 && a.b[0] == 0x22) { sc = a.b[1]; sn = a.b[2]; }
                }
                if (p.else_line || r.else_line || p.list != r.list || p.node().k != ScnNode::CMD || r.node().k != ScnNode::CMD) continue;
                const ScnOp* o = scn_op(E.scn_atoms[r.node().atom]);
                if (o && o->needs_object && E.scn_atoms[r.node().atom].b[0] != 0x22 && !(sc == 1 && sn == 0)) before_obj = row_key(E, p);
            }
        }
        struct Case { std::string what, sel; bool inner; };
        std::vector<Case> cases = {{"30 % at the end, a Wait inside", "", true}};
        if (!before_obj.empty()) cases.push_back({"10 % before a line that acts on the picked object (after " + before_obj + ")", before_obj, false});
        for (const Case& c : cases) {
            put_back();
            E.scn_ev = rs;
            E.scn_sel = c.sel;
            room_flush(L);
            ScnBlock b;
            b.kind = BLK_CHANCE;
            b.chance = c.inner ? 30 : 10;
            std::string why;
            bool ok = scn_block_add(L, b, nullptr, why);
            const std::string if_key = E.scn_sel;   // the block's If is picked after it
            if (ok && c.inner) {
                ScnBlock w;
                w.kind = BLK_WAIT;
                w.frames = 15;
                ok = scn_block_add(L, w, nullptr, why);
            }
            room_flush(L);
            const std::vector<std::string> l1 = lines_now();
            // 02.11.2026 (b2b fixes): Duplicate of the If (Ctrl+D through the clipboard's text) - the whole block once more (its
            // setup lines with it), one step; undone
            int dup_n = -1;
            bool dup_one = false, dup_back = false;
            if (ok) {
                const size_t d0 = E.undo.size();
                E.scn_sel = if_key;
                std::string dwhy;
                json j = scn_clip_make(L, dwhy);
                if (!j.is_null()) {
                    j = json::parse(j.dump());
                    j["dcme_clipboard"] = 1;
                    if (scn_clip_paste(L, j, dwhy, true)) {
                        room_flush(L);
                        dup_n = (int)lines_now().size() - (int)l1.size();
                        dup_one = E.undo.size() == d0 + 1;
                        hist_undo();
                        dup_back = lines_now() == l1;
                        E.redo.clear();
                    }
                }
                if (dup_n < 0) rep += "  not duplicated: " + dwhy + "\n";
            }
            const bool dup = dup_n == (int)l1.size() - (int)l0.size() && dup_one && dup_back;
            const size_t u0 = E.undo.size();
            int pc = -1;
            const bool del = ok && scn_delete_line(L, if_key, &pc);
            room_flush(L);
            const std::vector<std::string> l2 = lines_now();
            const std::string step = E.undo.empty() ? std::string() : E.undo.back().what;
            const bool one = del && E.undo.size() == u0 + 1 && step == strfmt(T("Delete chance block %d %%", "Удаление: С шансом %d %%"), b.chance);
            hist_undo();
            const bool back_again = lines_now() == l1;
            E.redo.clear();
            const bool pass = ok && del && pc == b.chance && l2 == l0 && one && back_again && dup;
            (pass ? good : bad)++;
            rep += strfmt("%s: %s - Room start %d lines, with the block %d, after Delete of its If %d (as before %s); history steps %d -> %d (\"%s\"), "
                          "one step %s; undone: the block back %s\n",
                          c.what.c_str(), pass ? "OK" : "FAIL", (int)l0.size(), (int)l1.size(), (int)l2.size(), l2 == l0 ? "yes" : "NO", (int)u0,
                          (int)E.undo.size() + 1, step.c_str(), one ? "yes" : "NO", back_again ? "yes" : "NO");
            if (!ok) rep += "  not added: " + why + "\n";
            rep += strfmt("  Duplicate of its If: %+d lines (the block %d), one step %s, undone %s\n", dup_n, (int)l1.size() - (int)l0.size(),
                          dup_one ? "yes" : "NO", dup_back ? "yes" : "NO");
            for (size_t i = 0; i < l1.size(); i++)
                if (std::find(l0.begin(), l0.end(), l1[i]) == l0.end()) rep += "    with the block: " + l1[i] + "\n";
        }
        // a setup line alone, a Wait alone: only that line goes
        for (int alone = 0; alone < 2; alone++) {
            put_back();
            E.scn_ev = rs;
            E.scn_sel.clear();
            room_flush(L);
            ScnBlock b;
            b.kind = alone == 0 ? BLK_CHANCE : BLK_WAIT;
            b.chance = 40;
            std::string why;
            const bool ok = scn_block_add(L, b, nullptr, why);
            room_flush(L);
            const std::vector<std::string> l1 = lines_now();
            std::string key;   // the Random number line of the block, or the Wait
            {
                std::vector<Row> rows;
                rows_of(E, E.scn.regions[rs].nodes, 0, rows);
                for (const Row& r : rows)
                    if (!r.else_line && r.node().k == ScnNode::CMD && E.scn_atoms[r.node().atom].old < 0) {
                        const Bytes& x = E.scn_atoms[r.node().atom].b;
                        if (!x.empty() && x[0] == (alone == 0 ? 0x27 : 0x02)) key = row_key(E, r);
                    }
            }
            int pc = 0;
            const bool del = ok && !key.empty() && scn_delete_line(L, key, &pc);
            room_flush(L);
            const std::vector<std::string> l2 = lines_now();
            const bool pass = del && pc == -1 && l2.size() + 1 == l1.size();
            (pass ? good : bad)++;
            rep += strfmt("%s deleted alone: %s - Room start %d lines with it, %d after (one line less %s)\n", alone == 0 ? "the Random number line of a chance block" : "a Wait",
                          pass ? "OK" : "FAIL", (int)l1.size(), (int)l2.size(), l2.size() + 1 == l1.size() ? "yes" : "NO");
            hist_undo();
            hist_undo();
            E.redo.clear();
        }
    }
    put_back();
    scenario_refresh(L);
    scenario_view_sync(L);
    rep += strfmt("model put back: %s\nresult: %d ok, %d failed\n", E.script == script0 ? "yes" : "NO", good, bad);
    if (!shot_path.empty()) write_text(u8path(shot_path + ".scn_chance_del.txt"), rep);
}

// ---------------------------------------------------------------- the panel
// 08.11.2026 (S21, audit D8: Doors and Zones - a list with an inspector): one field of a script line - by name from a list where
// it has one (a flag, a subroutine, a kind, an item, a lock, a room), a place, a turn, a text; the Script panel's and the Doors /
// Zones panel's (it was the Script panel's lambda). true - changed (the caller commits)
bool App::scn_field_ui(Loaded& L, ScriptAtom& a, const ScnField& f, const ScnCtx& nm, const std::map<int, std::string>& sub_ui) {
    RoomEdit& E = L.ed;
    bool changed = false;
    ImGui::PushID(f.at * 64 + f.t);
    int v = scn_get(a, f);
    const char* lb = scn_label(f.name);   // 02.11.2026 (4.2 rest, F16): the label in the UI's language (f.name stays the rule)
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
    // 02.11.2026 (4.2.16): the flag numbers of an item, an enemy, a door - by name from their bank's list
    const int fb = (a.b[0] == 0x28 && a.b.size() >= 44 && a.b[2] == 4 && f.at == 32) ? 7
                   : (a.b[0] == 0x20 && f.at == 4)                                    ? 4
                   : (a.b[0] == 0x28 && a.b.size() >= 48 && a.b[2] == 0 && f.at == 39) ? 9
                                                                                       : -1;
    if (fb >= 0) {
        int k = fb * 1000 + v;
        if (flag_pick(lb, k, fb, fb, fb == 7 ? flags_bits7_ : 0, ImGui::GetContentRegionAvail().x * 0.6f)) {
            scn_set(a, f, k % 1000);
            changed = true;
        }
        ImGui::PopID();
        return changed;
    }
    switch (f.t) {
    case FT_FLAG: {
        // 02.11.2026 (4.2.16): the flag by name from a list with a search (any bank and bit; the numbers dim after the name)
        int k = std::clamp(v / 1000, 0, 255) * 1000 + std::clamp(v % 1000, 0, 255);
        if (flag_pick(lb, k, 0, 15, 0, ImGui::GetContentRegionAvail().x * 0.6f)) { scn_set(a, f, k); changed = true; }
        break;
    }
    case FT_SUB: {
        // 09.12.2026 (S115): each routine with its number before its name (scn_routine_names: two can have one name)
        auto su = sub_ui.find(v);
        const std::string cur_t = su != sub_ui.end() ? strfmt("%d  %s", v, su->second.c_str()) : nm.sub(v);
        if (ImGui::BeginCombo(lb, cur_t.c_str(), ImGuiComboFlags_HeightLargest)) {
            for (auto& kv : sub_ui)
                if (ImGui::Selectable(strfmt("%d  %s###sub%d", kv.first, kv.second.c_str(), kv.first).c_str(), kv.first == v)) {
                    scn_set(a, f, kv.first);
                    changed = true;
                }
            ImGui::EndCombo();
        }
        break;
    }
    case FT_KIND: {
        static const int kinds[] = {1, 2, 3, 4, 5, 7, 8};
        const std::string cur_t = enemy_kind_name(v).empty() ? std::to_string(v) : enemy_kind_name(v);
        if (ImGui::BeginCombo(lb, cur_t.c_str(), ImGuiComboFlags_HeightLargest)) {
            for (int k : kinds)
                if (ImGui::Selectable(enemy_kind_name(k).c_str(), k == v)) { scn_set(a, f, k); changed = true; }
            ImGui::EndCombo();
        }
        break;
    }
    case FT_XYZ: {
        int xyz[3] = {(int)(int16_t)le16(&a.b[f.at]), (int)(int16_t)le16(&a.b[f.at + 2]), (int)(int16_t)le16(&a.b[f.at + 4])};
        // 02.11.2026 (4.2.22): a place in the room - the one position field (metres, up positive); a speed or a spin stays numbers
        const bool place = scn_place_field(f.name);   // 02.11.2026 (b2 fixes): one rule with the line's words
        if (place ? pos_field(lb, xyz, "xyz") : ImGui::InputInt3(lb, xyz)) {
            for (int k = 0; k < 3; k++) put16(&a.b[f.at + k * 2], (uint16_t)(int16_t)std::clamp(xyz[k], -32768, 32767));
            changed = true;
        }
        break;
    }
    case FT_TURN: {
        int deg = (int)lround(v * 360.0 / 4096.0);
        if (ImGui::SliderInt(lb, &deg, -180, 180, "%d°")) { scn_set(a, f, (int)lround(deg * 4096.0 / 360.0)); changed = true; }   // 02.11.2026 (b2 fixes): "°" as every turn
        break;
    }
    case FT_FRAMES: {
        if (ImGui::InputInt(lb, &v, 1, 30)) { scn_set(a, f, std::clamp(v, 0, 65535)); changed = true; }
        ImGui::SameLine();
        ImGui::TextDisabled("%.1f s", v / 30.0);
        break;
    }
    case FT_SELCAT: {
        if (ImGui::BeginCombo(lb, scn_cat_object(v), ImGuiComboFlags_HeightLargest)) {
            for (int k = 0; k <= 8; k++)
                if (ImGui::Selectable(scn_cat_object(k), k == v)) { scn_set(a, f, k); changed = true; }
            ImGui::EndCombo();
        }
        break;
    }
    case FT_FIELD: {
        const std::string cn = scn_field_name(nm.sel_cat, v);
        if (ImGui::BeginCombo(lb, cn.empty() ? strfmt("field %d", v).c_str() : cn.c_str(), ImGuiComboFlags_HeightLargest)) {
            for (int k : scn_fields_of(nm.sel_cat))
                if (ImGui::Selectable(scn_field_name(nm.sel_cat, k).c_str(), k == v)) { scn_set(a, f, k); changed = true; }
            ImGui::EndCombo();
        }
        break;
    }
    case FT_ENUM:
    case FT_ENUM16: {
        auto items = scn_names(f.names);
        if (a.b[0] == 0x3A && !strcmp(f.name, "mode")) {   // the modes of the actor's kind
            const int k = nm.sel_num == 10 ? 1 : (nm.actor_kind ? nm.actor_kind(nm.sel_num) : -1);
            items = scn_names(k == 2 ? "0=hold|1=walk to|2=run to|3=stalk to|4=leap to|5=pounce at Regina|7=finish the motion|9=face|10=trot to"
                                     : f.names);
        }
        std::string cn = strfmt("%d", v);
        for (auto& kv : items) if (kv.first == v) cn = kv.second;
        if (ImGui::BeginCombo(lb, cn.c_str(), ImGuiComboFlags_HeightLargest)) {
            for (auto& kv : items)
                if (ImGui::Selectable(kv.second.c_str(), kv.first == v)) { scn_set(a, f, kv.first); changed = true; }
            ImGui::EndCombo();
        }
        break;
    }
    case FT_BITS: {
        ImGui::TextUnformatted(lb);
        for (auto& kv : scn_names(f.names)) {
            bool on = (v & kv.first) != 0;
            ImGui::SameLine();
            if (checkbox(kv.second.c_str(), &on)) { scn_set(a, f, on ? (v | kv.first) : (v & ~kv.first)); changed = true; }
        }
        break;
    }
    case FT_PTR: {
        // 02.11.2026 (4.2.16): what is at the address (a piece's mesh group, a motion, a model), the address dim
        const std::string pn = scn_ptr_name(L.c, a, f, (uint32_t)v);
        if (pn.empty()) ImGui::TextDisabled("%s: %08X", lb, (uint32_t)v);
        else {
            ImGui::Text("%s: %s", lb, pn.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("%08X", (uint32_t)v);
        }
        break;
    }
    case FT_TEXT: {
        auto it = std::find_if(a.syms.begin(), a.syms.end(), [&](const ScriptSym& sy) { return sy.at == f.at; });
        int si = -1;
        if (it != a.syms.end())
            for (int k = 0; k < (int)E.scn_atoms.size() && si < 0; k++) {
                const ScriptAtom& s2 = E.scn_atoms[k];
                if (s2.kind != ScriptAtom::STRING) continue;
                if (it->tnew >= 0 ? s2.nid == it->tnew
                                  : (s2.old >= 0 && it->target >= (uint32_t)s2.old && it->target < (uint32_t)s2.old + s2.old_len))
                    si = k;
            }
        if (si < 0) {
            ImGui::TextDisabled("%s", it != a.syms.end() ? nm.text(*it).c_str() : "(text)");
            // 02.11.2026 (4.2 rest, b2b_wording, finding 24): a text of the game that starts in data - not edited here, in All texts
            if (it != a.syms.end())
                if (const int tj = sym_text_index(L, E.scn_atoms, *it); tj >= 0) texts_jump_button(L, tj);
            break;
        }
        ScriptAtom& st = E.scn_atoms[si];
        auto text_input = [&](std::string& buf) {
            const bool ch = ImGui::InputTextMultiline(
                "##msg", buf.data(), buf.capacity() + 1, ImVec2(-1, ImGui::GetTextLineHeight() * 4.5f), ImGuiInputTextFlags_CallbackResize,
                [](ImGuiInputTextCallbackData* d) {
                    if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
                        auto* str = (std::string*)d->UserData;
                        str->resize(d->BufTextLen);
                        d->Buf = str->data();
                    }
                    return 0;
                },
                &buf);
            // 02.11.2026 (4.2 rest, b2b fixes): the signs of its {#N} codes, as the line in the list shows them
            if (ImGui::IsItemHovered() && !ImGui::IsItemActive())
                if (const std::string lg = font_sign_legend(buf); !lg.empty()) ImGui::SetTooltip("%s", lg.c_str());
            return ch;
        };
        int ti = -1;   // the game's text in Texts (texts.json numbering)
        if (st.old >= 0)
            for (size_t k = 0; k < L.c.room.strings.size(); k++)
                if (L.c.room.strings[k].off - L.c.room.script_off == (uint32_t)st.old + st.text_from) ti = (int)k;
        if (st.old < 0 || ti < 0) {   // a new text, or one Texts does not list: kept in the script, re-encoded on every change
            const std::string key = akey(st);
            if (E.scn_tkey != key) {
                Bytes tb(st.b.begin() + std::min<size_t>(st.text_from, st.b.size()), st.b.end());
                std::vector<uint16_t> codes(tb.size() / 2);
                for (size_t k = 0; k < codes.size(); k++) codes[k] = le16(&tb[k * 2]);
                E.scn_tbuf = decode_text(codes.data(), codes.size());
                E.scn_tkey = key;
            }
            if (text_input(E.scn_tbuf)) {
                std::vector<uint16_t> codes;
                std::string err;
                if (encode_text(E.scn_tbuf, codes, err) && script_set_text(st, codes, err)) changed = true;
                else E.msg = err;
            }
        } else {            // the game's text: the same as in Texts (saved with the script)
            if (ti >= (int)E.texts.size()) { ImGui::TextWrapped("%s", nm.text(*it).c_str()); break; }
            if (text_input(E.texts[ti])) E.dirty_texts = true;
            texts_jump_button(L, ti);   // 02.11.2026 (4.2 rest, b2b_wording, finding 24)
        }
        break;
    }
    case FT_ITEM: {
        auto iname = [](int id) {   // 02.11.2026 (b2b_wording, finding 24): the font's codes as their signs (item_title)
            if (id == 0xFF) return std::string("random item");
            const std::string n = item_title(id);
            return n.empty() ? strfmt("item %d", id) : n;
        };
        if (ImGui::BeginCombo(lb, iname(v).c_str(), ImGuiComboFlags_HeightLargest)) {
            for (int id = 1; id < 0x70; id++) {
                const std::string n = item_title(id);
                if (n.empty()) continue;
                ImGui::PushID(id);
                if (ImGui::Selectable(n.c_str(), id == v)) { scn_set(a, f, id); changed = true; }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        break;
    }
    case FT_LOCK: {
        if (ImGui::BeginCombo(lb, scn_lock_name(v).c_str(), ImGuiComboFlags_HeightLargest)) {
            static const int locks[] = {0, 1, 2, 3, 6, 7, 8, 0xFD, 0xFE, 0xFF};
            for (int k : locks)
                if (ImGui::Selectable(scn_lock_name(k).c_str(), k == v)) { scn_set(a, f, k); changed = true; }
            ImGui::Separator();
            for (int id = 9; id < 0x70; id++) {   // a key item: used up when the door opens
                const std::string n = item_name(id);
                if (n.empty()) continue;
                ImGui::PushID(id);
                if (ImGui::Selectable(("needs " + n).c_str(), id == v)) { scn_set(a, f, id); changed = true; }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        break;
    }
    case FT_ROOMCODE: {
        uint16_t rc = (uint16_t)v;
        if (ImGui::InputScalar(lb, ImGuiDataType_U16, &rc, nullptr, nullptr, "%X", ImGuiInputTextFlags_CharsHexadecimal)) {
            scn_set(a, f, rc);
            changed = true;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%s", room_label(rc).c_str());   // 02.11.2026 (4.2.16): the room as the tree names it
        break;
    }
    case FT_QUAD: {
        // corners in the order of the game's data (x, z); moving them in the 3D view is the next step
        ImGui::TextUnformatted(lb);
        for (int k = 0; k < 4 && (size_t)f.at + k * 4 + 4 <= a.b.size(); k++) {
            int xz[2] = {(int)(int16_t)le16(&a.b[f.at + k * 4]), (int)(int16_t)le16(&a.b[f.at + k * 4 + 2])};
            ImGui::PushID(k);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
            if (pos_field(strfmt(T("corner %d", "угол %d"), k).c_str(), xz, "xz")) {   // 02.11.2026 (4.2.22): the one position field
                put16(&a.b[f.at + k * 4], (uint16_t)(int16_t)std::clamp(xz[0], -32768, 32767));
                put16(&a.b[f.at + k * 4 + 2], (uint16_t)(int16_t)std::clamp(xz[1], -32768, 32767));
                changed = true;
            }
            ImGui::PopID();
        }
        break;
    }
    case FT_HEX:
        break;
    default:
        if (ImGui::InputInt(lb, &v, 0)) { scn_set(a, f, v); changed = true; }
        // 02.11.2026 (4.2 rest, F16): a roster dinosaur's room (59 / 5B: this stage's room, as the roster's rows) by name
        if (!strcmp(f.name, "from room") && L.c.file && L.c.file->stem.size() >= 3) {
            ImGui::SameLine();
            ImGui::TextDisabled("%s", room_label(((int)strtol(L.c.file->stem.substr(2, 1).c_str(), nullptr, 16) << 8) | (v & 0xFF)).c_str());
        }
        break;
    }
    ImGui::PopID();
    return changed;
}

// 08.11.2026 (S21): the names a room's script lines are said with - subroutines by what starts them (sub_title: the caller's,
// kept while nm is used), texts by their first words (the font's signs), flags and addresses by name, places and turns as the
// fields show them (metres, up positive; degrees), actor kinds by slot. The Script panel's, the Doors and Zones panel's
void App::scn_ctx_room(Loaded& L, ScnCtx& nm, ScnRoomNames& rn, const std::map<int, std::string>& sub_title) {
    scn_room_names(L.ed.scn_atoms, rn);   // actor kinds by slot, what a piece / effect / mechanism is (the room's own commands)
    scn_ctx_bind(nm, rn);
    const std::map<int, std::string>* st = &sub_title;
    Loaded* LP = &L;
    nm.sub = [st](int k) { auto it = st->find(k); return it == st->end() ? strfmt("event %d", k) : it->second; };
    nm.text = [LP](const ScriptSym& sy) { return script_text_quote(LP->ed.scn_atoms, sy, 48, true); };   // (b2b_wording) the font's signs
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.16): flags and addresses by name in the lines (the numbers in the line's tooltip)
    nm.flag = [this](int k) { return in_english([&] { return flag_name(k); }); };   // 02.11.2026 (b2 fixes, finding 25)
    nm.ptr = [this, LP](const ScriptAtom& a, const ScnField& f, uint32_t v) { return in_english([&] { return scn_ptr_name(LP->c, a, f, v); }); };
    // 02.11.2026 (b2 fixes, findings 12 and 20): places and turns as the fields under a line show them (metres, up positive;
    // degrees), a place's mm in the line's tooltip
    nm.units = [](const ScnField& f, const int* v) -> std::string {
        if (f.t == FT_TURN) return strfmt("%d°", (int)lround(v[0] * 360.0 / 4096.0));
        return scn_place_field(f.name) ? pos_text(v, "xyz") : std::string();
    };
}

// part (08.11.2026, S22b, D8, PLAN_43 S6): 0 - all of it (the panel); the Script drawer open under the view: 1 - the drawer of the
// Script page (its events on the left, the event's lines with their buttons and keys right of them), 2 - the panel beside it (the
// picked line's fields), 3 - the drawer of the room's other pages (the events and lines to look at: a click opens a line in Script)
void App::scenario_panel(Loaded& L, int part) {
    RoomEdit& E = L.ed;
    const bool dr = part == 1 || part == 3, browse = part == 3;
    if (part == 1) scn_drawer_edit_ = false;
    // 08.11.2026 (S17, D3): Save, Undo, Redo and Revert to game... are the header's (Save: the script and its texts with every
    // other change, one build); here what that Revert takes back, and the script as text or as events
    {
        const bool have = fs::exists(room_mods_dir(*L.c.file) / "script.txt");
        if (!dr)
            revert_decl("script.txt", have || E.dirty_script, reset_text(have, "script.txt"), [this, &L] {
                revert_edit(L, 3);
                L.ed.scn_from.clear();
            });
        // 16.11.2026 (S70, the audit's B13): To last save - the script as saved
        if (!dr)
            revert_saved_decl(E.dirty_script || E.dirty_pieces, "The changes of the script since the last save go.", [this, &L] { edit_to_saved(L, 3); });
        if (browse) {   // (S22b) the drawer of another page
            ImGui::TextDisabled("%s", "Script");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "The room's events and lines. A click on a line opens it in Script");
        }
        if (part <= 1) {
            checkbox(T("Text###scntext", "Текст###scntext"), &E.scn_text);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("The script as lines of commands (hex)", "Скрипт строками команд (hex)"));
        }
        // 13.11.2026 (S54, the player: "leave only one player"): the event's own Timeline (review item 26) went - the event plays
        // in Display's Script: its list, the timeline at the bottom, Regina to walk, the game's cameras
        // 14.11.2026 (S62, the player: "In Script there was that functionality, just bring it back and make the timeline unfold
        // by default"; Display's Page through - the room's polygons only): the event's Timeline back on the Script page, on from
        // the start (stl_on_), one run and one playhead with Display's Script as before S54; Play in Display - for the polygons
        if (part <= 1 && !E.scn_text) {
            ImGui::SameLine();
            bool tl = stl_on_;
            if (checkbox("Timeline###scntl", &tl)) {
                stl_on_ = tl;
                scr_play_ = false;   // 08.11.2026 (S22b2): Display's Script's Play too - one playhead
                if (!tl && stl_cam_) stl_camera(false);
            }
            // 13.12.2026 (S125, the player: "for that you added the button Play in Edit Mesh, and it is not needed"): the Timeline
            // pages through here - the game's camera on the left, this view on the right, the shot's polygons in the panel
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", "The picked event in time, as the game runs it: the shots, the actors, the waits, the texts (the timeline below)\n"
                                        "The game's camera at the playhead on the left, this view on the right: a click on an actor picks the line\n"
                                        "that put it there (drag it on); polygons picked on the left - Hide or Show them in the shot (the panel).\n"
                                        "Edit Mesh of the room goes on at the same tick: its tools on the room's polygons during the cutscene");
        }
        if (!dr) script_newer_line(E);   // 01.11.2026 (review): the messages are over the view now
    }
    if (E.scn_text && !browse) {
        if (part == 2) {   // (S22b) the text is the drawer's
            ImGui::TextDisabled("%s", "The script as text: in the drawer under the view");
            return;
        }
        // the script as text (hex) - for what the list does not show yet
        ImGui::TextDisabled("%s", T("Line = command (hex). Keep @XXXX. No @: a new command.", "Строка = команда (hex). @XXXX не трогать. Без @: новая команда."));
        std::string& s = E.script;
        ImGui::InputTextMultiline(
            "##script", s.data(), s.capacity() + 1, ImVec2(-1, -1), ImGuiInputTextFlags_CallbackResize,
            [](ImGuiInputTextCallbackData* d) {
                if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
                    auto* str = (std::string*)d->UserData;
                    str->resize(d->BufTextLen);
                    d->Buf = str->data();
                }
                return 0;
            },
            &s);
        if (ImGui::IsItemEdited()) E.dirty_script = true;
        return;
    }
    if (!scenario_sync(L)) {
        ImGui::TextColored(ImVec4(1, 0.5f, 0.4f, 1), "%s", E.scn_err.c_str());
        ImGui::TextDisabled("%s", T("Fix it in Text.", "Исправь в режиме «Текст»."));
        return;
    }
    // 01.11.2026 (review): the moves of the view in one line, as the other room editors
    if (!dr) hint_line(T(move_hint(true, true, nullptr, "add here").c_str(), "Правая кнопка: добавить. Тянуть: двигать. Q/E: поворот."),
              T("Pick: click a zone, a point or an actor; Esc: none\n"
                "Points: lime - where an actor walks or looks, blue - a camera's eye and target, cyan - the others\n"
                "Timeline on: a click on an actor of the run - the line that put it there; the other events' marks dim -\n"
                "a click on one opens its event\n\n"
                "Move: drag a mark - along the floor (a zone: its middle); Shift in a drag: height (a point)\n"
                "The square in the middle: a zone - move it all; a point - move at its height\nA zone's side: resize it, kept straight\n"
                "Q / E: turn\nIn a drag: Ctrl - no step; Esc or right click - back\nDelete: remove the picked line\nCtrl+X / Ctrl+C: cut, copy the picked line\n"
                "Ctrl+V: paste after it (into a picked If or loop)\nCtrl+D: duplicate\n\n"
                "View: a drag where nothing is (or Alt + drag) turns it, right drag moves it; F looks at the pick\n"
                "Right button held + W A S D: fly (Q / E: down, up; Shift: faster; wheel: speed)\n\n"
                "Right click: add here; on a mark - its line's actions; the game from here",
                "Щелчок: выбрать зону, точку или актёра\n"
                "Точки: салатовые - куда актёр идёт или смотрит, синие - глаз и цель камеры, голубые - остальные\n"
                "С таймлайном: щелчок по актёру прогона - строка, которая поставила его туда; метки других событий тусклые -\n"
                "щелчок по такой открывает её событие\n"
                "Тянуть: двигать по полу (точка: Shift - вверх / вниз)\n"
                "Квадрат в центре: зона - двигать целиком; точка - двигать на своей высоте\nУгол зоны: менять форму\n"
                "При перетаскивании: Esc или правый щелчок - отмена\nQ / E: повернуть\nF: показать\nDelete: удалить выбранную строку\nCtrl+X / Ctrl+C: вырезать, копировать строку\nCtrl+V: вставить после неё (в выбранный If или цикл - внутрь)\nCtrl+D: дублировать\nEsc: снять выбор\nAlt + тянуть: вращать вид\nПравая кнопка: добавить сюда, проба в игре отсюда\n"
                "Правая кнопка, тянуть: сдвинуть вид\nПравая кнопка + W A S D: полёт (Q / E: вниз, вверх; Shift: быстрее; колесо: скорость)"));
    // 13.12.2026 (S125): the run pages through (the Timeline on) - the shot at the playhead, its cut shape, its polygons (Hide, Show
    // in the shot), as Edit Mesh's Script had them
    if (!dr && scn_paged_ && scr_on_ && scr_.tl && scr_.f == L.c.file) {
        const int sh = scr_shot_of(scr_tick_);
        const std::string head = (sh >= 0 ? scr_shot_label(L, sh) : std::string("No shot")) + strfmt(", tick %d###dscript", scr_tick_);
        if (cat_begin(kCatScript, head, ImGuiTreeNodeFlags_DefaultOpen)) {
            scr_shot_ui(L, true);
            cat_end(kCatScript);
        }
    }
    // names: subroutines by what starts them, texts by their first words. 02.11.2026 (4.2 rest, F16): sub_titles (shared with the
    // pieces panel) - sub_title the names of the line phrases, sub_ui of the list and the Sub combos (in English both, S117)
    std::map<int, std::string> sub_title = sub_titles(L, false), sub_ui = sub_titles(L, true);
    // actor kinds by slot, what a piece / effect / mechanism is (from the room's own commands); flags, addresses, places and turns
    // by name. 08.11.2026 (S21): App::scn_ctx_room, the Doors and Zones panel's too
    ScnRoomNames rn;
    ScnCtx nm;
    scn_ctx_room(L, nm, rn, sub_title);
    // events
    const float h_all = ImGui::GetContentRegionAvail().y;
    std::vector<int> evs;
    for (int r = 0; r < (int)E.scn.regions.size(); r++) if (!E.scn.regions[r].subs.empty()) evs.push_back(r);
    if (E.scn_ev < 0 || std::find(evs.begin(), evs.end(), E.scn_ev) == evs.end()) { E.scn_ev = evs.empty() ? -1 : evs[0]; scenario_refresh(L); }
    if (scn_sub_req_ >= 0) {
        for (int r : evs)
            for (int k : E.scn.regions[r].subs)
                if (k == scn_sub_req_) E.scn_ev = r;
        scn_sub_req_ = -1;
        if (!scn_sel_req_.empty()) { E.scn_sel = scn_sel_req_; scn_sel_req_.clear(); }
        scenario_refresh(L);
    }
    if (part != 2) {   // (S22b) the panel beside the drawer: the line's fields only
        // the drawer: the events on the left, the event's lines right of them
        // 30.11.2026 (S94, the player: "windows with lists must stretch... as I like"): in the panel the events' bottom edge drags
        // them taller or lower (list_h, kept in settings.json), a double click: their own height again
        const float ev_h = dr ? h_all : list_h("scnev", h_all * 0.28f, h_all * 0.28f);
        const ImVec2 ev_p0 = ImGui::GetCursorScreenPos();
        const float ev_w = ImGui::GetContentRegionAvail().x;
        const ImVec2 esz = dr ? ImVec2(std::clamp(ImGui::GetContentRegionAvail().x * 0.26f, 150.0f, 340.0f), h_all) : ImVec2(-1, ev_h);
        ImGui::BeginChild("events", esz, ImGuiChildFlags_Borders);
        for (int r : evs) {
            const ScnRegion& g = E.scn.regions[r];
            std::string t, tu;   // (4.2 rest, F16) tu: as the UI says it
            for (int k : g.subs) {
                t += (t.empty() ? "" : ", ") + sub_title[k];
                tu += (tu.empty() ? "" : ", ") + sub_ui[k];
            }
            std::vector<Row> rows;
            rows_of(E, E.scn.regions[r].nodes, 0, rows);
            const bool tech = t.rfind("Camera", 0) == 0;   // camera views mostly put room pieces: dimmer
            if (tech) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::PushID(r);
            if (ImGui::Selectable(tu.c_str(), E.scn_ev == r)) { E.scn_ev = r; E.scn_sel.clear(); scenario_refresh(L); }
            if (E.scn_ev == r) stl_ev_title_ = tu;   // (S22f) the Timeline at the bottom says its event
            if (E.scn_ev == r) {   // 08.11.2026 (S22f): picked elsewhere (the Room tab's Scenes, the view) - in sight in this list
                const std::string seen = L.c.file->stem + "/" + std::to_string(r);
                if (scn_ev_seen_ != seen) {   // (whole in the list: a row 2 px in sight is "visible" to ImGui)
                    const float top = ImGui::GetWindowPos().y, bot = top + ImGui::GetWindowHeight();
                    if (ImGui::GetItemRectMin().y < top || ImGui::GetItemRectMax().y > bot) ImGui::SetScrollHereY(0.5f);
                    scn_ev_seen_ = seen;
                }
            }
            ImGui::SameLine(ImGui::GetWindowWidth() - 44);
            ImGui::TextDisabled("%d", (int)rows.size());
            ImGui::PopID();
            if (tech) ImGui::PopStyleColor();
        }
        ImGui::EndChild();
        if (!dr) list_grip("scnev", ev_p0.x, ev_p0.y + ev_h, ev_w, ev_h);
    }
    if (E.scn_ev < 0) return;
    if (dr) {
        ImGui::SameLine();
        ImGui::BeginGroup();
    }
    // (S22b) the timeline's height (the drawer's lines take the rest). 08.11.2026 (S22f, player: "the timeline must be at the
    // bottom, and its window can be taken out"): the Timeline is along the bottom of the studio (or in its own window), drawn after
    // the view (ui_view.cpp: tl_dock) - here it is asked for
    const float tl_h = 0;
    if (part <= 1 && stl_on_) {   // (S62) the Script page's Timeline again (S54 left it to --stl-probe)
        stl_dock_want_ = true;
        stl_dock_f_ = L.c.file;
    }
    ScnRegion& G = E.scn.regions[E.scn_ev];
    std::vector<Row> rows;
    rows_of(E, G.nodes, 0, rows);
    int cur = -1;
    for (int i = 0; i < (int)rows.size(); i++) if (row_key(E, rows[i]) == E.scn_sel) cur = i;
    // the object each line acts on: SELECT of this task, followed in the order of the lines (a new task starts with 0, 0)
    std::vector<std::pair<int, int>> row_sel(rows.size());
    std::vector<int> row_test(rows.size(), -1);   // the last condition command before the line (raw jumps read it)
    {
        int sc = 0, sn = 0, lt = -1;
        for (int i = 0; i < (int)rows.size(); i++) {
            row_sel[i] = {sc, sn};
            row_test[i] = lt;
            const ScnNode& n = rows[i].node();
            if (!rows[i].else_line && n.k == ScnNode::CMD) {
                const ScriptAtom& a = E.scn_atoms[n.atom];
                if (a.kind == ScriptAtom::OP && a.b.size() >= 4 && a.b[0] == 0x22) { sc = a.b[1]; sn = a.b[2]; }
                if (scn_is_cond(a)) lt = a.b[0];
            } else if (!rows[i].else_line && n.k == ScnNode::IF && !n.cond.empty()) {
                lt = E.scn_atoms[n.cond.back()].b[0];
            }
        }
    }
    // fields of the picked command (08.11.2026, S22b: a lambda - the panel beside the Script drawer shows them alone)
    auto fields = [&]() {
        if (cur < 0 || cur >= (int)rows.size()) {   // 01.11.2026 (review): an empty place says what to do
            ImGui::TextDisabled("%s", T("Pick a command, or a mark in the view", "Выбери команду или метку в виде"));
            return;
        }
        const Row& r = rows[cur];
        ScnNode& n = r.node();
        nm.sel_cat = row_sel[cur].first;
        nm.sel_num = row_sel[cur].second;
        bool changed = false;
        // 08.11.2026 (S21): a field of the line - App::scn_field_ui (the Doors and Zones panel shows the same)
        auto field_ui = [&](ScriptAtom& a, const ScnField& f) {
            if (scn_field_ui(L, a, f, nm, sub_ui)) changed = true;
        };
        ScnScene sc;
        if (r.else_line) {
            ImGui::TextDisabled("%s", T("Runs when the If above does not.", "Выполняется, когда If выше не выполняется."));   // (4.2 rest, F16)
        } else if (n.k == ScnNode::IF && scn_scene_detect(E.scn_atoms, n, sc)) {
            // 14.10.2026: the scene in plain fields; its points are dragged in the 3D view; More - its commands as lines
            ImGui::TextDisabled(T("Drag the raptor%s and the camera in the 3D view.", "Тяни раптора%s и камеру в 3D-виде."),
                                sc.kind == SCENE_LEAP_IN ? T(", where it lands", ", место приземления") : "");
            bool ch = false;
            auto row = [&](const char* name, int* v) {
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
                if (pos_field(name, v, "xyz")) ch = true;   // 02.11.2026 (4.2.22): the one position field
            };
            // 02.11.2026 (4.2 rest, F16): the form's labels in the UI's language
            row(T("raptor", "раптор"), sc.place);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
            if (ImGui::SliderInt(T("turn", "поворот"), &sc.turn, 0, 4095)) ch = true;
            if (sc.kind == SCENE_LEAP_IN) row(T("lands at", "приземляется в"), sc.land);
            row(T("camera", "камера"), sc.eye);
            row(T("looks at", "смотрит на"), sc.target);
            const char* temper[3] = {T("calm", "спокойный"), T("normal", "обычный"), T("fierce", "яростный")};   // variants 1 / 4 / 7: rows of the raptor's attack table
            int tv = sc.variant <= 2 ? 0 : sc.variant <= 5 ? 1 : 2;
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
            if (ImGui::Combo(T("temper", "нрав"), &tv, temper, 3)) { sc.variant = (uint8_t)(tv * 3 + 1); ch = true; }
            int hp = sc.hp;
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
            if (ImGui::InputInt(T("HP (0: 750-1000)", "здоровье (0: 750-1000)"), &hp, 0)) { sc.hp = (uint16_t)std::clamp(hp, 0, 30000); ch = true; }
            if (!sc.from.empty())
                ImGui::TextDisabled(T("Moves of the fighter of %s (this room's raptor has a scene's few)", "Движения бойца из %s (у раптора этой комнаты лишь несколько движений сцены)"),
                                    room_label(sc.from.substr(0, sc.from.find(' '))).c_str());
            const std::string bk = akey(E.scn_atoms[n.atom]);
            bool more = E.scn_open.count(bk) > 0;
            if (checkbox(T("More: its commands", "Ещё: его команды"), &more)) {
                if (more) E.scn_open.insert(bk); else E.scn_open.erase(bk);
                scenario_refresh(L);
            }
            if (ch) { scn_scene_apply(E.scn_atoms, n, sc); changed = true; }
        } else if (n.k == ScnNode::IF) {
            for (int k : n.cond) {
                ScriptAtom& a = E.scn_atoms[k];
                if (const ScnOp* o = scn_op(a)) for (auto& f : o->fields) field_ui(a, f);
            }
            ScriptAtom& br = E.scn_atoms[n.atom];
            const int cop = n.cond.empty() ? -1 : E.scn_atoms[n.cond.back()].b[0];
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
            if (scn_is_compare_op(cop)) {
                // the operator lives in the jump after the comparison (the block runs when the jump is not taken)
                const char* cn = "?";
                for (auto& kv : scn_compare_ops()) if (kv.first == br.b[1]) cn = kv.second;
                if (ImGui::BeginCombo(T("compare", "сравнение"), cn)) {
                    for (auto& kv : scn_compare_ops())
                        if (ImGui::Selectable(kv.second, kv.first == br.b[1])) { br.b[1] = (uint8_t)kv.first; changed = true; }
                    ImGui::EndCombo();
                }
            } else if (br.b[1] == 1 || br.b[1] == 6) {
                int pol = br.b[1] == 1 ? 1 : 0;
                const bool flag = cop == 0x26 || cop == 0x14;
                const char* items[] = {flag ? T("is set", "установлен") : T("yes", "да"), flag ? T("is not set", "не установлен") : T("no", "нет")};
                if (ImGui::Combo(T("when", "когда"), &pol, items, 2)) { br.b[1] = pol ? 1 : 6; changed = true; }
            }
        } else if (n.k == ScnNode::LOOP) {
            ScriptAtom& f = E.scn_atoms[n.atom];
            int cnt = le16(&f.b[4]);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
            if (ImGui::InputInt(T("times", "раз"), &cnt)) { put16(&f.b[4], (uint16_t)std::clamp(cnt, 1, 65535)); changed = true; }
        } else {
            ScriptAtom& a = E.scn_atoms[n.atom];
            if (const ScnOp* o = scn_op(a); o && door_line(a)) {
                // 01.11.2026 (STUDIO_REVIEW_1101 4.2.11): a door - where it leads by name, the arrival picked in that room, the lock
                // by name (ui_doors.cpp); every field as numbers behind More
                // 02.11.2026 (4.2 rest, b2b_wording, F18): "More", the one word the studio's other expanders use (was "All fields")
                if (door_inspector(L, a)) changed = true;
                const bool more = ImGui::TreeNode(T("More###doormore", "Ещё###doormore"));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Every field of the line as numbers", "Все поля строки числами"));
                if (more) {
                    for (auto& f : o->fields) field_ui(a, f);
                    ImGui::TreePop();
                }
            } else if (o) {
                for (auto& f : o->fields) field_ui(a, f);
            } else {
                // not decoded yet: the bytes
                std::string hex;
                for (size_t k = 0; k < a.b.size(); k++) hex += strfmt(k ? " %02X" : "%02X", a.b[k]);
                ImGui::TextDisabled(T("Command %02X (%d bytes)", "Команда %02X (%d байт)"), a.b.empty() ? 0 : a.b[0], (int)a.b.size());
                ImGui::TextWrapped("%s", hex.c_str());
            }
        }
        if (changed) scenario_commit(L);
    };
    if (part == 2) {   // the panel beside the drawer: the picked line's fields
        if (scn_drawer_edit_) return;   // the drawer's lines rebuilt the model: the fields show from the next frame
        ImGui::Separator();
        fields();
        return;
    }
    // commands of the event
    std::string cur_t, list_hov;   // the picked line's words (the view's menu says where it adds), the line under the mouse
    // (S22b) the drawer of another page: the line of the thing under the mouse in its view (a door, a zone, a light, an effect, a
    // sound) yellow
    std::string hot_key;
    const int hot_at = room_hov_k_ >= 3 && room_hov_k_ <= 6 ? room_hov_i_
                       : room_hov_k_ == 7 && room_hov_i_ >= kRoomShot ? room_hov_i_ - kRoomShot : -1;   // (S22c) an event shot too
    if (browse && (sel_.k == K_ENEMIES || sel_.k == K_ITEMS || sel_.k == K_PIECES || sel_.k == K_DOORS || sel_.k == K_ZONES) &&
        hot_at >= 0 && hot_at < (int)E.scn_atoms.size())
        hot_key = scn_key(E.scn_atoms[hot_at]);
    // 30.11.2026 (S94): in the panel the lines' bottom edge too (list_h "scncmd")
    const float cm_h = dr ? 0.0f : list_h("scncmd", std::max(h_all * 0.16f, h_all * 0.40f - tl_h), std::max(h_all * 0.16f, h_all * 0.40f - tl_h));
    const ImVec2 cm_p0 = ImGui::GetCursorScreenPos();
    const float cm_w = ImGui::GetContentRegionAvail().x;
    const ImVec2 csz = dr ? ImVec2(-1, std::max(40.0f, h_all - tl_h - (browse ? 0.0f : ImGui::GetFrameHeightWithSpacing())))
                          : ImVec2(-1, cm_h);
    ImGui::BeginChild("cmds", csz, ImGuiChildFlags_Borders);
    for (int i = 0; i < (int)rows.size(); i++) {
        const Row& r = rows[i];
        const ScnNode& n = r.node();
        nm.sel_cat = row_sel[i].first;
        nm.sel_num = row_sel[i].second;
        nm.last_test = row_test[i];
        std::vector<std::string> raw;   // 02.11.2026 (4.2.16): the numbers the names of the line stand for
        nm.raw = &raw;
        std::string t;
        ImVec4 col = ImGui::GetStyleColorVec4(ImGuiCol_Text);
        ScnScene sc;
        if (r.else_line) {
            t = "Else";
            col = ImVec4(0.55f, 0.75f, 1.0f, 1);
        } else if (n.k == ScnNode::IF && scn_scene_detect(E.scn_atoms, n, sc)) {
            t = scn_scene_name(sc.kind);
            col = ImVec4(0.98f, 0.68f, 0.38f, 1);
        } else if (n.k == ScnNode::IF) {
            std::vector<const ScriptAtom*> ca;
            for (int k : n.cond) ca.push_back(&E.scn_atoms[k]);
            const int pc = scn_chance_at(E.scn_atoms, *r.list, r.idx);   // 02.11.2026 (4.2.17): a chance block by its percent
            t = pc >= 0 ? strfmt(T("With chance %d %%", "С шансом %d %%"), pc) : scn_if_phrase(ca, E.scn_atoms[n.atom], nm);
            col = ImVec4(0.55f, 0.75f, 1.0f, 1);
        } else if (n.k == ScnNode::LOOP) {
            t = strfmt("Repeat %d times", (int)le16(&E.scn_atoms[n.atom].b[4]));
            col = ImVec4(0.55f, 0.75f, 1.0f, 1);
        } else {
            const ScriptAtom& a = E.scn_atoms[n.atom];
            t = is_jump(a) ? scn_jump_phrase(a, nm) : scn_line_phrase(a, nm);
            const ScnOp* so = scn_op(a);
            if (!so) col = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
            else if (so->technical) col = ImVec4(0.62f, 0.62f, 0.62f, 1);
            else if (so->cat == SC_OBJECT && a.b[0] == 0x22) col = ImVec4(0.95f, 0.8f, 0.45f, 1);   // "With ..." lines
            // 02.11.2026 (4.2.17): the three lines that make a chance block's random number - dim, as setup
            for (int d = 1; d <= 3; d++)
                if (scn_chance_at(E.scn_atoms, *r.list, r.idx + d) >= 0) col = ImVec4(0.62f, 0.62f, 0.62f, 1);
        }
        if (i == cur) cur_t = t;
        const std::string key = row_key(E, r);
        if (i != cur && ((!browse && !scn_hov_key_.empty() && key == scn_hov_key_) || (!hot_key.empty() && key == hot_key)))
            col = ImVec4(1.0f, 0.86f, 0.27f, 1);   // 01.11.2026: its mark under the mouse (S22b: the drawer of another page too)
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        const std::string lbl = std::string(r.depth * 3, ' ') + t;
        if (ImGui::Selectable(lbl.c_str(), i == cur)) {
            if (browse) scn_open_key_ = key;   // (S22b) the drawer of another page: the line opened in Script (next frame)
            else {
                E.scn_sel = key;
                cur = i;
                scenario_refresh(L);
            }
        }
        if (ImGui::IsItemHovered()) list_hov = key;
        if (browse && !r.else_line && n.k != ScnNode::IF && n.k != ScnNode::LOOP && ImGui::IsItemHovered()) {
            // 08.11.2026 (S22e): the drawer's line of a door, a zone, a light, an effect, a sound or an event shot - its mark yellow
            // in the page's view from the next frame (the view is drawn before the drawer), as the Room tab's row lights it
            const int lk = line_room_kind(E.scn_atoms[n.atom]);
            if (lk >= 0) {
                rd_hov_k_ = lk;
                rd_hov_i_ = lk == 7 ? kRoomShot + n.atom : n.atom;
                if (lk <= 4) rd_hov_key_ = key;
            }
        }
        if (browse && pl_row_want_ >= 0 && pl_row_xy_[0] < 0 && !r.else_line && n.k != ScnNode::IF && n.k != ScnNode::LOOP &&
            line_room_kind(E.scn_atoms[n.atom]) == pl_row_want_ && (pl_row_atom_ < 0 || pl_row_atom_ == n.atom)) {   // --polish-probe
            if (pl_row_atom_ < 0) ImGui::SetScrollHereY(0.5f);   // (S22e): the line to point at - in sight first, then its middle
            else if (ImGui::IsItemVisible()) {
                const ImVec2 p0 = ImGui::GetItemRectMin(), p1 = ImGui::GetItemRectMax();
                pl_row_xy_[0] = (p0.x + p1.x) * 0.5f;
                pl_row_xy_[1] = (p0.y + p1.y) * 0.5f;
            }
            pl_row_atom_ = n.atom;
        }
        if (browse && !rd_probe_.empty() && i == std::min(2, (int)rows.size() - 1) && ImGui::IsItemVisible()) {   // --room-drawer
            const ImVec2 a0 = ImGui::GetItemRectMin(), a1 = ImGui::GetItemRectMax();
            rd_row_xy_[0] = (a0.x + a1.x) * 0.5f;
            rd_row_xy_[1] = (a0.y + a1.y) * 0.5f;
            rd_row_key_ = key;
        }
        if (!raw.empty() && ImGui::IsItemHovered()) {
            std::string tip;
            for (auto& x : raw) tip += (tip.empty() ? "" : "\n") + x;
            ImGui::SetTooltip("%s", tip.c_str());
        }
        nm.raw = nullptr;
        if (scn_scroll_ && !browse && i == cur) ImGui::SetScrollHereY(0.35f);   // picked in the 3D view: the line in sight
        ImGui::PopStyleColor();
        ImGui::PopID();
    }
    if (!browse) {
        scn_scroll_ = false;
        scn_list_hov_ = list_hov;
    }
    ImGui::EndChild();
    if (!dr) list_grip("scncmd", cm_p0.x, cm_p0.y + cm_h, cm_w, cm_h);
    if (browse) {   // (S22b) the drawer of another page: to look at
        ImGui::EndGroup();
        return;
    }
    // add / delete / up / down
    // 01.11.2026: a closed scene block picked (the view picks its If) - the new line goes after the block: first inside it,
    // it broke the scene (it showed as a plain If)
    const bool on_scene = cur >= 0 && !rows[cur].else_line && scene_closed(E, rows[cur].node());
    // 01.11.2026 (review): where the view's right click adds - the first line of its menu: the top of Room start (a door or a
    // zone put there is always there; inside the picked zone's If it was there only sometimes), or the picked line's place
    scn_rs_ev_ = -1;
    std::string blk_into;   // 02.11.2026 (4.2.17): where a ready block goes (its form's first line)
    for (int r : evs)
        for (int k : E.scn.regions[r].subs) if (k == 0) scn_rs_ev_ = r;
    {
        auto clip = [](const std::string& s) {
            if (s.size() <= 44) return s;
            size_t n = 41;
            while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;   // not inside a letter
            return s.substr(0, n) + "...";
        };
        std::string ev;
        for (int k : G.subs) ev += (ev.empty() ? "" : ", ") + sub_ui[k];
        scn_into_name_[0] = sub_ui[0];
        std::string at;
        if (cur < 0) at = T("at its start", "в начало");
        else if (rows[cur].else_line) at = T("inside Else", "внутрь Else");
        else if (!on_scene && (rows[cur].node().k == ScnNode::IF || rows[cur].node().k == ScnNode::LOOP)) at = T("inside: ", "внутрь: ") + clip(cur_t);
        else at = T("after: ", "после: ") + clip(cur_t);
        scn_into_name_[1] = ev + ", " + at;
        // 02.11.2026 (4.2.17): where a ready block goes - as "+ Add": no line picked, at the event's end (before its last End)
        blk_into = cur < 0 ? ev + ", " + T("at its end", "в конец") : scn_into_name_[1];
    }
    // right after an event's first line - its last End is often not reached (ST106 room start returns on most of its branches)
    auto event_top = [&](std::vector<ScnNode>& l) {
        int p = 0;
        while (p < (int)l.size() && l[p].k == ScnNode::DATA) p++;
        const ScnNode* f = p < (int)l.size() ? &l[p] : nullptr;
        if (f && !(f->k == ScnNode::CMD && E.scn_atoms[f->atom].kind == ScriptAtom::OP && !E.scn_atoms[f->atom].b.empty() && E.scn_atoms[f->atom].b[0] == 0x04)) p++;
        return p;
    };
    const bool view_rs = scn_into_ == 0 && scn_rs_ev_ >= 0;   // the view's menu adds at the top of Room start
    auto insert_at = [&](std::vector<ScnNode>*& list, int& pos, bool from_view = false) {
        if (from_view && view_rs) { list = &E.scn.regions[scn_rs_ev_].nodes; pos = event_top(*list); return; }
        if (on_scene) { list = rows[cur].list; pos = rows[cur].idx + 1; return; }
        if (from_view && cur < 0) { list = &G.nodes; pos = event_top(*list); return; }   // the view's menu, no line picked
        scn_insert_point(G, E.scn_atoms, cur >= 0 ? E.scn_sel : std::string(), list, pos);
    };
    auto add_atom = [&](ScriptAtom a) {
        a.nid = script_next_nid(E.scn_atoms);
        E.scn_atoms.push_back(std::move(a));
        return (int)E.scn_atoms.size() - 1;
    };
    bool edited = false;
    // 01.11.2026: the view's right-click menu asks for a command or a scene at its point - added here as from "+ Add" (the
    // popup opens and closes in one frame: a popup is not shown on its first frame)
    const bool here_req = scn_here_op_ || (scn_here_scene_ >= 0 && lib_.ready.load());
    // 02.11.2026 (4.2 rest, F16): the buttons in the interface's language (### keeps their ids)
    const bool add_click = ImGui::Button(T("+ Add###scn_add", "+ Добавить###scn_add"));
    // 02.11.2026 (4.2.17): the blocks' form opens under it (S22b: over it in the drawer - the drawer is at the bottom)
    const ImVec2 add_at(ImGui::GetItemRectMin().x, dr ? ImGui::GetItemRectMin().y - 2 : ImGui::GetItemRectMax().y + 2), add_pv(0, dr ? 1.0f : 0.0f);
    const bool blk_menu = scn_blk_menu_req_ && (shot_after <= 0 || frame_no >= shot_after - 30);   // --scn-blocks-menu (checks)
    if (blk_menu) scn_blk_menu_req_ = false;
    if (add_click || (scn_add_req_ >= 0 && lib_.ready.load()) || here_req || blk_menu) ImGui::OpenPopup("add");
    if (blk_menu) ImGui::SetNextWindowPos(add_at, ImGuiCond_None, add_pv);
    if (ImGui::BeginPopup("add")) {
        std::vector<ScnNode>* list = nullptr;
        int pos = 0;
        ScnNode nn;
        std::vector<ScnNode> pre;   // lines that go right before the new one (the object of a comparison)
        bool made = false;
        int pend_text = -1;
        std::string full;   // 01.11.2026: no free task slot / zone number - it shares the last one and says so (it was silent)
        auto note_full = [&](const char* s) { full += (full.empty() ? "" : "; ") + std::string(s); };
        // 14.10.2026: a new command with values that fit this room: a free task slot, a free zone number, a new text for a
        // text field. 01.11.2026 (STUDIO_REVIEW_1101 4.1): its place - the point clicked in the view (its menu), else the
        // point the view looks at (on the floor under it), not the middle of the room's zones or 0, 0, 0: a zone around it on
        // its floor, an actor or a sound at it facing the view, a light 2 m over it, a camera looking at it from 3.5 m back
        // toward the view (inside the zones' box)
        float hp[3];
        if (scn_click_on_) for (int k = 0; k < 3; k++) hp[k] = scn_click_[k];
        else {
            v3d_.target_mm(hp);
            float fy;
            if (floor_at(L.c.room, hp[0], hp[2], hp[1], fy)) hp[1] = fy;
        }
        hp[0] = snap_step(hp[0], snap_move_);
        hp[2] = snap_step(hp[2], snap_move_);
        auto new_cmd = [&](const ScnOp& o) {
            ScriptAtom a = scn_new_atom(o);
            std::set<int> slots = {0, 9}, zones;
            float bx0 = 1e9f, bx1 = -1e9f, bz0 = 1e9f, bz1 = -1e9f;
            for (auto& x : E.scn_atoms) {
                if (x.kind != ScriptAtom::OP || x.b.size() < 4) continue;
                if (x.b[0] == 0x01) slots.insert(x.b[1]);
                if (x.b[0] == 0x28) {
                    zones.insert(x.b[1]);
                    if (x.b.size() >= 24)
                        for (int k = 0; k < 4; k++) {
                            const float qx = (int16_t)le16(&x.b[4 + k * 4]), qz = (int16_t)le16(&x.b[6 + k * 4]);
                            bx0 = std::min(bx0, qx); bx1 = std::max(bx1, qx); bz0 = std::min(bz0, qz); bz1 = std::max(bz1, qz);
                        }
                    if (x.b[2] == 3 && x.b.size() >= 29) slots.insert(x.b[28]);
                }
            }
            int free_slot = -1;
            for (int k = 1; k <= 8; k++) if (!slots.count(k)) { free_slot = k; break; }
            const bool no_slot = free_slot < 0;
            if (no_slot) free_slot = 8;
            if (o.op == 0x01) {
                a.b[1] = (uint8_t)free_slot;
                if (no_slot) note_full("every task slot (1-8) is taken, it shares slot 8");
            }
            if (o.op == 0x28 && a.b.size() >= 24) {
                int zn = -1;
                for (int k = 0; k < 28; k++) if (!zones.count(k)) { zn = k; break; }
                if (zn < 0) { zn = 27; note_full("all 28 zone numbers are taken, it shares number 27"); }
                a.b[1] = (uint8_t)zn;
                if (a.b[2] == 3 && no_slot) note_full("every task slot (1-8) is taken, it shares slot 8");
                a.b[22] = (uint8_t)std::clamp((int)lroundf(-hp[1] / 425.0f), 0, 15);   // zones keep a floor level, no height
                for (int k = 0; k < 4; k++) {
                    put16(&a.b[4 + k * 4], (uint16_t)(int16_t)std::clamp((int)hp[0] + (int)(int16_t)le16(&a.b[4 + k * 4]), -32760, 32760));
                    put16(&a.b[6 + k * 4], (uint16_t)(int16_t)std::clamp((int)hp[2] + (int)(int16_t)le16(&a.b[6 + k * 4]), -32760, 32760));
                }
                if (a.b[2] == 3) a.b[28] = (uint8_t)free_slot;
                if (a.b[2] == 4) {   // a first-aid item until another is picked
                    for (int id = 1; id < 0x70; id++)
                        if (item_name(id).rfind("Med", 0) == 0) { a.b[28] = (uint8_t)id; break; }
                    // 01.11.2026 (review): its own taken flag (bank 7), as an item added in Items gets; with 0 it shared the
                    // flag of 12 of the game's items (taken one, the others were gone)
                    const int tf = new_flag(false);
                    if (tf >= 0) put16(&a.b[32], (uint16_t)tf);
                    else note_full("no free taken flag yet: set one in its line (+32)");
                }
            }
            if (const auto ps = scn_points(a); !ps.empty()) {
                float eye[3];
                v3d_.eye_mm(eye);
                float bx = eye[0] - hp[0], bz = eye[2] - hp[2], bl = sqrtf(bx * bx + bz * bz);   // toward the view
                if (bl < 1) { bx = 0; bz = -1; bl = 1; }
                bx /= bl; bz /= bl;
                auto put3 = [&](int at, float x, float y, float z) {
                    if (bx0 < bx1 && bz0 < bz1 && (x != hp[0] || z != hp[2])) {
                        x = std::clamp(x, bx0 + 300, std::max(bx0 + 300, bx1 - 300));
                        z = std::clamp(z, bz0 + 300, std::max(bz0 + 300, bz1 - 300));
                    }
                    const float v[3] = {x, y, z};
                    for (int k = 0; k < 3; k++) put16(&a.b[at + k * 2], (uint16_t)(int16_t)std::clamp((int)lroundf(v[k]), -32760, 32760));
                };
                for (const ScnPoint& q : ps) {
                    if (strstr(q.name, "eye")) put3(q.at, hp[0] + bx * 3500, hp[1] - 1800, hp[2] + bz * 3500);
                    else if (strstr(q.name, "target")) put3(q.at, hp[0], hp[1] - 900, hp[2]);
                    else put3(q.at, hp[0], hp[1] - (o.op == 0x5F ? 2000 : 0), hp[2]);
                    if (q.turn_at >= 0) put16(&a.b[q.turn_at], (uint16_t)(lroundf(atan2f(bx, bz) * 4096.0f / 6.2831853f) & 4095));
                }
            }
            for (auto& f : o.fields) {
                if (f.t != FT_TEXT) continue;
                ScriptAtom st;
                st.kind = ScriptAtom::STRING;
                std::vector<uint16_t> codes;
                std::string err;
                if (!encode_text(o.op == 0x21 ? "New message" : "New text", codes, err) || !script_set_text(st, codes, err)) continue;
                const int si = add_atom(st);
                ScriptSym sy;
                sy.at = f.at;
                sy.type = 2;
                sy.tnew = E.scn_atoms[si].nid;
                a.syms.push_back(sy);
                pend_text = si;   // its DATA node goes to the end of the script after the commands are in (pointers into the tree)
            }
            return add_atom(a);
        };
        bool from_view = false;
        if (scn_here_op_) {   // the view's right-click menu
            nn.k = ScnNode::CMD;
            nn.atom = new_cmd(*scn_here_op_);
            made = from_view = true;
            scn_here_op_ = nullptr;
        }
        auto op_item = [&](const ScnOp* o) {   // 01.11.2026 (review): over a limit (no task slot, no zone number) - off, with why
            const char* why = scn_full_why(E.scn_atoms, *o);
            const bool hit = ImGui::MenuItem(o->name, nullptr, false, !why);
            if (why && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why);
            return hit;
        };
        // 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): the ready blocks first - each opens its small form (scn_block_form) under "+ Add"
        {
            bool cam_ev = false;   // a camera's own event: a camera shot would stop it (both run in task slot 9)
            for (int k : G.subs)
                for (const CameraRec& c : L.c.room.cameras) cam_ev = cam_ev || c.raw[2] == k;
            for (int k = 0; k < BLK_COUNT; k++) {
                const char* why = k != BLK_CAMERA ? nullptr
                                  : L.c.room.cameras.empty() ? T("The room has no cameras", "В комнате нет камер")
                                  : cam_ev ? T("Not in a camera event: the shot would stop it (both run in task slot 9)",
                                               "Не в событии камеры: кадр остановит его (оба идут в слоте задачи 9)")
                                           : nullptr;
                if (ImGui::MenuItem(strfmt("%s...###blk%d", blk_label(k), k).c_str(), nullptr, false, !why)) scn_blk_open_ = k;
                if (why && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why);
            }
            ImGui::Separator();
        }
        if (ImGui::BeginMenu("Flow")) {
            for (const ScnOp* o : scn_ops_of(SC_FLOW))
                if (op_item(o)) { nn.k = ScnNode::CMD; nn.atom = new_cmd(*o); made = true; }
            if (ImGui::BeginMenu("If")) {
                // the block runs when the condition holds (jump 6: past it on "false" / "not equal")
                for (const ScnOp* o : scn_ops_of(SC_COND)) {
                    if (!ImGui::MenuItem(o->name)) continue;
                    if (o->needs_object) {   // a comparison reads the object picked before it: Regina by default
                        ScnNode w;
                        w.atom = new_cmd(*scn_op(scn_new_atom(0x22)));
                        pre.push_back(w);
                    }
                    ScriptAtom br = scn_new_atom(0x0E);
                    br.b[1] = 6;
                    ScriptSym sy;
                    sy.at = 2;
                    sy.type = 0;
                    br.syms.push_back(sy);   // pointed at what follows the block when the tree is flattened
                    nn.k = ScnNode::IF;
                    nn.cond.push_back(new_cmd(*o));
                    nn.atom = add_atom(br);
                    made = true;
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Repeat")) {
                ScriptAtom f = scn_new_atom(0x09), x = scn_new_atom(0x0A);
                put16(&f.b[4], 2);
                ScriptSym s0, s1;
                s0.at = 2;
                s0.type = 0;
                s1.at = 2;
                s1.type = 1;
                f.syms.push_back(s0);
                x.syms.push_back(s1);
                nn.k = ScnNode::LOOP;
                nn.atom = add_atom(f);
                nn.atom2 = add_atom(x);
                ScnNode w;
                w.atom = add_atom(scn_new_atom(0x03));   // a loop never stays empty: one frame each time
                nn.a.push_back(w);
                made = true;
            }
            ImGui::EndMenu();
        }
        // 14.10.2026 (player 10.10: "enemies come as the game does it: through a door, leaping in, with their own scene"):
        // the scene as a new event started from the picked line; then that event is shown, the scene picked
        int scene_kind = -1;
        if (scn_add_req_ >= 0 && lib_.ready.load()) { scene_kind = scn_add_req_; scn_add_req_ = -1; }   // checks
        const bool scene_here = scn_here_scene_ >= 0 && lib_.ready.load() && scn_click_on_;
        if (scn_here_scene_ >= 0 && lib_.ready.load()) { scene_kind = scn_here_scene_; scn_here_scene_ = -1; }   // the view's menu: at its point
        if (ImGui::BeginMenu(T("Enemy appears", "Появление врага"))) {
            for (int k = 0; k < SCENE_COUNT; k++) {
                ScnScene probe;
                std::string why;
                const bool ok = scn_scene_defaults(E.scn_atoms, k, probe, why);
                if (ImGui::MenuItem(k == SCENE_LEAP_IN ? "Raptor leaps in" : "Raptor comes in through a door", nullptr, false, ok)) scene_kind = k;
                if (!ok && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
            }
            ImGui::EndMenu();
        }
        if (scene_kind >= 0) {
            ScnScene sc;
            std::string why;
            scn_scene_defaults(E.scn_atoms, scene_kind, sc, why, scene_here ? scn_click_ : nullptr);
            const int df = new_flag(true);
            sc.death_flag = df >= 0 ? df : 250;
            // a fighter's motions when the room's raptor is a scene's (it would twist and fly once it hunts)
            uint64_t key = 0;
            for (const ActorPart& ap : L.c.actors)
                if (ap.block >= 0 && ap.block < (int)L.c.blocks.size() && L.c.blocks[ap.block].dest + ap.model.hdr == sc.model)
                    key = actor_key_blk(L.c.blocks[ap.block].data, L.c.blocks[ap.block].dest, ap.model.hdr);
            const int own = species_motions(L.c, sc.motions);
            const char st = L.c.file->stem.size() >= 3 ? L.c.file->stem[2] : 0;
            const LibSpecies* best = nullptr;
            if (lib_.ready.load())
                for (auto& s : lib_.species) {
                    if (s.kind != sc.dkind || (sc.model && s.key != key) || !s.f) continue;   // no raptor here: any body
                    auto rank = [&](const LibSpecies& x) { return (x.f->stem.size() >= 3 && x.f->stem[2] == st ? 1000 : 0) + x.nmot; };
                    if (!best || rank(s) > rank(*best)) best = &s;
                }
            if (best && (!sc.model || best->nmot > own * 2)) {
                sc.from = strfmt("%s %08X %08X", best->f->stem.c_str(), best->model, best->motions);
                if (!sc.model) { sc.model = best->model; sc.motions = best->motions; }   // its body comes in too
            }
            if (!sc.model) E.msg = "Not added: the game's raptors are still being read - try again in a moment";
            else if (scn_scene_add(E.scn, E.scn_atoms, scene_here && view_rs ? scn_rs_ev_ : E.scn_ev,
                                   cur >= 0 && !on_scene && !(scene_here && view_rs) ? E.scn_sel : std::string(), sc, 30, why) && scenario_commit(L)) {
                int nr = -1, top = -1;   // the new event: the last subroutine
                for (int r = 0; r < (int)E.scn.regions.size(); r++)
                    for (int k : E.scn.regions[r].subs) if (k > top) { top = k; nr = r; }
                if (nr >= 0) {
                    E.scn_ev = nr;
                    for (auto& n : E.scn.regions[nr].nodes) {
                        ScnScene t;
                        if (scn_scene_detect(E.scn_atoms, n, t)) { E.scn_sel = akey(E.scn_atoms[n.atom]); break; }
                    }
                    scn_scroll_ = true;
                    scenario_refresh(L);
                }
            } else if (!why.empty()) {
                E.msg = "Not added: " + why;
            }
            edited = true;
            ImGui::CloseCurrentPopup();
        }
        bool message = false;
        if (ImGui::BeginMenu("Messages")) {
            if (ImGui::MenuItem("Message")) message = true;
            for (const ScnOp* o : scn_ops_of(SC_MESSAGE))
                if (o->op != 0x21 && ImGui::MenuItem(o->name)) { nn.k = ScnNode::CMD; nn.atom = new_cmd(*o); made = true; }
            ImGui::EndMenu();
        }
        if (message) {
            // a new text at the end of the script, the window that shows it (the game paused, as when Regina examines
            // something) and the wait until the player closes it
            nn.k = ScnNode::CMD;
            nn.atom = new_cmd(*scn_op(scn_new_atom(0x21)));
            put16(&E.scn_atoms[nn.atom].b[2], 0xFFFF);
            ScnNode wn;
            wn.atom = add_atom(scn_new_atom(0x12));
            insert_at(list, pos);
            list->insert(list->begin() + std::min(pos, (int)list->size()), wn);
            made = true;
        }
        for (int c = SC_COND; c < SC_COUNT; c++) {
            auto ops = scn_ops_of((ScnCat)c);
            if (ops.empty() || c == SC_COND || c == SC_MESSAGE) continue;
            if (ImGui::BeginMenu(scn_cat_name(c))) {
                for (const ScnOp* o : ops)
                    if (op_item(o)) { nn.k = ScnNode::CMD; nn.atom = new_cmd(*o); made = true; }
                ImGui::EndMenu();
            }
        }
        if (made) {
            if (!list) insert_at(list, pos, from_view);
            pos = std::min(pos, (int)list->size());
            for (auto& w : pre) list->insert(list->begin() + pos++, w);
            list->insert(list->begin() + pos, nn);
            if (pend_text >= 0) {
                ScnNode dn;
                dn.k = ScnNode::DATA;
                dn.atom = pend_text;
                E.scn.regions.back().nodes.push_back(dn);
            }
            E.scn_sel = akey(E.scn_atoms[nn.atom]);
            const bool done = scenario_commit(L);
            if (done && !full.empty()) E.msg = "Added, but " + full + " (Ctrl+Z takes it back)";
            if (done && from_view && view_rs)   // Room start shown, the new line picked
                for (int r = 0; r < (int)E.scn.regions.size(); r++)
                    for (int k : E.scn.regions[r].subs) if (k == 0 && E.scn_ev != r) { E.scn_ev = r; scenario_refresh(L); }
            if (from_view) scn_scroll_ = true;   // the new line in sight
            edited = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (here_req) scn_click_on_ = false;   // used (or the request is gone)
    if (here_req && scn_into_back_ >= 0) {   // (S22d) another page's line is in: this page's Add to as it was
        scn_into_ = scn_into_back_;
        scn_into_back_ = -1;
    }
    if (here_req && scn_page_back_ != K_NONE) {   // (S187) asked for on Doors or Zones: the new line is of that page - back there, picked
        for (const ScriptAtom& a : E.scn_atoms)
            if (akey(a) == E.scn_sel && (scn_page_back_ == K_DOORS ? door_line(a) : scn_quad_at(a) >= 0 && a.b.size() > 2 && a.b[2] >= 1 && a.b[2] <= 11 && a.b[2] != 4))
                scn_page_go_ = scn_page_back_;
        scn_page_back_ = K_NONE;
    }
    // 02.11.2026 (STUDIO_REVIEW_1101 4.2.17): the small form of the ready block picked in "+ Add", under its button (checks:
    // --scn-block-form N opens the form of block N for the shot)
    if (scn_blk_form_req_ >= 0 && (shot_after <= 0 || frame_no >= shot_after - 30)) {
        if (scn_blk_form_req_ < BLK_COUNT) scn_blk_open_ = scn_blk_form_req_;
        scn_blk_form_req_ = -1;
        scn_blk_form_look_ = true;
    }
    if (scn_blk_open_ >= 0) {
        scn_blk_.kind = scn_blk_open_;
        scn_blk_open_ = -1;
        ImGui::OpenPopup("block");
    }
    ImGui::SetNextWindowPos(add_at, ImGuiCond_Appearing, add_pv);
    const int blk_ctx = list_ctx_;   // 30.11.2026 (S94): the form's list as in the studio's window, the panel in it or out (in its
    list_ctx_ = 0;                   // own window the list would take its height from the form ImGui fits to that list)
    if (ImGui::BeginPopup("block")) {
        if (!edited && scn_block_form(L, blk_into)) edited = true;
        keep_on_screen();   // (S94) its room music list dragged taller - the form still on the screen
        grip_at_["blkform"] = {ImGui::GetWindowPos().y, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y};   // (S94) --grow-probe: its top, bottom
        ImGui::EndPopup();
    }
    list_ctx_ = blk_ctx;
    if (scn_clip_sweep_ && !edited && scn_add_req_ < 0 && (flags_ready_.load() || frame_no > 900)) {   // checks (01.11.2026)
        scn_clip_sweep_ = false;
        scn_clip_sweep(L);
        edited = true;   // the model was put back: the list from the next frame
    }
    if (scn_blk_probe_ == 1 && !edited && (fdict_ready_.load() || frame_no > 900)) {   // checks (02.11.2026, 4.2.17)
        scn_blocks_probe(L);
        scn_blk_probe_ = 2;
        edited = true;   // the model was put back: the list from the next frame
    }
    if (scn_mus_probe_ == 1 && !edited && (lib_.ready.load() || frame_no > 3000)) {   // checks (02.11.2026, 4.2 rest, 17f)
        scn_music_probe(L);
        scn_mus_probe_ = 2;
        edited = true;
    }
    if (scn_chdel_probe_ == 1 && !edited && (fdict_ready_.load() || frame_no > 900)) {   // checks (02.11.2026, 4.2 rest, b2b)
        scn_chance_del_probe(L);
        scn_chdel_probe_ = 2;
        edited = true;
    }
    // 01.11.2026 (player: "Ctrl+C, Ctrl+V ... the standard commands of any editor"): the keys over the list or the view and the
    // Edit menu's actions (act_req_) - copy, cut, paste, duplicate the picked line, delete it, pick none
    if (!edited) {
        char want = 0;
        if (act_req_ && strchr("CUVDXN", act_req_)) { want = act_req_; act_req_ = 0; }
        else if (!ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() && !popup_was_ && !scn_gz_ && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) &&
                 editor_keys()) {   // 01.11.2026 (item 21 review): not behind the Cheats window
            // (review: "copy in one room, pick another in the tree, Ctrl+V - nothing"): the Ctrl keys wherever the mouse is, as
            // Ctrl+Z; Delete and Esc over the list or the view
            if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) want = 'C';
            else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_X)) want = 'U';
            else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) want = 'V';
            else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) want = 'D';
            else if ((panel_hov_ || drawer_hov_) && !view_hov_ && !ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Delete, false)) want = 'X';   // the view has its own; s1_fix: F1, not with Ctrl
            else if ((view_hov_ || panel_hov_ || drawer_hov_) && !E.scn_sel.empty() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) want = 'N';
        }
        const std::string ct = cur_t.empty() ? E.scn_sel : cur_t;
        std::string why;
        if (want == 'C' || want == 'U') {
            const json j = scn_clip_make(L, why);
            if (j.is_null()) say_no(E, why);
            else if (want == 'C') E.msg = T("Copied: ", "Скопировано: ") + clip_put(j, ct);
            else if (scn_is_final_end(G, E.scn_atoms, E.scn_sel)) say_no(E, T("Cannot cut the event's last End", "Не вырезается: последний End события"));
            else {
                const std::string t = clip_put(j, ct);
                // 02.11.2026 (4.2 rest, b2b fixes): a chance block's If goes with its setup lines, as Delete takes them (one step)
                int pc = -1;
                const std::vector<std::string> more = lines_with(E, G.nodes, E.scn_sel, &pc);
                if (scn_remove(E.scn, E.scn_atoms, E.scn_ev, E.scn_sel)) {
                    for (const std::string& k : more) scn_remove(E.scn, E.scn_atoms, E.scn_ev, k);
                    E.scn_sel.clear();
                    if (scenario_commit(L)) {
                        E.msg = T("Cut: ", "Вырезано: ") + t;
                        E.hist_next = pc >= 0 ? strfmt(T("Cut chance block %d %%", "Вырезание: С шансом %d %%"), pc) : T("Cut ", "Вырезание: ") + t;
                    }
                }
                edited = true;
            }
        } else if (want == 'V' || want == 'D') {
            const json j = want == 'D' ? scn_clip_make(L, why) : clip_get();
            const std::string t = !j.is_object() ? std::string() : want == 'D' ? ct : j.value("title", std::string());
            if (!j.is_null() && scn_clip_paste(L, j, why, want == 'D')) {
                E.msg = (want == 'D' ? T("Duplicated: ", "Дублировано: ") : T("Pasted: ", "Вставлено: ")) + t;
                // 02.11.2026 (4.2 rest, b2b fixes): nouns in Russian, as the other steps
                E.hist_next = (want == 'D' ? T("Duplicate ", "Дублирование: ") : T("Paste ", "Вставка: ")) + t;
            } else say_no(E, why.empty() ? std::string(T("Nothing copied yet", "Ещё ничего не скопировано")) : why);
            edited = true;
        } else if (want == 'X' && !E.scn_sel.empty() && scn_is_final_end(G, E.scn_atoms, E.scn_sel)) {
            say_no(E, T("Cannot delete the event's last End", "Не удаляется: последний End события"));
        } else if (want == 'X' && !E.scn_sel.empty()) {
            scn_delete_line(L, E.scn_sel);   // 02.11.2026 (4.2 rest, b2b): a chance block's If with its setup lines
            edited = true;
        } else if (want == 'N') {
            E.scn_sel.clear();
            cur = -1;
            scenario_refresh(L);
        }
        if (want && want != 'X' && want != 'N') E.msg_seen.clear();   // the same words again show again
    }
    const bool can_edit = !edited && cur >= 0 && !scn_is_final_end(G, E.scn_atoms, E.scn_sel);
    ImGui::SameLine();
    ImGui::BeginDisabled(!can_edit);
    if (ImGui::Button(T("Delete###scn_del", "Удалить###scn_del")) && can_edit) {
        scn_delete_line(L, E.scn_sel);   // 02.11.2026 (4.2 rest, b2b): a chance block's If with its setup lines
        edited = true;
    }
    // 02.11.2026 (4.2 rest, b2b fixes): what it deletes when that is more than the line, why it is off
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        int pc = -1;
        if (can_edit) lines_with(E, G.nodes, E.scn_sel, &pc);
        if (cur < 0) ImGui::SetTooltip("%s", T("Pick a line", "Выбери строку"));
        else if (!edited && !can_edit) ImGui::SetTooltip("%s", T("The event's last End stays", "Последний End события остаётся"));
        else if (pc >= 0) ImGui::SetTooltip("%s", T("Deletes the whole chance block (one undo step)", "Удаляет весь блок шанса (один шаг отмены)"));
    }
    ImGui::SameLine();
    auto move = [&](int dir) {
        if (scn_move(G, E.scn_atoms, E.scn_sel, dir)) scenario_commit(L);
    };
    if (ImGui::ArrowButton("up", ImGuiDir_Up) && can_edit) {
        move(-1);
        edited = true;
    }
    ImGui::SameLine();
    if (ImGui::ArrowButton("down", ImGuiDir_Down) && can_edit) {
        move(1);
        edited = true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("+ Event###scn_ev", "+ Событие###scn_ev")) && !edited) {
        // a new subroutine: an empty event (End) that "Start event" in another one starts
        const int ai = add_atom(scn_new_atom(0x04));
        for (auto& a : E.scn_atoms) {
            if (a.kind != ScriptAtom::DIR) continue;
            ScriptSym sy;
            sy.at = (int)a.b.size();
            sy.type = 2;
            sy.tnew = E.scn_atoms[ai].nid;
            a.b.insert(a.b.end(), 4, 0);
            a.syms.push_back(sy);
            ScnRegion g;
            g.subs.push_back((int)a.b.size() / 4 - 1);
            ScnNode nn;
            nn.atom = ai;
            g.nodes.push_back(nn);
            E.scn.regions.push_back(std::move(g));
            break;
        }
        if (scenario_commit(L)) E.scn_ev = (int)E.scn.regions.size() - 1;
        E.scn_sel.clear();
        edited = true;
    }
    if (part == 1) {   // (S22b) the drawer: its lines and buttons; the panel beside it shows the picked line's fields
        ImGui::EndGroup();
        scn_drawer_edit_ = edited;
        return;
    }
    if (edited) return;   // the model was rebuilt: the fields show from the next frame
    ImGui::Separator();
    fields();
}

// ---------------------------------------------------------------- the places of the event in the 3D view
// 14.10.2026 (player: "everything that changes and is assigned is seen in the viewport and edited in it - move, point,
// assign"): a click on a marker picks its command in the list and drags it along the floor at once. The picked command:
// a point - axes X / up / Z, the square in its middle (or the marker) along the floor, the ring of an actor turns it
// (Shift - steps of 11.25 deg; Q / E or Ctrl + wheel - turn); a zone - the square in the middle moves all of it, the
// corners one by one. The bytes change while the mouse is held (the fields below follow); the script is rebuilt when it
// is let go. 02.11.2026 (STUDIO plan item 23, S1.2): these handles are the room views' one tool (manip.h), as in Enemies and
// Items: Esc or a right press in a drag puts the line back with no step (F5), the step is named after what moved (F2), an
// actor's up arrow keeps to the game's floor within 200 mm (F3), the keys act over the view or the panel and never with Ctrl
// (F1), every handle over a dark outline (F6)
namespace {

// a point inside a convex quad on the screen; its area (to prefer the smallest of zones one inside another)
bool in_quad(const float q[4][2], float x, float y, float& area) {
    int pos = 0, neg = 0;
    area = 0;
    for (int k = 0; k < 4; k++) {
        const float* a = q[k];
        const float* b = q[(k + 1) % 4];
        const float c = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
        (c >= 0 ? pos : neg)++;
        area += a[0] * b[1] - b[0] * a[1];
    }
    area = fabsf(area) * 0.5f;
    return pos == 0 || neg == 0;
}

}  // namespace

int tl_lane_of(const VmEvent& e);   // ui_scn_timeline.cpp (S125: an actor's lines)

bool App::scenario_viewport(bool hovered, float img_x, float img_y) {
    Loaded* L = load(sel_.f);
    if (!L) return false;
    ensure_edit(*L);
    if (!scenario_sync(*L)) return false;
    RoomEdit& E = L->ed;
    // 11.11.2026 (S38e): the room's placed actors leave the view while the Timeline shows the run's, come back after (one rebuild)
    if (!scn_paged_ && (stl_actors_on(*L) && !placed_actors()) != view_dummies_off_) room_mesh(*L, true);   // (S125) paging: the run's room
    if (E.scn_text || E.scn_ev < 0 || E.scn_ev >= (int)E.scn.regions.size()) {
        manip_.reset();
        scn_back_.clear();
        scn_back_at_ = -1;
        return false;
    }
    // 08.11.2026 (S22d): a line or an enemy's scene another page's menu asked for - the panel adds it at that point to the top of
    // Room start (this page's Add to as it was after it); a paste of lines - as Ctrl+V here
    if (scn_page_go_ != K_NONE) {   // (S187) the door or the zone is in: its page again
        const Kind k = scn_page_go_;
        scn_page_go_ = K_NONE;
        dz_key_ = E.scn_sel;
        dz_room_ = L->c.file->stem;
        keep_view_next_ = true;
        select(Sel{L->c.file, k, -1, -1});
        return false;
    }
    if (room_add_due(*L, K_SCRIPT)) {
        RoomAdd a = room_add_;
        room_add_ = RoomAdd();
        room_add_mid(*L, a);
        if (a.what < 0) act_ask(a.act);
        else {
            for (int k = 0; k < 3; k++) scn_click_[k] = a.at[k];
            add_floor_ = a.floor;
            if (scn_into_back_ < 0) scn_into_back_ = scn_into_;
            scn_into_ = 0;
            if (a.what == 3) scn_here_op_ = a.op;
            else scn_here_scene_ = a.id;
            scn_click_on_ = true;
        }
    }
    const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
    ImGuiIO& io = ImGui::GetIO();
    const float mx = io.MousePos.x - img_x, my = io.MousePos.y - img_y;
    auto find_key = [&](const std::string& key) {
        for (int i = 0; i < (int)E.scn_atoms.size(); i++)
            if (E.scn_atoms[i].kind == ScriptAtom::OP && akey(E.scn_atoms[i]) == key) return i;
        return -1;
    };
    auto rd = [](const ScriptAtom& a, int at) { return (float)(int16_t)le16(&a.b[at]); };
    if (scn_pt_key_ != E.scn_sel) {   // another line picked (the list, Undo): the tool lets go, on the line's first point
        scn_pt_key_ = E.scn_sel;
        scn_pt_ = 0;
        manip_.reset();
        scn_back_.clear();
        scn_back_at_ = -1;
    }
    // 14.10.2026: closed scene blocks - their lines are not markers, the block's points are (in its lines: p.atom)
    std::set<int> hidden;
    std::map<int, std::vector<ScnPoint>> spts;
    for (int g = 0; g < (int)E.scn.regions.size(); g++)   // (S125) every event's marks: the one shown and the others, dim
        if (g == E.scn_ev || !E.scn.regions[g].subs.empty()) scene_marks(E, E.scn.regions[g].nodes, hidden, spts);
    auto points_of = [&](int i) { auto it = spts.find(i); return it != spts.end() ? it->second : scn_points(E.scn_atoms[i]); };
    auto host_i = [](int i, const ScnPoint& p) { return p.atom >= 0 ? p.atom : i; };
    auto host = [&](int i, const ScnPoint& p) -> ScriptAtom& { return E.scn_atoms[host_i(i, p)]; };
    auto is_actor = [](const ScriptAtom& h, const ScnPoint& p) {   // an actor stands at the point (its kind names it)
        return p.turn_at >= 0 && h.b.size() > 2 && (h.b[0] == 0x20 || h.b[0] == 0x59 || h.b[0] == 0x5B);
    };
    bool took = false;
    // ---- the picked command and the tool's spec of it: the point the tool sits on has the arrows, the square and an actor's
    // ring (the mark along the game's floor, the up arrow onto a floor within 200 mm - F3); the zone's middle and sides (S37c:
    // no corners) and the line's other points are the tool's extras. Tested as scn_gz_ tested them: the middle, the square, the
    // other points, the nearest arrow, the ring (8 px each way, the arrows 8, the ring 7), the sides last
    int pi = find_key(E.scn_sel);
    std::vector<ScnPoint> pts;
    int qa = -1;
    float qy = 0, ox = 0, oy = 0, oz = 0;
    float qs[4][2] = {}, qc[2] = {0, 0};     // the zone's corners and middle on the image (q_ok: all of them in front of the eye)
    std::vector<std::array<float, 2>> psc;   // the screen place of every point (-1e9: off the screen)
    bool q_ok = false, can_turn = false;
    ManipSpec spec;
    auto geometry = [&]() {
        q_ok = can_turn = false;
        psc.clear();
        pts.clear();
        qa = -1;
        spec = ManipSpec();
        spec.pivot = false;
        if (pi < 0) return;
        const ScriptAtom& a = E.scn_atoms[pi];
        pts = points_of(pi);
        qa = scn_quad_at(a);
        if (qa >= 0) {
            qy = scn_quad_y(a);
            q_ok = true;
            float cx = 0, cz = 0;
            for (int k = 0; k < 4; k++) {
                const float x = rd(a, qa + k * 4), z = rd(a, qa + k * 4 + 2);
                cx += x * 0.25f; cz += z * 0.25f;
                if (!v3d_.project(x, qy, z, qs[k][0], qs[k][1])) q_ok = false;
            }
            if (!v3d_.project(cx, qy, cz, qc[0], qc[1])) q_ok = false;
            if (q_ok) {   // the middle - the whole zone by whole steps (10.11.2026, S37c, the player: no corners - it stays a rectangle)
                ManipHandle e;
                e.id = SCN_MIDDLE;
                e.at[0] = cx;
                e.at[1] = qy;
                e.at[2] = cz;
                e.col = IM_COL32(240, 240, 240, 235);
                e.moves = 3;   // by the mouse's own move on the zone's height from the press
                e.steady = true;   // S37d: at a view along the floor a steady way, never off to the horizon
                e.snap_delta = true;
                e.prio = 10;
                spec.handles.push_back(e);
            }
            for (int k = 0; k < 4 && q_ok; k++) {   // 10.11.2026 (S37c): a side - straight out or in (ui.h zone_side_handle)
                const int j = (k + 1) & 3;
                const float ca[2] = {rd(a, qa + k * 4), rd(a, qa + k * 4 + 2)}, cb[2] = {rd(a, qa + j * 4), rd(a, qa + j * 4 + 2)};
                const float mid[2] = {cx, cz}, rin = zone_side_room(qs[k], qs[j], qc);
                if (rin < 0) continue;
                ManipHandle h = zone_side_handle(SCN_SIDE + k, ca, cb, mid, qy);
                h.r_in = rin;
                spec.handles.push_back(h);
            }
        }
        if (pts.empty()) return;
        scn_pt_ = std::clamp(scn_pt_, 0, (int)pts.size() - 1);
        for (int k = 0; k < (int)pts.size(); k++) {
            const ScriptAtom& h = host(pi, pts[k]);
            const float x = rd(h, pts[k].at), y = rd(h, pts[k].at + 2), z = rd(h, pts[k].at + 4);
            std::array<float, 2> s = {-1e9f, -1e9f};
            v3d_.project(x, y, z, s[0], s[1]);
            psc.push_back(s);
            if (k == scn_pt_) continue;
            ManipHandle e;   // another point of the line: a press puts the tool on it and drags it by its mark
            e.id = SCN_POINT + k;
            e.at[0] = x; e.at[1] = y; e.at[2] = z;
            e.col = IM_COL32(110, 230, 240, 235);
            e.prio = 35;
            spec.handles.push_back(e);
        }
        const ScnPoint& p = pts[scn_pt_];
        const ScriptAtom& h = host(pi, p);
        ox = rd(h, p.at); oy = rd(h, p.at + 2); oz = rd(h, p.at + 4);
        can_turn = p.turn_at >= 0;
        spec.pivot = true;
        spec.at[0] = spec.spin[0] = ox;
        spec.at[1] = spec.spin[1] = oy;
        spec.at[2] = spec.spin[2] = oz;
        spec.turn = can_turn ? (int)le16(&h.b[p.turn_at]) & 4095 : -1;   // the ring and Q / E: an actor only
        spec.stands = can_turn;
        spec.y_stick = is_actor(h, p) ? 200 : 0;
    };
    geometry();
    const ManipEnv env = manip_env(hovered, img_x, img_y);
    // 01.11.2026: F - look at the picked command's place (the point picked, else the middle of its zone); 02.11.2026 (S1.2, F1):
    // over the view or the panel by the tool's gate (no field typed in, no menu, no Ctrl); none while the right button flies
    // the view (nor the view's own F of the whole room)
    const bool fkey = ImGui::IsKeyPressed(ImGuiKey_F, false);
    const bool look_req = scn_look_req_;   // 08.11.2026 (S19): the right click menu's Look at it
    scn_look_req_ = false;
    if (pi >= 0 && fkey && (hovered || panel_hov_) && !io.WantTextInput && (fly_hold_ || qe_block_)) focus_done_ = true;
    if (pi >= 0 && ((fkey && env.keys) || look_req) && (!pts.empty() || qa >= 0)) {
        if (!pts.empty()) v3d_.focus(ox, oy - 900, oz, 4500);
        else {
            const ScriptAtom& a = E.scn_atoms[pi];
            float cx = 0, cz = 0;
            for (int k = 0; k < 4; k++) { cx += rd(a, qa + k * 4) * 0.25f; cz += rd(a, qa + k * 4 + 2) * 0.25f; }
            v3d_.focus(cx, qy, cz, 6000);
        }
        view_cam_ = -1;
        view_regina_ = false;
        focus_done_ = true;
    }
    if (scn_probe_) {   // checks: where the handle is, the bytes before the drag, the report after it
        const ManipGeo pg = manip_geo(v3d_, spec);
        const int ti = scn_probe_key_.empty() ? pi : find_key(scn_probe_key_);
        if (!scn_probe_key_.empty() && ti >= 0) {   // the marker of another command: its first point (the foot) or the zone's middle
            const ScriptAtom& a = E.scn_atoms[ti];
            const auto ps = scn_points(a);
            const int q = scn_quad_at(a);
            float x = 0, y = 0, z = 0, sx, sy;
            if (!ps.empty()) { x = rd(a, ps[0].at); y = rd(a, ps[0].at + 2); z = rd(a, ps[0].at + 4); }
            else if (q >= 0) { y = scn_quad_y(a); for (int k = 0; k < 4; k++) { x += rd(a, q + k * 4) * 0.25f; z += rd(a, q + k * 4 + 2) * 0.25f; } }
            if (v3d_.project(x, y, z, sx, sy)) { scn_probe_t_[0] = img_x + sx; scn_probe_t_[1] = img_y + sy; }
        } else if (q_ok) { scn_probe_t_[0] = img_x + qc[0]; scn_probe_t_[1] = img_y + qc[1]; }
        else if (pg.ok) { scn_probe_t_[0] = img_x + pg.so[0]; scn_probe_t_[1] = img_y + pg.so[1]; }
        auto hex = [&](int i) {
            std::string h;
            if (i >= 0) for (uint8_t v : E.scn_atoms[i].b) h += strfmt("%02X ", v);
            return h;
        };
        if (frame_no == 40) scn_probe_before_ = hex(ti);
        if (frame_no == 66) {
            std::string line;
            const size_t at = E.script.find(E.scn_sel + "  ");
            if (at != std::string::npos) line = E.script.substr(at, E.script.find('\n', at) - at);
            // 14.10.2026: the lines of the whole event (a scene block keeps its points in several of them)
            std::vector<int> ev;
            for (auto& n : E.scn.regions[E.scn_ev].nodes) atoms_of(n, ev);
            for (int i : ev) {
                const size_t p = E.script.find(akey(E.scn_atoms[i]) + "  ");
                if (p != std::string::npos) line += "\n  " + E.script.substr(p, E.script.find('\n', p) - p);
            }
            write_text(u8path(shot_path + ".scn.txt"),
                       strfmt("command %s\nhandle at %.0f %.0f, dragged %.0f %.0f px\nbefore %s\nafter  %s\nscript changed: %s\nline: %s\n",
                              E.scn_sel.c_str(), scn_probe_t0_[0], scn_probe_t0_[1], scn_probe_d_[0], scn_probe_d_[1], scn_probe_before_.c_str(),
                              hex(scn_probe_key_.empty() ? pi : find_key(scn_probe_key_)).c_str(), E.dirty_script ? "yes" : "no", line.c_str()));
        }
    }
    // ---- the tool: what is under the mouse, a press on a handle, the drag, Q / E and Ctrl + wheel (manip.h); 01.11.2026
    // (review): Alt + drag turns the view
    const ManipOut mo = manip_.frame(env, spec, !io.KeyAlt);
    const int hot = scn_gz_number(manip_.hot(), false);   // as scn_gz_ numbered it (ui.h)
    if (manip_) {   // 02.11.2026 (item 23, S1.0): --manip-probe reads them
        const ManipGeo& g = manip_.geo();
        std::vector<ImVec2> ring;
        for (size_t k = 0; k + 1 < g.ring.size(); k += 2) ring.push_back(ImVec2(g.ring[k], g.ring[k + 1]));
        manip_seen_scn(hovered, img_x, img_y, r0, r1, hot, g.ok, g.so, g.tip, ring, g.len_mm, can_turn, q_ok, qs, qc, psc);
    }
    // a marker of the event under the mouse: a point (its foot, the middle and the top of its pole) within 18 pixels, else
    // the smallest zone the mouse is in (01.11.2026: what a click picks, what lights up under the mouse)
    // 13.12.2026 (S125): the marks of every event the game starts are there (scenario_refresh) - the event shown's first, a click on
    // another's opens its event; ev_of: an atom's event
    std::vector<int> ids, cur_ids;
    std::map<int, int> ev_of;
    const int ev0 = E.scn_ev;
    for (auto& n : E.scn.regions[ev0].nodes) atoms_of(n, cur_ids);
    for (int i : cur_ids) ev_of[i] = ev0;
    for (int g = 0; g < (int)E.scn.regions.size(); g++) {
        if (g == ev0 || E.scn.regions[g].subs.empty()) continue;
        std::vector<int> o;
        for (auto& n : E.scn.regions[g].nodes) atoms_of(n, o);
        for (int i : o) ev_of.emplace(i, g);
    }
    for (const auto& kv : ev_of) ids.push_back(kv.first);
    auto other = [&](int i) {
        const auto it = ev_of.find(i);
        return it != ev_of.end() && it->second != ev0;
    };
    auto mark_at = [&](int& best_pt, bool& best_is_pt) {
        int best = -1;
        best_pt = 0;
        best_is_pt = false;
        float bd = 18.0f * 18.0f, barea = 1e30f;
        for (int i : ids) {
            const ScriptAtom& a = E.scn_atoms[i];
            if (a.kind != ScriptAtom::OP || a.b.empty() || hidden.count(i)) continue;
            const auto ps = points_of(i);
            for (int k = 0; k < (int)ps.size(); k++) {
                const ScriptAtom& h = host(i, ps[k]);
                const float x = rd(h, ps[k].at), y = rd(h, ps[k].at + 2), z = rd(h, ps[k].at + 4);
                for (float up : {0.0f, ps[k].turn_at >= 0 ? 900.0f : 300.0f, ps[k].turn_at >= 0 ? 1800.0f : 600.0f}) {
                    float sx, sy;
                    if (!v3d_.project(x, y - up, z, sx, sy)) continue;
                    const float d = ((sx - mx) * (sx - mx) + (sy - my) * (sy - my)) * (other(i) ? 2.25f : 1.0f);   // (S125) the event shown's first
                    if (d < bd) { bd = d; best = i; best_pt = k; best_is_pt = true; }
                }
            }
        }
        if (!best_is_pt)
            for (int i : ids) {
                const ScriptAtom& a = E.scn_atoms[i];
                const int q = scn_quad_at(a);
                if (q < 0 || hidden.count(i)) continue;
                const float y = scn_quad_y(a);
                float s[4][2];
                bool ok = true;
                for (int k = 0; k < 4 && ok; k++) ok = v3d_.project(rd(a, q + k * 4), y, rd(a, q + k * 4 + 2), s[k][0], s[k][1]);
                float area;
                if (ok && in_quad(s, mx, my, area)) {
                    if (other(i)) area *= 4.0f;   // (S125) the event shown's zones first
                    if (area < barea) { barea = area; best = i; }
                }
            }
        return best;
    };
    // 13.12.2026 (S125, the player: "a character simply cannot be picked - not in the script while it plays, not anywhere; they are
    // picked not at all obviously"): paging through, an actor of the run at the playhead under the mouse (within 18 px of its post,
    // foot to head) - the line of the event shown (or of what it starts) that put it where it is: the last that placed it or sent it
    // to a point by the playhead, else the first after; in a closed scene block - the block, at that point
    auto pos_pt = [&](int atom) {   // the point an actor stands at or goes to (not where it looks, not a camera's)
        const std::vector<ScnPoint> ps = scn_points(E.scn_atoms[atom]);
        for (int k = 0; k < (int)ps.size(); k++)
            if (!std::strcmp(ps[k].name, "place") || !std::strcmp(ps[k].name, "point")) return k;
        return -1;
    };
    auto actor_at = [&]() {
        int best = -1;
        if (!scn_paged_ || !stl_actors_on(*L) || !scr_.tl || scr_.f != L->c.file) return best;
        const VmState* st = stl_state();
        if (!st) return best;
        float bd = 18.0f * 18.0f;
        for (int k = 0; k < kVmActors; k++) {
            const VmActor& a = st->act[k];
            if (!a.live || !a.shown) continue;
            if (k == 10 && cams_reg_f_ == L->c.file && (view_walk_ || view_regina_)) continue;   // the player walks his own Regina
            // (S188) by its post, and by the figure where the motion carries it (hanging under the edge, half a metre off its place)
            for (int w = 0; w < (a.posed && fig_models() ? 2 : 1); w++) {
                const float* p = w ? a.body : a.pos;
                const float y0 = w ? a.body[1] + 850 : a.pos[1], y1 = w ? a.body[1] - 750 : a.pos[1] - 1700;
                float fx, fy, hx, hy;
                if (!v3d_.project(p[0], y0, p[2], fx, fy) || !v3d_.project(p[0], y1, p[2], hx, hy)) continue;
                const float vx = hx - fx, vy = hy - fy, l2 = vx * vx + vy * vy;
                const float u = l2 > 1e-6f ? std::clamp(((mx - fx) * vx + (my - fy) * vy) / l2, 0.0f, 1.0f) : 0.0f;
                const float dx = fx + vx * u - mx, dy = fy + vy * u - my, d = dx * dx + dy * dy;
                if (d < bd) {
                    bd = d;
                    best = k;
                }
            }
        }
        return best;
    };
    auto actor_line = [&](int k) {   // its line (an atom); -1: no line of the event shown moves it
        if (k < 0 || !stl_.tl || stl_.tl != scr_.tl || E.scn_atoms.size() != scr_.atoms.size()) return -1;
        if (scn_al_tl_ == stl_.tl && scn_al_tick_ == scr_tick_ && scn_al_k_ == k && scn_al_ev_ == E.scn_ev) return scn_al_;
        std::vector<std::pair<int, int>> by;   // its lines by the playhead: the tick, the atom
        int after = -1, ta = 0;
        for (const VmEvent& e : stl_.tl->events) {
            if (tl_lane_of(e) != 1 || e.slot != k || e.atom < 0 || e.atom >= (int)E.scn_atoms.size() || !stl_.mine.count(e.atom)) continue;
            if (pos_pt(e.atom) < 0) continue;
            if (e.tick <= scr_tick_) by.push_back({e.tick, e.atom});
            else if (after < 0 || e.tick < ta) {
                ta = e.tick;
                after = e.atom;
            }
        }
        std::stable_sort(by.begin(), by.end(), [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first < b.first; });
        int line = by.empty() ? after : by.back().second;
        // 23.12.2026 (S188, the player in ST404: "I want to correct Regina's place in this scene and cannot"): a line that sends it to
        // a point holds it once it is nearer that point than where it set out from (at a walk's first tick the mouse moved the walk's
        // end, she stood where she was; a line that turns it to a point never held it): else the line before - one that placed it, or
        // that brought it where it stood when the next came
        auto pos = [&](int tick, float p[3]) {
            const VmState s = stl_.tl->at(std::clamp(tick, 0, stl_.tl->end));
            for (int q = 0; q < 3; q++) p[q] = s.act[k].pos[q];
        };
        float at[3], from[3];
        if (!by.empty()) pos(scr_tick_, at);
        for (size_t i = by.size(), n = 0; i-- > 0 && n < 12; n++) {
            const ScriptAtom& a = E.scn_atoms[(size_t)by[i].second];
            const ScnPoint p = scn_points(a)[(size_t)pos_pt(by[i].second)];
            bool holds = !std::strcmp(p.name, "place");
            if (!holds) {
                pos(by[i].first, from);
                const float to = std::hypot(at[0] - rd(a, p.at), at[2] - rd(a, p.at + 4)), gone = std::hypot(at[0] - from[0], at[2] - from[2]);
                holds = i + 1 == by.size() ? to <= gone : to <= 200.0f;
            }
            if (holds) {
                line = by[i].second;
                break;
            }
            for (int q = 0; q < 3; q++) at[q] = from[q];
        }
        scn_al_tl_ = stl_.tl;
        scn_al_tick_ = scr_tick_;
        scn_al_k_ = k;
        scn_al_ev_ = E.scn_ev;
        return scn_al_ = line;
    };
    auto owner = [&](int atom, int& pt) {   // the line a click takes for it (its closed scene block, else itself), its point there
        pt = 0;
        if (atom < 0) return -1;
        const int own = pos_pt(atom);
        if (own < 0) return -1;
        const int at = scn_points(E.scn_atoms[atom])[own].at;
        for (const auto& kv : spts)
            for (int k = 0; k < (int)kv.second.size(); k++)
                if ((kv.second[k].atom >= 0 ? kv.second[k].atom : kv.first) == atom && kv.second[k].at == at) {
                    pt = k;
                    return ev_of.count(kv.first) ? kv.first : -1;
                }
        if (hidden.count(atom)) return -1;
        pt = own;
        return ev_of.count(atom) ? atom : -1;
    };
    // (S125, checks) --scn-drag-probe dx,dy --scn-probe-actor K: the mouse at actor K of the run (the middle of its post), pressed
    // and dragged from there; <shot>.actors.txt - the run's actors at the playhead, the line a click on each takes
    if (scn_probe_ && scn_probe_actor_ >= 0 && frame_no <= 40) {
        const VmState* st = scn_paged_ && stl_actors_on(*L) ? stl_state() : nullptr;
        std::string rep = strfmt("tick %d, event %d, paging %d, run %s\n", scr_tick_, E.scn_ev, scn_paged_ ? 1 : 0, st ? "yes" : "no");
        scn_probe_t_[0] = scn_probe_t_[1] = -1;
        for (int k = 0; st && k < kVmActors; k++) {
            const VmActor& a = st->act[k];
            if (!a.live || !a.shown) continue;
            float sx = -1, sy = -1;
            const bool on = a.posed && fig_models() ? v3d_.project(a.body[0], a.body[1], a.body[2], sx, sy)   // (S188) her figure's pelvis
                                                    : v3d_.project(a.pos[0], a.pos[1] - 850, a.pos[2], sx, sy);
            int apt = 0;
            const int ln = owner(actor_line(k), apt);
            rep += strfmt("actor %d at %.0f %.0f %.0f, its pelvis %.0f %.0f %.0f, on screen %s %.0f %.0f, line %s point %d\n", k, a.pos[0], a.pos[1],
                          a.pos[2], a.body[0], a.body[1], a.body[2], on ? "yes" : "no", sx, sy, ln >= 0 ? akey(E.scn_atoms[ln]).c_str() : "-", apt);
            if (k != scn_probe_actor_ || !on) continue;
            scn_probe_t_[0] = img_x + sx;
            scn_probe_t_[1] = img_y + sy;
            if (frame_no == 40 && ln >= 0) {
                scn_probe_before_.clear();
                for (uint8_t v : E.scn_atoms[ln].b) scn_probe_before_ += strfmt("%02X ", v);
                scn_probe_before_ += "(" + akey(E.scn_atoms[ln]) + ")";
            }
        }
        if (frame_no == 40) write_text(u8path(shot_path + ".actors.txt"), rep);
    }
    // a press on another point of the line: the tool onto it, dragged by its mark; on no handle: the marker under the mouse
    // picks its line and drags it (a point by its mark, a zone by its middle); the square drags the point at its own height
    if (hovered && !io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const int h = manip_.handle();
        if (h >= MH_EXTRA + SCN_POINT) {
            scn_pt_ = h - MH_EXTRA - SCN_POINT;
            geometry();
            manip_.reset();
            manip_.grab(env, spec, MH_BODY);
            took = true;
        } else if (manip_.busy()) took = true;
        else {
            int best_pt = 0;
            bool best_is_pt = false;
            int best = mark_at(best_pt, best_is_pt);
            // 08.11.2026 (S22e): a press again on the spot of the last click - the line that click took (a drag moves it; let go
            // unmoved - room_cycle takes the next line there)
            if (best >= 0 && cyc_.again && cyc_.page == 5 && cyc_.at >= 0 && cyc_.at < (int)cyc_.hits.size()) {
                const RoomHit& ch = cyc_.hits[cyc_.at];
                if (ch.idx >= 0 && ch.idx < (int)E.scn_atoms.size() && akey(E.scn_atoms[ch.idx]) == ch.key) {
                    best = ch.idx;
                    best_is_pt = ch.pt >= 0;
                    best_pt = std::max(0, ch.pt);
                }
            }
            int apt = 0;   // (S125) an actor of the run under the mouse (no mark of the event shown nearer): its line, dragged
            const int aln = best >= 0 && best_is_pt && !other(best) ? -1 : owner(actor_line(actor_at()), apt);
            if (aln >= 0) {
                if (other(aln)) {   // a line of what the event starts: that event, the playhead where it is
                    stl_want_tick_ = scr_tick_;
                    E.scn_ev = ev_of[aln];
                }
                scr_play_ = false;
                E.scn_sel = akey(E.scn_atoms[aln]);
                scn_pt_key_ = E.scn_sel;
                scn_pt_ = apt;
                scn_scroll_ = true;
                pi = aln;
                geometry();
                if (!pts.empty() && manip_geo(v3d_, spec).ok) manip_.grab(env, spec, MH_BODY);
                scenario_refresh(*L);
                took = true;
            } else if (best >= 0) {
                if (other(best)) {   // (S125) another event's mark: its event (one the event shown starts - the playhead stays)
                    if (scn_paged_ && stl_.mine.count(best)) stl_want_tick_ = scr_tick_;
                    E.scn_ev = ev_of[best];
                }
                E.scn_sel = akey(E.scn_atoms[best]);
                scn_pt_key_ = E.scn_sel;
                scn_pt_ = best_is_pt ? best_pt : 0;
                scn_scroll_ = true;
                pi = best;
                geometry();
                if (best_is_pt && manip_geo(v3d_, spec).ok) manip_.grab(env, spec, MH_BODY);
                else if (!best_is_pt && q_ok) manip_.grab(env, spec, MH_EXTRA + SCN_MIDDLE);
                scenario_refresh(*L);
                took = true;
            }
        }
    }
    // 08.11.2026 (S22e, PLAN_43 S9): every marker there in the order a click takes them - the points within 18 px (the nearest
    // first), then the zones the mouse is in (the smallest first): room_cycle's list (a click again on the same spot - the next)
    if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        struct OwnHit { float d; RoomHit h; };
        std::vector<OwnHit> own_pts, own_quads;
        for (int i : cur_ids) {   // (S125) the event shown's
            const ScriptAtom& a = E.scn_atoms[i];
            if (a.kind != ScriptAtom::OP || a.b.empty() || hidden.count(i)) continue;
            const int lk = line_room_kind(a);
            RoomHit oh;
            oh.kind = lk >= 0 ? lk : 5;
            oh.idx = i;
            oh.key = akey(a);
            const auto ops = points_of(i);
            float od = 18.0f * 18.0f;
            for (int k = 0; k < (int)ops.size(); k++) {
                const ScriptAtom& ha = host(i, ops[k]);
                const float ox = rd(ha, ops[k].at), oy = rd(ha, ops[k].at + 2), oz = rd(ha, ops[k].at + 4);
                for (float up : {0.0f, ops[k].turn_at >= 0 ? 900.0f : 300.0f, ops[k].turn_at >= 0 ? 1800.0f : 600.0f}) {
                    float sx, sy;
                    if (!v3d_.project(ox, oy - up, oz, sx, sy)) continue;
                    const float d = (sx - mx) * (sx - mx) + (sy - my) * (sy - my);
                    if (d < od) {
                        od = d;
                        oh.pt = k;
                    }
                }
            }
            if (oh.pt >= 0) {
                own_pts.push_back({od, oh});
                continue;
            }
            const int oq = scn_quad_at(a);
            if (oq < 0) continue;
            const float qy = scn_quad_y(a);
            float s[4][2];
            bool ok = true;
            for (int k = 0; k < 4 && ok; k++) ok = v3d_.project(rd(a, oq + k * 4), qy, rd(a, oq + k * 4 + 2), s[k][0], s[k][1]);
            float area;
            if (ok && in_quad(s, mx, my, area)) own_quads.push_back({area, oh});
        }
        auto by_d = [](const OwnHit& a, const OwnHit& b) { return a.d < b.d; };
        std::stable_sort(own_pts.begin(), own_pts.end(), by_d);
        std::stable_sort(own_quads.begin(), own_quads.end(), by_d);
        cyc_own_.clear();
        for (const OwnHit& o : own_pts) cyc_own_.push_back(o.h);
        for (const OwnHit& o : own_quads) cyc_own_.push_back(o.h);
    }
    // ---- dragging: the bytes of the picked command; 01.11.2026: a press alone only picks (the mouse has to go 3 px), the step
    // of the view's corner (the dragged coordinates to its grid, a turn to its multiples), a point an actor stands at goes along
    // the game's floor and takes its height (by the square - at its own height). 02.11.2026 (S1.2): the tool says where (from
    // the press and the mouse); the line's bytes are written here (clamped to +-32760) and its 3D lines follow; let go - the
    // script rebuilt, the step named after the line (F2); Esc or a right press - the line as at the drag's start, no step (F5)
    if (manip_.holds()) took = true;
    std::string tip_text;
    const int mh = mo.handle;
    auto side_h = [](int h) { return h >= MH_EXTRA + SCN_SIDE && h < MH_EXTRA + SCN_SIDE + 4; };   // S37c
    const bool on_quad = mh == MH_EXTRA + SCN_MIDDLE || side_h(mh), on_pt = mh >= MH_X && mh <= MH_CENTRE;
    // F2: the step named after the line with the number the list shows, so that History tells two of a kind apart ("Turn
    // Raptor (slot 2)", "Move Zone 7 (Message zone)", a side "Resize Zone 7 (Message zone)", "Move Light 1", an item zone
    // by its item; a line of more points: which one)
    auto step_name = [&](int h) {
        std::string t;
        if (pi < 0 || E.scn_atoms[pi].b.empty()) return t;
        const ScriptAtom& a = E.scn_atoms[pi];
        const ScnOp* o = scn_op(a);
        t = o ? std::string(o->name) : strfmt("%02X", a.b[0]);
        if (a.b[0] == 0x5F && a.b.size() > 1) t = strfmt(T("Light %d", "Свет %d"), a.b[1]);
        if (a.b[0] == 0x28 && a.b.size() >= 44 && a.b[2] == 4) {
            const int id = le16(&a.b[4 + 24]);
            t = id == 0xFF ? std::string(T("Random item", "Случайный предмет")) : item_title(id);
        }
        if (a.b[0] == 0x28 && a.b.size() > 1) t = strfmt(T("Zone %d", "Зона %d"), a.b[1]) + " (" + t + ")";
        if (h != MH_EXTRA + SCN_MIDDLE && !side_h(h) && !pts.empty()) {
            const ScnPoint& p = pts[scn_pt_];
            const ScriptAtom& ha = host(pi, p);
            if (is_actor(ha, p)) t = actor_label(enemy_kind_name(ha.b[2])) + (ha.b.size() > 1 ? strfmt(T(" (slot %d)", " (слот %d)"), ha.b[1]) : std::string());
            else if (pts.size() > 1) t += std::string(": ") + p.name;
        }
        return std::string(h == MH_RING ? T("Turn ", "Поворот: ") : side_h(h) ? T("Resize ", "Размер: ") : T("Move ", "Сдвиг: ")) + t;
    };
    // the line the drag writes (a scene's point: the line that holds it) and its bytes at the drag's start
    const int tgt = pi < 0 ? -1 : on_quad ? (qa >= 0 ? pi : -1) : on_pt && !pts.empty() ? host_i(pi, pts[scn_pt_]) : -1;
    if (mo.phase == MP_BEGIN && tgt >= 0) {
        scn_back_at_ = tgt;
        scn_back_ = E.scn_atoms[tgt].b;
    }
    const bool back_ok = tgt >= 0 && tgt == scn_back_at_ && E.scn_atoms[tgt].b.size() == scn_back_.size();
    if ((mo.phase == MP_BEGIN || mo.phase == MP_LIVE) && mo.moved && back_ok) {
        ScriptAtom& a = E.scn_atoms[tgt];
        const Bytes before = a.b;
        if (on_quad) {   // the whole zone - by whole steps of the mouse's move; S37c: a side - straight out or in onto the step's
                         // grid, its corners along the neighbouring sides (zone_quad_drag, ui_doors.cpp)
            const int sd = side_h(mh) ? mh - MH_EXTRA - SCN_SIDE : -1;
            int dx = 0, dz = 0;
            zone_quad_drag(a.b, scn_back_, qa, sd, mo.d, dx, dz);
            tip_text = drag_move_text((float)dx, 0, (float)dz, -1);
        } else {
            const ScnPoint& p = pts[scn_pt_];
            if (mh == MH_RING) {
                if (p.turn_at >= 0) {
                    put16(&a.b[p.turn_at], (uint16_t)mo.turn);
                    tip_text = drag_turn_text(mo.turn, mo.turn0);
                }
            } else {
                auto c16 = [](float v) { return (uint16_t)(int16_t)std::clamp((int)lroundf(v), -32760, 32760); };
                put16(&a.b[p.at], c16(mo.at[0]));
                put16(&a.b[p.at + 2], c16(mo.at[1]));
                put16(&a.b[p.at + 4], c16(mo.at[2]));
                tip_text = drag_move_text(rd(a, p.at) - mo.at0[0], mo.at0[1] - rd(a, p.at + 2), rd(a, p.at + 4) - mo.at0[2], mo.axis);
            }
        }
        if (a.b != before) { scenario_refresh(*L); geometry(); }
    }
    if (mo.phase == MP_END && back_ok && E.scn_atoms[tgt].b != scn_back_) {
        E.hist_next = step_name(mh);
        scn_back_.clear();
        scn_back_at_ = -1;
        scenario_commit(*L);
        return took;   // the atoms were rebuilt
    }
    if (mo.phase == MP_CANCEL && back_ok && E.scn_atoms[tgt].b != scn_back_) {   // F5: the line as at the drag's start
        E.scn_atoms[tgt].b = scn_back_;
        scenario_refresh(*L);
        geometry();
    }
    if (mo.phase == MP_END || mo.phase == MP_CLICK || mo.phase == MP_CANCEL) {
        scn_back_.clear();
        scn_back_at_ = -1;
    }
    // turn of an actor standing at the point: Q / E (1/16) or Ctrl + wheel (1/64); 01.11.2026 (review): by the turn step of the
    // corner when it has one, the first turn onto its grid, the angle at the mouse; not with the Q / E of a flight. 02.11.2026
    // (S1.2): the tool's MP_TURN (F1: Q / E over the view or the panel, never with Ctrl; Ctrl + wheel over the view), one step a
    // press, named after the actor (F2)
    if (mo.phase == MP_TURN && pi >= 0 && !pts.empty() && pts[scn_pt_].turn_at >= 0) {
        const ScnPoint& p = pts[scn_pt_];
        ScriptAtom& a = host(pi, p);
        const int from = le16(&a.b[p.turn_at]) & 4095;
        put16(&a.b[p.turn_at], (uint16_t)mo.turn);
        turn_tip_ = drag_turn_text(mo.turn, from);
        turn_tip_t_ = ImGui::GetTime();
        E.hist_next = step_name(MH_RING);
        scenario_commit(*L);
        return true;
    }
    // 01.11.2026 (review): Delete removes the picked line, as the panel's Delete (and Delete in Enemies and Items); 02.11.2026
    // (S1.2, F1): with the mouse over the view (over the panel the panel's own) by the tool's gate - no Ctrl, no menu, not flying
    if (hovered && env.keys && pi >= 0 && !manip_.holds() && ImGui::IsKeyPressed(ImGuiKey_Delete, false) &&
        !scn_is_final_end(E.scn.regions[E.scn_ev], E.scn_atoms, E.scn_sel) && scn_remove(E.scn, E.scn_atoms, E.scn_ev, E.scn_sel)) {
        E.scn_sel.clear();
        scenario_commit(*L);
        return true;
    }
    // 02.11.2026 (S1.2, F1): End - the actor at the picked point onto the game's floor under it (the one nearest its height), as
    // End in Enemies; the other points keep their height
    if (env.keys && pi >= 0 && !manip_.holds() && !pts.empty() && pts[scn_pt_].turn_at >= 0 && ImGui::IsKeyPressed(ImGuiKey_End, false)) {
        ScriptAtom& a = host(pi, pts[scn_pt_]);
        const int at = pts[scn_pt_].at + 2;
        float fy;
        if (!floor_at(L->c.room, ox, oz, oy, fy)) E.msg = T("No floor of the game under it", "Под ним нет пола игры");
        else if ((int16_t)le16(&a.b[at]) != std::clamp((int)lroundf(fy), -32760, 32760)) {
            put16(&a.b[at], (uint16_t)(int16_t)std::clamp((int)lroundf(fy), -32760, 32760));
            E.hist_next = step_name(MH_BODY);
            scenario_commit(*L);
            return true;
        }
    }
    // 01.11.2026 (review): the command under the mouse lights up in the view and in the list, as in Enemies and Items; with the
    // mouse over the list - the marks of the line under it
    {
        std::string hk;
        int hp = 0;
        bool hpt = false;
        if (hovered && !manip_.holds() && !hot && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            const int h = mark_at(hp, hpt);
            int apt = 0;   // (S125) an actor of the run: its line lights up, the hand says a click takes it
            const int aln = h >= 0 && hpt && !other(h) ? -1 : owner(actor_line(actor_at()), apt);
            if (aln >= 0) {
                hk = akey(E.scn_atoms[aln]);
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            } else if (h >= 0) hk = akey(E.scn_atoms[h]);
        } else if (!hovered) {
            hk = scn_list_hov_;
            // 08.11.2026 (S22e): the Room tab's row of a door, a zone, a light, an effect, a sound or an event shot - its mark
            const int ra = room_list_k_ >= 3 && room_list_k_ <= 6 ? room_list_i_
                           : room_list_k_ == 7 && room_list_i_ >= kRoomShot ? room_list_i_ - kRoomShot : -1;
            if (hk.empty() && room_tab_f_ == sel_.f && ra >= 0 && ra < (int)E.scn_atoms.size()) hk = akey(E.scn_atoms[ra]);
        }
        scn_list_hov_.clear();   // the panel names it again each frame
        if (hk == E.scn_sel) hk.clear();   // the picked one is white
        scn_hov_key_ = hk;
        if (scn_hov_key_ != scn_hov_drawn_) scenario_refresh(*L);
    }
    // --add-menu (checks, --shot): the menu at the middle of the view, once the panel has named where it adds
    bool menu_req_pos = false;
    if (add_menu_req_ && !scn_into_name_[1].empty()) {
        add_menu_req_ = false;
        float o[3], d[3];
        add_floor_ = v3d_.ray((r1.x - r0.x) / 2, (r1.y - r0.y) / 2, o, d) && floor_hit(L->c.room, o, d, scn_click_);
        if (!add_floor_) { scn_click_[1] = 0; v3d_.ground((r1.x - r0.x) / 2, (r1.y - r0.y) / 2, 0, scn_click_[0], scn_click_[2]); }
        ImGui::OpenPopup("scnhere");
        scn_menu_line_ = add_menu_mark_ && !E.scn_sel.empty();   // --add-menu-mark: as a right click on the picked line's mark
        menu_req_pos = true;
    }
    // ---- 01.11.2026 (STUDIO_REVIEW_1101 4.1): the right button let go where it was pressed (not a pan, not a flight) - a new
    // zone, door, light, sound, effect, camera or an enemy's entrance at that point: the game's floor under the mouse, else
    // the height of the picked command. The panel adds it (scn_here_op_ / scn_here_scene_), as "+ Add" does. 02.11.2026 (S1.2,
    // F5): not the right press that cancelled a drag, nor while the left press is the tool's
    if (hovered && !manip_.holds() && !manip_.eats_rmb() && !fly_used_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right) &&
        io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Right] < 16) {
        // 08.11.2026 (S19, D5: a right click is "Add here" and the thing's own actions in every view): on a mark - its line picked
        // (as a left click picks it), the menu starts with its actions, as in Enemies and Items
        int bp = 0;
        bool bip = false;
        int b = mark_at(bp, bip);
        if (b < 0 || !bip || other(b)) {   // (S125) an actor of the run: the line that put it there
            int apt = 0;
            const int aln = owner(actor_line(actor_at()), apt);
            if (aln >= 0) {
                b = aln;
                bp = apt;
                bip = true;
            }
        }
        scn_menu_line_ = b >= 0;
        if (b >= 0) {
            if (other(b)) {   // (S125) another event's: its event (one the event shown starts - the playhead stays)
                if (scn_paged_ && stl_.mine.count(b)) stl_want_tick_ = scr_tick_;
                E.scn_ev = ev_of[b];
            }
            E.scn_sel = akey(E.scn_atoms[b]);
            scn_pt_key_ = E.scn_sel;
            scn_pt_ = bip ? bp : 0;
            scn_scroll_ = true;
            pi = b;
            geometry();
            scenario_refresh(*L);
        }
        float o[3], d[3], p[3], gx, gzz;
        const float y0 = pi < 0 ? 0 : qa >= 0 ? qy : !pts.empty() ? oy : 0;
        bool ok = v3d_.ray(mx, my, o, d) && floor_hit(L->c.room, o, d, p);
        add_floor_ = ok;   // the test from here wants the game's floor
        if (!ok && v3d_.ground(mx, my, y0, gx, gzz)) { p[0] = gx; p[1] = y0; p[2] = gzz; ok = true; }
        if (!ok && tex_hit_.ok && tex_hit_.f == L->c.file) {   // 11.11.2026 (S37m): the view looks up - the polygon under the button
            for (int k = 0; k < 3; k++) p[k] = tex_hit_.p[k];
            ok = true;
        }
        if (ok) {
            for (int k = 0; k < 3; k++) scn_click_[k] = p[k];
            ImGui::OpenPopup("scnhere");
        }
    }
    if (menu_req_pos) ImGui::SetNextWindowPos(ImVec2(r0.x + (r1.x - r0.x) / 2, r0.y + (r1.y - r0.y) / 2));
    if (ImGui::BeginPopup("scnhere")) {
        // 08.11.2026 (S19): a right click on a mark - its line's actions first (the panel does them, act_req_), then what to add
        if (scn_menu_line_ && !E.scn_sel.empty()) {
            const int si = find_key(E.scn_sel);
            const ScnOp* so = si >= 0 ? scn_op(E.scn_atoms[si]) : nullptr;
            ImGui::SeparatorText(so ? so->name : "Line");
            if (ImGui::MenuItem(T("Look at it", "Показать"), "F")) scn_look_req_ = true;
            if (ImGui::MenuItem(T("Cut", "Вырезать"), "Ctrl+X")) act_ask('U');
            if (ImGui::MenuItem(T("Copy", "Копировать"), "Ctrl+C")) act_ask('C');
            if (ImGui::MenuItem(T("Duplicate", "Дублировать"), "Ctrl+D")) act_ask('D');
            const bool last_end = scn_is_final_end(E.scn.regions[E.scn_ev], E.scn_atoms, E.scn_sel);
            if (ImGui::MenuItem(T("Delete", "Удалить"), "Del", false, !last_end)) act_ask('X');
            if (last_end && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", T("Cannot delete the event's last End", "Не удаляется: последний End события"));
            ImGui::SeparatorText(T("Add here", "Добавить сюда"));
        }
        // 01.11.2026 (review): where it goes - the first line, its menu changes it (it went after the picked line, silently)
        const int into = scn_rs_ev_ >= 0 ? scn_into_ : 1;
        if (ImGui::BeginMenu(strfmt("%s %s###into", T("Add to:", "Добавить в:"), scn_into_name_[into].c_str()).c_str())) {
            ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);   // the menu stays: the command is picked next
            if (ImGui::MenuItem(scn_into_name_[0].c_str(), nullptr, into == 0, scn_rs_ev_ >= 0)) scn_into_ = 0;
            if (ImGui::MenuItem(scn_into_name_[1].c_str(), nullptr, into == 1)) scn_into_ = 1;
            ImGui::PopItemFlag();
            ImGui::EndMenu();
        }
        ImGui::Separator();
        scn_add_items(*L, -1, scn_click_, add_floor_, true);   // 08.11.2026 (S22d): its categories and Enemy appears, as before
        room_add_menu(*L, 1, scn_click_, add_floor_);          // the other kinds here
        ImGui::Separator();
        here_menu(L->c.file, scn_click_, add_floor_);   // the game from here, the ME camera
        ImGui::EndPopup();
    }
    scn_tl_overlay(*L, img_x, img_y, r0, r1);   // 08.11.2026 (review item 26): the timeline's actors and camera at its playhead
    // ---- 01.11.2026 (review: "the Script view has no names over its marks"): as in Enemies and Items - the picked one and the
    // one under the mouse always, the others with Names where they cover no name (a dot where they would). An actor by its kind,
    // an item zone by its item, the rest by the command (and which point, when it has more); new ones green
    {
        const int sel_i = find_key(E.scn_sel), hov_i = scn_hov_key_.empty() ? -1 : find_key(scn_hov_key_);
        std::vector<int> order;
        if (sel_i >= 0) order.push_back(sel_i);
        if (hov_i >= 0 && hov_i != sel_i) order.push_back(hov_i);
        if (view_labels_)
            for (int i : cur_ids)   // (S125) the event shown's
                if (i != sel_i && i != hov_i) order.push_back(i);
        ImDrawList* nl = ImGui::GetWindowDrawList();
        nl->PushClipRect(r0, r1, true);
        struct Name { ImVec4 rc; ImVec2 p; std::string t; ImU32 c, bg; };
        std::vector<Name> names;
        std::vector<ImVec2> dots;
        auto put = [&](int i, const std::string& t, float x, float y, float z, float up, float lift = 0) {   // lift: px more
            float sx, sy, bx, by;
            if (!v3d_.project(x, y, z, bx, by) || img_x + bx < r0.x || img_x + bx > r1.x || img_y + by < r0.y || img_y + by > r1.y) return;
            if (!v3d_.project(x, y - up, z, sx, sy)) return;
            const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
            ImVec2 p(img_x + sx - ts.x / 2, img_y + sy - ts.y - lift);
            p.x = std::clamp(p.x, r0.x + 4, std::max(r0.x + 4, r1.x - 4 - ts.x));
            p.y = std::clamp(p.y, r0.y + 2, std::max(r0.y + 2, r1.y - 2 - ts.y));
            const ImVec4 rc(p.x - 3, p.y - 1, p.x + ts.x + 3, p.y + ts.y + 1);
            const bool mine = i == sel_i || i == hov_i;
            if (!mine)
                for (const Name& o : names)
                    if (rc.x < o.rc.z && o.rc.x < rc.z && rc.y < o.rc.w && o.rc.y < rc.w) { dots.push_back(ImVec2(img_x + sx, img_y + sy - 4)); return; }
            const ImU32 c = i == sel_i ? IM_COL32(255, 255, 255, 255) : i == hov_i ? IM_COL32(255, 220, 70, 255)
                          : E.scn_atoms[i].old < 0 ? IM_COL32(150, 235, 150, 255) : IM_COL32(215, 215, 215, 230);
            names.push_back({rc, p, t, c, IM_COL32(15, 16, 20, mine ? 220 : 150)});
        };
        for (int i : order) {
            const ScriptAtom& a = E.scn_atoms[i];
            if (a.kind != ScriptAtom::OP || a.b.empty() || hidden.count(i)) continue;
            const ScnOp* o = scn_op(a);
            const std::string what = o ? o->name : strfmt("%02X", a.b[0]);
            const int q = scn_quad_at(a);
            if (q >= 0) {
                float cx = 0, cz = 0;
                for (int k = 0; k < 4; k++) { cx += rd(a, q + k * 4) * 0.25f; cz += rd(a, q + k * 4 + 2) * 0.25f; }
                std::string t = what;
                if (a.b[0] == 0x28 && a.b.size() >= 44 && a.b[2] == 4) {
                    const int id = le16(&a.b[4 + 24]);
                    t = id == 0xFF ? std::string(T("Random item", "Случайный предмет")) : item_title(id);
                }
                put(i, t, cx, scn_quad_y(a), cz, 0, i == sel_i ? 12.0f : 0.0f);   // s1_fix (ux5): the picked one's over its middle square
            }
            const auto ps = points_of(i);
            for (const ScnPoint& p : ps) {
                const ScriptAtom& h = host(i, p);
                const bool actor = p.turn_at >= 0;
                const std::string t = actor && h.b.size() > 2 && (h.b[0] == 0x20 || h.b[0] == 0x59 || h.b[0] == 0x5B)
                                          ? actor_label(enemy_kind_name(h.b[2]))
                                          : ps.size() > 1 ? what + ": " + p.name : what;
                put(i, t, rd(h, p.at), rd(h, p.at + 2), rd(h, p.at + 4), actor ? 1900.0f : 700.0f);
            }
        }
        for (auto n = names.rbegin(); n != names.rend(); ++n) {
            nl->AddRectFilled(ImVec2(n->rc.x, n->rc.y), ImVec2(n->rc.z, n->rc.w), n->bg, 3.0f);
            nl->AddText(n->p, n->c, n->t.c_str());
        }
        for (const ImVec2& d : dots) {
            bool in = false;
            for (const Name& o : names) in = in || (d.x > o.rc.x - 3 && d.x < o.rc.z + 3 && d.y > o.rc.y - 3 && d.y < o.rc.w + 3);
            if (in) continue;
            nl->AddCircleFilled(d, 4.5f, IM_COL32(15, 16, 20, 200));
            nl->AddCircleFilled(d, 3.0f, IM_COL32(110, 230, 240, 255));
        }
        nl->PopClipRect();
    }
    // ---- the handles over the view: the zone's edges, then the tool (manip.h: the arrows, the square, the ring, the middle,
    // the sides and the other points, each over a dark outline - F6), the point's name when the line has more
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(r0, r1, true);
    const int act = manip_.busy() ? manip_.handle() : manip_.hot();
    if (q_ok) {   // yellow while its middle is lit or dragged; S37c: a side lit or dragged - that side yellow and wider
        const ImU32 ec = act == MH_EXTRA + SCN_MIDDLE ? IM_COL32(255, 220, 70, 255) : IM_COL32(255, 255, 255, 140);
        const int hs = act >= MH_EXTRA + SCN_SIDE && act < MH_EXTRA + SCN_SIDE + 4 ? act - MH_EXTRA - SCN_SIDE : -1;
        for (int pass = 0; pass < 2; pass++)
            for (int k = 0; k < 4; k++) {
                const float* a = qs[k];
                const float* b = qs[(k + 1) % 4];
                dl->AddLine(ImVec2(img_x + a[0], img_y + a[1]), ImVec2(img_x + b[0], img_y + b[1]),
                            pass ? (k == hs ? IM_COL32(255, 220, 70, 255) : ec) : IM_COL32(10, 11, 14, 200), (pass ? 2.0f : 4.0f) + (k == hs ? 1.5f : 0.0f));
            }
    }
    manip_.draw(dl, env, spec);
    const ManipGeo pg = manip_geo(v3d_, spec);
    if (pg.ok && pts.size() > 1)
        dl->AddText(ImVec2(img_x + pg.so[0] + 10, img_y + pg.so[1] + 8), IM_COL32(240, 240, 240, 230), pts[scn_pt_].name);
    dl->PopClipRect();
    if (tip_text.empty() && hovered && ImGui::GetTime() - turn_tip_t_ < 1.0) tip_text = turn_tip_;   // a turn by Q / E, the wheel
    if (!tip_text.empty()) ImGui::SetTooltip("%s", tip_text.c_str());   // 01.11.2026: the value of the drag at the cursor
    return took;
}

void App::input_probe() {
    map_drop_probe();   // 01.11.2026 (4.2.11): --map-drop (ui_doors.cpp)
    probe_feed();       // 02.11.2026 (4.2.15, 4.2.19): --multi-probe, --history-probe (ui_edit.cpp)
    units_probe_feed(); // 02.11.2026 (4.2.22): --units-probe (ui_pos.cpp)
    grp_probe_feed();   // 02.11.2026 (4.2 rest, b2b_wording): --group-drag-probe (ui_edit.cpp)
    txj_feed();         // 02.11.2026 (4.2 rest, b2b_wording): --text-jump-probe
    cams_keys_feed();   // 02.11.2026 (4.2 batch1 F8): --cam-keys (ui_cams.cpp)
    cams_walk_feed();   // 11.11.2026 (S37o): --cams-walk (ui_cams.cpp)
    coll_clip_feed();   // 02.11.2026 (4.2 batch1 F10): --coll-clip-probe (ui_coll.cpp)
    door_lock_feed();   // 02.11.2026 (4.2 batch1 F14): --door-lock (ui_doors.cpp)
    outline_probe_feed();   // 02.11.2026 (4.2 rest, F11): --outline-probe (ui_edit.cpp)
    names_hover_feed();     // 02.11.2026 (4.2 rest, F16): --hover-test (ui_doors.cpp)
    manip_probe_feed();     // 02.11.2026 (item 23, S1.0): --manip-probe (ui_probe_manip.cpp)
    crawl_feed();           // 08.11.2026 (S22f): --ui-crawl (ui_crawl.cpp)
    tour_feed();            // 16.11.2026 (S75): DCME_TOUR (ui_crawl.cpp)
    ccam_feed();            // 08.11.2026 (S22g): --ccam-probe (ui_camcoll.cpp)
    obj_feed();             // 11.11.2026 (S38c): --obj-probe (ui_rooms.cpp)
    mylight_feed();         // 14.12.2026 (S138): DCME_PROBE_MYLIGHT_CLICKS (ui_view.cpp)
    if (!scn_probe_) return;
    ImGuiIO& io = ImGui::GetIO();
    const int f = frame_no;
    if (f == 40) { scn_probe_t0_[0] = scn_probe_t_[0]; scn_probe_t0_[1] = scn_probe_t_[1]; }
    if (f < 40 || f > 60 || scn_probe_t0_[0] < 0) return;
    const float k = f <= 44 ? 0.0f : std::min(1.0f, (f - 44) / 12.0f);
    io.AddMousePosEvent(scn_probe_t0_[0] + scn_probe_d_[0] * k, scn_probe_t0_[1] + scn_probe_d_[1] * k);
    if (f == 42) io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (f == 58) io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
}

}  // namespace dc
