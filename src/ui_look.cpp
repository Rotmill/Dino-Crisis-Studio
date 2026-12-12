// 08.11.2026 (S18, audit decisions D4 and D11): one look across the studio - colours by meaning (orange only for the main action, a
// pick, a switch that is on, the open tab and a ticked box; the rest grey; anything off - BeginDisabled, one look) and one look of
// a game's text (its lines, the font's signs, the game's codes as boxes that say what they do; a new line in a one-line row - a
// pilcrow, " / " read as the font's slash)
#include <imgui.h>

#include <algorithm>
#include <cstdlib>

#include "ui.h"

namespace dc {

namespace {
const ImVec4 kOrange(0.86f, 0.42f, 0.16f, 1.0f), kOrangeH(0.95f, 0.52f, 0.22f, 1.0f), kOrangeD(0.62f, 0.28f, 0.10f, 1.0f);
const ImVec4 kGrey(0.19f, 0.20f, 0.22f, 1.0f), kGreyH(0.26f, 0.27f, 0.30f, 1.0f);
}  // namespace

bool checkbox(const char* label, bool* v) {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.52f, 0.54f, 0.58f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_BorderShadow, ImVec4(0, 0, 0, 0));
    const bool r = ImGui::Checkbox(label, v);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
    return r;
}

// 08.11.2026 (S22f): the header of a section orange again, as up to S17 (grey with an orange bar was less noticeable)
bool section_header(const char* label, int flags) { return ImGui::CollapsingHeader(label, flags); }

bool primary_button(const char* label, bool can) {
    if (!can) {
        ImGui::BeginDisabled();
        ImGui::Button(label);
        ImGui::EndDisabled();
        return false;
    }
    ImGui::PushStyleColor(ImGuiCol_Button, kOrangeD);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kOrange);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kOrangeH);
    const bool r = ImGui::Button(label);
    ImGui::PopStyleColor(3);
    return r;
}

void push_on_color() { ImGui::PushStyleColor(ImGuiCol_Button, kOrangeH); }   // (S22f) the buttons are orange again: a switch on brighter

void push_grey_header() { ImGui::PushStyleColor(ImGuiCol_Header, kGrey); }

// ---------------------------------------------------------------- a game's text
namespace {
struct TxPiece {
    int kind;          // 0 words, 1 a new line, 2 a code of the game, 3 a glyph of the font with no sign
    std::string s;     // the words, or the box's word
    std::string tip;   // what the code does
};

// what a code does - read from the game's 1977 texts: {0800} ends a question, {0802} a line of choices, {0100} and {9000} stand
// between pages, {10xx} come with round counts (3C 60, 5A 90, 78 120) - a pause; the voiced lines of the English disc are spaces
// and a pause; {2000}-{2002} open the program's texts - not known yet
void code_info(const std::string& code, TxPiece& p) {
    if (code.size() > 3 && code[1] == '#') {
        p.kind = 3;
        p.s = code.substr(1, code.size() - 2);
        p.tip = code + ": a glyph of the game's font";
        return;
    }
    const unsigned v = (unsigned)strtoul(code.c_str() + 1, nullptr, 16);
    if (v == 0x0800) { p.s = "Yes / No"; p.tip = code + ": the player answers Yes or No"; }
    else if (v == 0x0802) { p.s = "Choice"; p.tip = code + ": the player picks one of the words of the last line"; }
    else if (v == 0x0100) { p.s = "Button"; p.tip = code + ": the box waits for a button"; }
    else if (v == 0x9000) { p.s = "New page"; p.tip = code + ": the box is cleared, the text goes on at its top"; }
    else if ((v & 0xFF00) == 0x1000) {
        p.s = strfmt("Pause %u", v & 0xFF);
        p.tip = strfmt("%s: a pause of %u ticks before what follows (a voiced line is spaces and a pause)", code.c_str(), v & 0xFF);
    } else {
        p.s = code.substr(1, code.size() - 2);
        p.tip = code + ": a code of the game's message box; keep it as it is";
    }
}

std::vector<TxPiece> tx_pieces(const std::string& s) {
    std::vector<TxPiece> out;
    std::string w;
    auto flush = [&] {
        if (!w.empty()) out.push_back({0, w, std::string()});
        w.clear();
    };
    for (size_t i = 0; i < s.size(); i++) {
        const char ch = s[i];
        if (ch == '\r') continue;
        if (ch == '\n') {
            flush();
            out.push_back({1, std::string(), std::string()});
            continue;
        }
        const size_t e = ch == '{' ? s.find('}', i) : std::string::npos;
        if (e != std::string::npos && e - i <= 7) {
            const std::string code = s.substr(i, e + 1 - i), sign = font_signs(code);
            i = e;
            if (sign != code) {   // a sign of the font (font_signs, room.cpp)
                w += sign;
                continue;
            }
            flush();
            TxPiece p{2, std::string(), std::string()};
            code_info(code, p);
            out.push_back(p);
            continue;
        }
        w += ch;
    }
    flush();
    return out;
}
}  // namespace

std::string move_hint(bool height, bool turn, const char* more, const char* right) {
    std::string s = "Drag: move.";
    if (height) s += " Shift: height.";
    if (turn) s += " Q/E: turn.";
    if (more && *more) s += std::string(" ") + more + ".";
    if (right && *right) s += std::string(" Right click: ") + right + ".";
    return s;
}

bool text_codes_only(const std::string& s) {
    bool code = false;
    for (size_t i = 0; i < s.size(); i++) {
        const char ch = s[i];
        if (ch == ' ' || ch == '\n' || ch == '\r') continue;
        if (ch != '{' || i + 1 >= s.size() || s[i + 1] == '#') return false;
        const size_t e = s.find('}', i);
        if (e == std::string::npos || e - i > 7) return false;
        code = true;
        i = e;
    }
    return code;
}

std::string text_codes_of(const std::string& s) {
    std::string out;
    for (size_t i = 0; (i = s.find('{', i)) != std::string::npos; i++) {
        const size_t e = s.find('}', i);
        if (e == std::string::npos) break;
        if (e - i > 7) continue;
        const std::string code = s.substr(i, e + 1 - i);
        if (font_signs(code) == code && out.find(code) == std::string::npos) out += code;
    }
    return out;
}

float text_rich(const std::string& s, unsigned col, bool one_line) {
    const std::vector<TxPiece> ps = tx_pieces(s);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float lh = ImGui::GetTextLineHeight(), pad = 4;
    const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled), box = ImGui::GetColorU32(ImVec4(0.24f, 0.25f, 0.28f, 1)),
                edge = ImGui::GetColorU32(ImVec4(0.42f, 0.44f, 0.48f, 1)), word = ImGui::GetColorU32(ImVec4(0.80f, 0.82f, 0.86f, 1));
    const bool hov = ImGui::IsWindowHovered();
    static const char* kNl = " \xC2\xB6 ";   // a pilcrow: a new line in a one-line row
    float x = p0.x, y = p0.y, w = 0;
    const std::string* tip = nullptr;
    for (const TxPiece& p : ps) {
        if (p.kind == 1) {
            if (one_line) {
                dl->AddText(ImVec2(x, y), dim, kNl);
                x += ImGui::CalcTextSize(kNl).x;
            } else {
                w = std::max(w, x - p0.x);
                x = p0.x;
                y += lh;
            }
            continue;
        }
        if (p.kind == 0) {
            dl->AddText(ImVec2(x, y), col, p.s.c_str());
            x += ImGui::CalcTextSize(p.s.c_str()).x;
            continue;
        }
        const float bw = ImGui::CalcTextSize(p.s.c_str()).x + pad * 2;
        const ImVec2 a(x + 1, y), b(x + 1 + bw, y + lh);
        dl->AddRectFilled(a, b, box, 3.0f);
        dl->AddRect(a, b, edge, 3.0f);
        dl->AddText(ImVec2(a.x + pad, y), word, p.s.c_str());
        if (hov && ImGui::IsMouseHoveringRect(a, b)) tip = &p.tip;
        x = b.x + 2;
    }
    w = std::max(w, x - p0.x);
    ImGui::Dummy(ImVec2(std::max(w, 1.0f), y + lh - p0.y));
    if (tip) ImGui::SetTooltip("%s", tip->c_str());
    return y + lh - p0.y;
}

}  // namespace dc
