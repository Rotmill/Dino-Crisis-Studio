// Скрипт комнаты Dino Crisis: ВМ func_80055758, таблица обработчиков 0x8009E370 (до 128 опкодов). Длины — как в разборе
// 17.09.2026 (skipq/scrdis.py): таблица по опкоду, 0x5A = 4 + 8·n, 0x28 — по подкоду (+2) через таблицу EXE 0x80019310.
#include "script.h"

#include <cstring>

namespace dc {

static ExeImage g_exe;      // the image's program
static bool g_v11 = false;  // USA v1.1's

// 16.12.2026 (S157): the program's tables (doors, items, its texts, the flags, the placements) are read at USA v1.1's addresses - of
// another version's program (the Russian discs are v1.0's, the European ones another: r56\s157_all_discs\exe_same.txt) exe() gives
// nothing, its tables are not shown. 25.12.2026 (S191): exe_any() gives it (the map screen is found in it by the code)
bool load_exe(Disc& d) {
    g_exe = ExeImage();
    g_v11 = false;
    const DiscFile* f = d.exe_name.empty() ? nullptr : d.find(upper(d.exe_name));
    if (!f || f->size > (8u << 20)) return false;
    Bytes b;
    if (!d.read_file(*f, b) || b.size() < 0x800 || memcmp(b.data(), "PS-X EXE", 8) != 0) return false;
    const uint32_t whole = 0x800 + le32(&b[0x1C]);   // its header's size: the directory of a translated disc may list less (PT-BR: 4096)
    if (whole > b.size() && whole <= (2u << 20)) {
        DiscFile g = *f;
        g.size = whole;
        g.nsec = (whole + 2047u) / 2048u;
        Bytes c;
        if (d.read_file(g, c) && c.size() == whole) b = std::move(c);
    }
    g_exe.addr = le32(&b[0x18]);
    g_exe.data = std::move(b);
    g_v11 = d.v11;
    return g_v11;
}
const ExeImage& exe() {
    static const ExeImage none;
    return g_v11 ? g_exe : none;
}
const ExeImage& exe_any() { return g_exe; }

// 25.12.2026 (S191): the shape of an instruction: j, jal - the operation alone; the CPU's own and the GTE's - whole; the rest - without
// their 16-bit number. The game's code is the same on every disc, the addresses and the numbers in it move
static inline uint32_t code_mask(uint32_t w) {
    const uint32_t op = w >> 26;
    return op == 2 || op == 3 ? op << 26 : op == 0 || op == 0x12 ? w : w & 0xFFFF0000u;
}
static bool code_is(const uint8_t* p, size_t avail, const CodeShape& s) {
    if (avail < 4u * (size_t)s.n || code_mask(le32(p)) != s.head) return false;
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < s.n; i++) h = (h ^ code_mask(le32(p + 4 * i))) * 1099511628211ull;
    return h == s.hash;
}
uint32_t code_find(const ExeImage& x, const CodeShape& s) {
    if (!x.ok()) return 0;
    uint32_t at = 0;
    for (size_t o = 0x800; o + 4 <= x.data.size(); o += 4)
        if (code_is(&x.data[o], x.data.size() - o, s)) {
            if (at) return 0;
            at = x.addr + (uint32_t)(o - 0x800);
        }
    return at;
}

// the game's start code (USA v1.1: 8001A1C8, its entry; the same on every disc)
static const CodeShape kStart = {24, 0x3C020000u, 0x28C045633962CBDDull};
bool exe_plain(const ExeImage& x) {
    const uint32_t entry = x.ok() ? le32(&x.data[0x10]) : 0;
    return x.has(entry, 4u * (uint32_t)kStart.n) && code_is(x.ptr(entry), 4u * (size_t)kStart.n, kStart);
}

namespace {
// the console's processor over its memory: what an unpacker needs of it (no interrupts, no picture, no disc)
struct Mips {
    Bytes ram = Bytes(0x200000), pad = Bytes(0x400);
    uint32_t r[32] = {}, hi = 0, lo = 0;
    uint8_t* at(uint32_t a, uint32_t n) {   // none: not the memory
        const uint32_t p = a & 0x1FFFFFFFu;
        if (p < 0x800000u) return (p & 0x1FFFFFu) + n <= 0x200000u ? &ram[p & 0x1FFFFFu] : nullptr;
        return p >= 0x1F800000u && p + n <= 0x1F800400u ? &pad[p - 0x1F800000u] : nullptr;
    }
    // from pc on, up to the game's start code, a return, anything of the console's, or too long
    void run(uint32_t pc) {
        const uint32_t kBack = 0xBFC00000u, first = pc;
        uint32_t npc = pc + 4;
        r[31] = kBack;
        for (uint64_t step = 0; step < 100000000ull; step++) {
            if (pc == kBack) return;
            const uint32_t low = pc & 0x1FFFFFFFu;
            if (low == 0xA0 || low == 0xB0 || low == 0xC0) {   // the console's own functions (FlushCache): back at once
                pc = r[31];
                npc = pc + 4;
                continue;
            }
            const uint8_t* p = at(pc, 4);
            if (!p || (pc & 3)) return;
            const uint32_t w = le32(p), op = w >> 26, rs = w >> 21 & 31, rt = w >> 16 & 31, rd = w >> 11 & 31, sh = w >> 6 & 31;
            if (pc != first && (w & 0xFFFF0000u) == kStart.head && at(pc, 4u * (uint32_t)kStart.n) && code_is(p, 4u * (size_t)kStart.n, kStart)) return;
            const uint32_t s = r[rs], t = r[rt], im = w & 0xFFFFu, si = (uint32_t)(int32_t)(int16_t)im, br = pc + 4 + (si << 2);
            uint32_t next = npc + 4;
            pc = npc;
            switch (op) {
                case 0:
                    switch (w & 63) {
                        case 0: r[rd] = t << sh; break;
                        case 2: r[rd] = t >> sh; break;
                        case 3: r[rd] = (uint32_t)((int32_t)t >> sh); break;
                        case 4: r[rd] = t << (s & 31); break;
                        case 6: r[rd] = t >> (s & 31); break;
                        case 7: r[rd] = (uint32_t)((int32_t)t >> (s & 31)); break;
                        case 8: next = s; break;
                        case 9: r[rd] = npc + 4; next = s; break;
                        case 12: break;   // the interrupts off, on
                        case 16: r[rd] = hi; break;
                        case 17: hi = s; break;
                        case 18: r[rd] = lo; break;
                        case 19: lo = s; break;
                        case 24: { const int64_t m = (int64_t)(int32_t)s * (int32_t)t; lo = (uint32_t)m; hi = (uint32_t)((uint64_t)m >> 32); break; }
                        case 25: { const uint64_t m = (uint64_t)s * t; lo = (uint32_t)m; hi = (uint32_t)(m >> 32); break; }
                        case 26:
                            if (!t) { lo = (int32_t)s >= 0 ? 0xFFFFFFFFu : 1u; hi = s; }
                            else if (s == 0x80000000u && t == 0xFFFFFFFFu) { lo = s; hi = 0; }
                            else { lo = (uint32_t)((int32_t)s / (int32_t)t); hi = (uint32_t)((int32_t)s % (int32_t)t); }
                            break;
                        case 27: lo = t ? s / t : 0xFFFFFFFFu; hi = t ? s % t : s; break;
                        case 32: case 33: r[rd] = s + t; break;
                        case 34: case 35: r[rd] = s - t; break;
                        case 36: r[rd] = s & t; break;
                        case 37: r[rd] = s | t; break;
                        case 38: r[rd] = s ^ t; break;
                        case 39: r[rd] = ~(s | t); break;
                        case 42: r[rd] = (int32_t)s < (int32_t)t; break;
                        case 43: r[rd] = s < t; break;
                        default: return;
                    }
                    break;
                case 1:
                    if (rt & 16) r[31] = npc + 4;
                    if ((rt & 1) ? (int32_t)s >= 0 : (int32_t)s < 0) next = br;
                    break;
                case 3: r[31] = npc + 4;   // and as j
                case 2: next = (npc & 0xF0000000u) | (w & 0x03FFFFFFu) << 2; break;
                case 4: if (s == t) next = br; break;
                case 5: if (s != t) next = br; break;
                case 6: if ((int32_t)s <= 0) next = br; break;
                case 7: if ((int32_t)s > 0) next = br; break;
                case 8: case 9: r[rt] = s + si; break;
                case 10: r[rt] = (int32_t)s < (int32_t)si; break;
                case 11: r[rt] = s < si; break;
                case 12: r[rt] = s & im; break;
                case 13: r[rt] = s | im; break;
                case 14: r[rt] = s ^ im; break;
                case 15: r[rt] = im << 16; break;
                case 16: if (!(rs & 16) && rs < 4) r[rt] = 0; break;   // the system's registers
                case 32: case 33: case 34: case 35: case 36: case 37: case 38: {
                    const uint32_t a = s + si, n = op == 32 || op == 36 ? 1 : op == 33 || op == 37 ? 2 : 4;
                    const uint8_t* q = at(op == 34 || op == 38 ? a & ~3u : a, n);
                    if (!q || (op != 34 && op != 38 && (a & (n - 1)))) return;
                    const int k = (int)(a & 3) * 8;
                    if (op == 32) r[rt] = (uint32_t)(int32_t)(int8_t)q[0];
                    else if (op == 33) r[rt] = (uint32_t)(int32_t)s16(q);
                    else if (op == 34) r[rt] = (k == 24 ? 0 : t & (0x00FFFFFFu >> k)) | le32(q) << (24 - k);
                    else if (op == 35) r[rt] = le32(q);
                    else if (op == 36) r[rt] = q[0];
                    else if (op == 37) r[rt] = le16(q);
                    else r[rt] = (k ? t & (0xFFFFFFFFu << (32 - k)) : 0) | le32(q) >> k;
                    break;
                }
                case 40: case 41: case 42: case 43: case 46: {
                    const uint32_t a = s + si, n = op == 40 ? 1 : op == 41 ? 2 : 4;
                    if (a == 0xFFFE0130u) break;   // the cache's switch
                    uint8_t* q = at(op == 42 || op == 46 ? a & ~3u : a, n);
                    if (!q || (op != 42 && op != 46 && (a & (n - 1)))) return;
                    const int k = (int)(a & 3) * 8;
                    uint32_t v = t;
                    if (op == 42) v = (k == 24 ? 0 : le32(q) & (0xFFFFFF00u << k)) | t >> (24 - k);
                    if (op == 46) v = (k ? le32(q) & (0xFFFFFFFFu >> (32 - k)) : 0) | t << k;
                    for (uint32_t i = 0; i < n; i++) q[i] = (uint8_t)(v >> (8 * i));
                    break;
                }
                default: return;   // the GTE and the rest: no unpacker's
            }
            r[0] = 0;
            npc = next;
        }
    }
};
}  // namespace

bool exe_unpack(const ExeImage& packed, const CodeShape& s, ExeImage& x) {
    if (!packed.ok()) return false;
    const uint8_t* h = packed.data.data();
    const uint32_t entry = le32(h + 0x10), sp = le32(h + 0x30);
    for (int from = 0; from < 2; from++) {
        if (from && entry == packed.addr) break;
        Mips m;
        uint8_t* to = m.at(packed.addr, (uint32_t)(packed.data.size() - 0x800));
        if (!to) return false;
        memcpy(to, h + 0x800, packed.data.size() - 0x800);
        m.r[28] = le32(h + 0x14);
        m.r[29] = m.r[30] = sp ? sp + le32(h + 0x34) : 0x801FFF00u;
        m.run(from ? packed.addr : entry);
        x = ExeImage();
        x.addr = 0x80010000u;   // all the memory a program may be in
        x.data.assign(0x800, 0);
        x.data.insert(x.data.end(), m.ram.begin() + 0x10000, m.ram.end());
        if (code_find(x, s)) return true;
    }
    x = ExeImage();
    return false;
}

// длины 0x00..0x6F — сверены с прибавкой к PC в каждом обработчике (разбор 05.10, re/plc/oplen.py): все 120 комнат
// обходятся без неизвестных опкодов; 0x70 и выше в скриптах нет
static const uint8_t kOpSize[112] = {
    1,  4, 4, 4, 4,  4,  4,  4, 4, 8,  4, 4,  4, 4,  4,  4,  4, 4, 4, 4, 4,  8, 4,  4, 4, 1,  1, 1, 1, 1,  1,  1,
    24, 8, 4, 32, 8, 4,  4,  4, 32, 8, 8, 8,  4, 4,  20, 4,  4, 4, 4, 4, 4,  8, 8,  8, 4, 4,  12, 4, 8, 12, 4,  8,
    12, 4, 20, 8, 8, 8,  8,  4, 4, 4,  4, 12, 32, 8, 8,  8,  8, 8, 4, 12, 4, 12, 28, 8, 8, 20, 4, 44, 4, 4,  20, 12,
    4,  4, 8, 8, 4,  4,  4,  8, 8, 4,  8, 4,  4, 4,  4,  4};

int script_op_size(const uint8_t* pc, size_t avail) {
    if (!avail) return 0;
    int op = pc[0];
    if (op == 0x5A) return avail >= 4 ? 4 + 8 * pc[3] : 0;
    if (op == 0x28) {   // зона: длина по типу (байт +2), таблица 0x80019310
        if (avail < 3 || pc[2] >= 12) return 0;
        switch (pc[2]) {
        case 0: return 48;
        case 1: return 40;
        case 3: return 36;
        case 4: return 44;
        case 7: return 52;
        default: return 32;
        }
    }
    return op < 112 ? kOpSize[op] : 0;
}

std::vector<ScriptOp> script_listing(const Bytes& blk, uint32_t so, uint32_t a, uint32_t b) {
    std::vector<ScriptOp> out;
    uint32_t pc = a;
    while (pc < b && so + pc < blk.size()) {
        const uint8_t* p = &blk[so + pc];
        size_t avail = std::min<size_t>(b - pc, blk.size() - (so + pc));
        int sz = script_op_size(p, avail);
        ScriptOp o;
        o.off = pc;
        o.op = p[0];
        o.size = sz;
        auto hex = [&](int n) {
            std::string s;
            for (int i = 0; i < n && i < (int)avail; i++) s += strfmt("%02X ", p[i]);
            return s;
        };
        auto s16v = [&](int k) { return (int)(int16_t)(p[k] | (p[k + 1] << 8)); };
        switch (p[0]) {
        case 0x04: o.text = "RETURN"; break;
        case 0x10: o.text = "POP_RETURN"; break;   // g1: no end-of-task check (crash at the top level)
        case 0x0F: o.text = strfmt("CALL %d", s16v(2)); break;
        case 0x01: o.text = strfmt("FORK %d", s16v(2)); break;
        case 0x05: o.text = strfmt("RESTART %d", s16v(2)); break;
        case 0x0C: o.text = strfmt("JMP %04X", pc + s16v(2)); break;
        case 0x0E: o.text = strfmt("BRANCH %d %04X", (int8_t)p[1], pc + s16v(2)); break;
        case 0x26: o.text = strfmt("TESTFLAG %d/%d", p[1], p[2]); break;
        case 0x25: o.text = strfmt("SETFLAG %d/%d = %d", p[1], p[2], p[3]); break;
        case 0x2F: o.text = strfmt("DESTROY %d %d", p[1], p[2]); break;
        case 0x48: o.text = strfmt("SHOW %d %d = %d", p[1], p[2], p[3]); break;
        case 0x22: o.text = strfmt("SELECT %d %d", p[1], p[2]); break;   // категория +1, номер +2 (разбор 05.10)
        case 0x11: o.text = "HANG"; break;   // g1: never moves on, the game freezes
        case 0x20:
            if (avail >= 16) o.text = strfmt("ACTOR slot %d kind %d hp %d at %d %d %d turn %d", p[1], p[2], le16(p + 6), s16v(8), s16v(10), s16v(12), s16v(14));
            break;
        case 0x59: o.text = strfmt("ROSTER_ACTOR slot %d kind %d room %02X", p[1], p[2], avail > 16 ? p[16] : 0); break;
        case 0x5B: if (avail >= 12) o.text = strfmt("FOLLOWER slot %d kind %d at %d %d %d", p[1], p[2], s16v(4), s16v(6), s16v(8)); break;
        case 0x28: {
            static const char* zt[12] = {"door", "message", "set flag", "run", "item", "state", "action", "examine", "box", "empty", "event", "switch"};
            o.text = strfmt("ZONE %d %s", p[1], p[2] < 12 ? zt[p[2]] : "?");
            break;
        }
        case 0x36: o.text = strfmt("PLACE %d %d %d", s16v(2), s16v(4), s16v(6)); break;
        case 0x37: o.text = strfmt("TURN %d", s16v(2)); break;
        case 0x2D: o.text = strfmt("ZONE_ON %d = %d", p[1], p[3]); break;
        case 0x65: o.text = strfmt("ZONE_RUN %d", p[1]); break;
        case 0x64: o.text = strfmt("STEP_MATERIAL %d = %d", p[1], p[2]); break;
        case 0x63: o.text = "MUSIC " + hex(sz > 1 ? sz : 4).substr(3); break;
        case 0x21: o.text = strfmt("TEXT %06X", avail >= 8 ? le32(p + 4) : 0); break;
        case 0x02: o.text = strfmt("WAIT %d", p[2] | (p[3] << 8)); break;
        case 0x18: o.text = strfmt("WAITFLAG %d/%d", p[1], p[2]); break;
        case 0x23:
            if (avail >= 24)
                o.text = strfmt("CREATE %d  %06X  %d %d %d", p[1], le32(p + 8) & 0x1FFFFF, s16v(12), s16v(14), s16v(16));
            break;
        default: break;
        }
        if (o.text.empty()) o.text = strfmt("%02X  ", p[0]) + hex(sz > 0 ? std::min(sz, 24) : 4);
        out.push_back(o);
        if (sz <= 0) break;
        pc += sz;
    }
    return out;
}

}  // namespace dc
