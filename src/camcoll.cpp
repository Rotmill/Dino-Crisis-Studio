// camcoll.cpp - the camera collision of a room (camcoll.h; 08.11.2026, S22f)
#include "camcoll.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace dc {

namespace {

bool hexd(char c, uint32_t& v) {
    const char lc = (char)(c | 32);
    if (c >= '0' && c <= '9') v = v * 16u + (uint32_t)(c - '0');
    else if (lc >= 'a' && lc <= 'f') v = v * 16u + (uint32_t)(lc - 'a' + 10);
    else return false;
    return true;
}

// a group at q (just after "__" and any more '_'): its value and the digits taken, as the game takes them (camtag_parse)
bool tag_at(const char* q, uint32_t& v, int& n) {
    v = 0;
    n = 0;
    while (n < 7 && hexd(q[n], v)) n++;
    const char after = q[n];
    return n == 6 && v >= 0x100000u && v <= 0x1FFFFFu && (after == 0 || after == '_' || after == ' ' || after == 9 || after == 10 || after == 13);
}

std::string num(float f) {
    if (!std::isfinite(f)) return "0";
    const double r = std::round((double)f);
    if (std::fabs((double)f - r) < 0.0005) {
        char b[32];
        snprintf(b, sizeof b, "%.0f", r == 0 ? 0.0 : r);
        return b;
    }
    char b[48];
    snprintf(b, sizeof b, "%.3f", (double)f);
    std::string s = b;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

// the nearest t > 0 where o + t d meets the triangle a b c (-1: none), both sides
double ray_tri3(const float o[3], const float d[3], const float* a, const float* b, const float* c) {
    const double e1[3] = {(double)b[0] - a[0], (double)b[1] - a[1], (double)b[2] - a[2]};
    const double e2[3] = {(double)c[0] - a[0], (double)c[1] - a[1], (double)c[2] - a[2]};
    const double p[3] = {d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0]};
    const double det = e1[0] * p[0] + e1[1] * p[1] + e1[2] * p[2];
    if (std::fabs(det) < 1e-9) return -1;
    const double inv = 1.0 / det;
    const double s[3] = {(double)o[0] - a[0], (double)o[1] - a[1], (double)o[2] - a[2]};
    const double u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * inv;
    if (u < 0 || u > 1) return -1;
    const double q[3] = {s[1] * e1[2] - s[2] * e1[1], s[2] * e1[0] - s[0] * e1[2], s[0] * e1[1] - s[1] * e1[0]};
    const double w = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) * inv;
    if (w < 0 || u + w > 1) return -1;
    const double t = (e2[0] * q[0] + e2[1] * q[1] + e2[2] * q[2]) * inv;
    return t > 1e-6 ? t : -1;
}

}  // namespace

void cc_read(const std::string& text, CamMesh& m, std::string* note) {
    m = CamMesh();
    int cur = -1, few = 0;
    std::map<std::string, int> by_name;
    size_t at = 0;
    while (at < text.size()) {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        if (line.size() > 1023) line.resize(1023);   // the game's fgets takes 1023 at a time
        if (line.size() < 2) continue;
        if (line[0] == 'g' && (line[1] == ' ' || line[1] == '\t')) {
            std::string n = line.substr(2);
            while (!n.empty() && (n.back() == '\r' || n.back() == ' ' || n.back() == '\t')) n.pop_back();
            size_t b = 0;
            while (b < n.size() && (n[b] == ' ' || n[b] == '\t')) b++;
            n = n.substr(b);
            auto it = by_name.find(n);
            if (it != by_name.end()) cur = it->second;
            else {
                cur = (int)m.parts.size();
                m.parts.push_back(n);
                by_name[n] = cur;
            }
        } else if (line[0] == 'v' && line[1] == ' ') {
            float a, b, c;
            if (sscanf(line.c_str() + 2, "%f %f %f", &a, &b, &c) == 3 && m.nverts() < 200000) {
                m.v.push_back(a);
                m.v.push_back(b);
                m.v.push_back(c);
            }
        } else if (line[0] == 'f' && line[1] == ' ') {
            std::vector<int> idx;
            const char* p = line.c_str() + 2;
            const int nv = m.nverts();
            while (*p && idx.size() < 64) {
                while (*p == ' ' || *p == '\t') p++;
                if (*p < '0' && *p != '-') break;
                int v = atoi(p);
                if (v < 0) v = nv + 1 + v;
                if (v >= 1 && v <= nv) idx.push_back(v - 1);
                while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') p++;
            }
            if (idx.size() < 3) {
                few++;
                continue;
            }
            if (cur < 0) {
                cur = (int)m.parts.size();
                m.parts.push_back(std::string());
                by_name[std::string()] = cur;
            }
            m.fs.push_back((int)m.fv.size());
            m.fv.insert(m.fv.end(), idx.begin(), idx.end());
            m.fp.push_back(cur);
        }
    }
    if (!note) return;
    note->clear();
    const int t = cc_tris(m);
    if (t > kCamTris) *note += "the game takes the first " + std::to_string(kCamTris) + " of its " + std::to_string(t) + " triangles";
    int tagged = 0;
    for (const std::string& n : m.parts) tagged += cc_tags(n).empty() ? 0 : 1;
    if (tagged > kCamTagParts)
        *note += std::string(note->empty() ? "" : "; ") + std::to_string(tagged) + " parts with groups (the game: " + std::to_string(kCamTagParts) + ")";
    if (few) *note += std::string(note->empty() ? "" : "; ") + std::to_string(few) + " faces of fewer than 3 corners (nothing in the game)";
}

std::string cc_write(const CamMesh& m, const std::string& room) {
    std::string s = "# Camera collision of " + room + ", made in DC ME Studio. v: x y z, the game's millimetres, Y down (up is minus); "
                    "g: a part (__ and 6 hex digits: on while the game shows that group of the room); f: a face\n";
    std::vector<int> used(m.parts.size(), 0);
    for (int p : m.fp)
        if (p >= 0 && p < (int)used.size()) used[p]++;
    s.reserve(s.size() + m.v.size() * 12 + m.fv.size() * 6);
    for (int i = 0; i < m.nverts(); i++) s += "v " + num(m.v[i * 3]) + " " + num(m.v[i * 3 + 1]) + " " + num(m.v[i * 3 + 2]) + "\n";
    std::vector<int> order;
    for (int p = 0; p < (int)m.parts.size(); p++)
        if (m.parts[p].empty()) order.push_back(p);   // the faces before any g: first, with no g
    for (int p = 0; p < (int)m.parts.size(); p++)
        if (!m.parts[p].empty()) order.push_back(p);
    bool named = false;
    for (int p : order) {
        if (!used[p]) continue;
        if (!m.parts[p].empty()) {
            s += "g " + m.parts[p] + "\n";
            named = true;
        } else if (named) s += "g default\n";
        for (int f = 0; f < m.nfaces(); f++) {
            if (m.fp[f] != p) continue;
            s += "f";
            const int* c = m.corn(f);
            for (int k = 0; k < m.ncorn(f); k++) s += " " + std::to_string(c[k] + 1);
            s += "\n";
        }
    }
    return s;
}

int cc_tris(const CamMesh& m) {
    int t = 0;
    for (int f = 0; f < m.nfaces(); f++) t += std::max(0, std::min(64, m.ncorn(f)) - 2);
    return t;
}

std::vector<uint32_t> cc_tags(const std::string& name) {
    std::vector<uint32_t> g;
    const char* p = name.c_str();
    while (*p && g.size() < 8) {
        const char* q = strstr(p, "__");
        if (!q) break;
        q += 2;
        while (*q == '_') q++;
        uint32_t v = 0;
        int n = 0;
        if (tag_at(q, v, n) && std::find(g.begin(), g.end(), v) == g.end()) g.push_back(v);
        p = q;
    }
    return g;
}

std::string cc_base(const std::string& name) {
    size_t at = 0;
    while ((at = name.find("__", at)) != std::string::npos) {
        size_t q = at + 2;
        while (q < name.size() && name[q] == '_') q++;
        uint32_t v = 0;
        int n = 0;
        if (tag_at(name.c_str() + q, v, n)) {
            std::string b = name.substr(0, at);
            while (!b.empty() && (b.back() == '_' || b.back() == ' ')) b.pop_back();
            return b;
        }
        at += 2;
    }
    return name;
}

std::string cc_named(const std::string& base, const std::vector<uint32_t>& tags) {
    std::string s = base;
    while (!s.empty() && (s.back() == '_' || s.back() == ' ')) s.pop_back();
    if (s.empty()) s = "part";
    for (size_t i = 0; i < tags.size() && i < 8; i++) {
        char b[16];
        snprintf(b, sizeof b, "__%06X", (unsigned)(tags[i] & 0x1FFFFFu));
        s += b;
    }
    return s;
}

std::string cc_title(const CamMesh& m, int part) {
    if (part < 0 || part >= (int)m.parts.size()) return std::string();
    const std::string b = cc_base(m.parts[part]);
    return b.empty() ? "Part " + std::to_string(part + 1) : b;
}

int cc_add_part(CamMesh& m, const std::string& name) {
    const std::vector<uint32_t> tags = cc_tags(name);
    const std::string base = cc_base(name).empty() ? std::string("part") : cc_base(name);
    std::string n = cc_named(base, tags);
    auto taken = [&](const std::string& s) { return std::find(m.parts.begin(), m.parts.end(), s) != m.parts.end(); };
    for (int k = 2; taken(n); k++) n = cc_named(base + " " + std::to_string(k), tags);
    m.parts.push_back(n);
    return (int)m.parts.size() - 1;
}

int cc_add_vert(CamMesh& m, float x, float y, float z) {
    m.v.push_back(x);
    m.v.push_back(y);
    m.v.push_back(z);
    return m.nverts() - 1;
}

int cc_add_face(CamMesh& m, int part, const std::vector<int>& corners) {
    m.fs.push_back((int)m.fv.size());
    m.fv.insert(m.fv.end(), corners.begin(), corners.end());
    m.fp.push_back(part);
    return m.nfaces() - 1;
}

std::vector<int> cc_add_box(CamMesh& m, int part, const float mn[3], const float mx[3]) {
    const int b = m.nverts();
    for (int k = 0; k < 8; k++) {
        const bool hx = k == 1 || k == 2 || k == 5 || k == 6, hz = k == 2 || k == 3 || k == 6 || k == 7, hy = k >= 4;
        cc_add_vert(m, hx ? mx[0] : mn[0], hy ? mx[1] : mn[1], hz ? mx[2] : mn[2]);
    }
    static const int q[6][4] = {{0, 1, 2, 3}, {4, 7, 6, 5}, {0, 4, 5, 1}, {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}};
    std::vector<int> out;
    for (const auto& f : q) out.push_back(cc_add_face(m, part, {b + f[0], b + f[1], b + f[2], b + f[3]}));
    return out;
}

int cc_add_wall(CamMesh& m, int part, const float at[3], float w, float h, float yaw) {
    const float ux = std::cos(yaw) * w * 0.5f, uz = std::sin(yaw) * w * 0.5f;
    const int a = cc_add_vert(m, at[0] - ux, at[1], at[2] - uz);
    const int b = cc_add_vert(m, at[0] + ux, at[1], at[2] + uz);
    const int c = cc_add_vert(m, at[0] + ux, at[1] - h, at[2] + uz);
    const int d = cc_add_vert(m, at[0] - ux, at[1] - h, at[2] - uz);
    return cc_add_face(m, part, {a, b, c, d});
}

void cc_compact(CamMesh& m) {
    std::vector<int> vmap(m.nverts(), -1), pmap(m.parts.size(), -1);
    for (int c : m.fv)
        if (c >= 0 && c < (int)vmap.size()) vmap[c] = 0;
    for (int p : m.fp)
        if (p >= 0 && p < (int)pmap.size()) pmap[p] = 0;
    std::vector<float> v;
    for (int i = 0; i < (int)vmap.size(); i++)
        if (vmap[i] == 0) {
            vmap[i] = (int)(v.size() / 3);
            v.insert(v.end(), m.v.begin() + (size_t)i * 3, m.v.begin() + (size_t)i * 3 + 3);
        }
    std::vector<std::string> parts;
    for (int p = 0; p < (int)pmap.size(); p++)
        if (pmap[p] == 0) {
            pmap[p] = (int)parts.size();
            parts.push_back(m.parts[p]);
        }
    for (int& c : m.fv) c = c >= 0 && c < (int)vmap.size() ? vmap[c] : 0;
    for (int& p : m.fp) p = p >= 0 && p < (int)pmap.size() ? pmap[p] : 0;
    m.v.swap(v);
    m.parts.swap(parts);
}

void cc_del_faces(CamMesh& m, const std::vector<int>& faces) {
    std::vector<char> del(m.nfaces(), 0);
    for (int f : faces)
        if (f >= 0 && f < m.nfaces()) del[f] = 1;
    CamMesh o;
    o.v = m.v;
    o.parts = m.parts;
    for (int f = 0; f < m.nfaces(); f++) {
        if (del[f]) continue;
        o.fs.push_back((int)o.fv.size());
        o.fv.insert(o.fv.end(), m.corn(f), m.corn(f) + m.ncorn(f));
        o.fp.push_back(m.fp[f]);
    }
    m = std::move(o);
    cc_compact(m);
}

std::vector<int> cc_dup_faces(CamMesh& m, const std::vector<int>& faces, const float d[3], int into) {
    std::vector<int> out;
    if (faces.empty()) return out;
    if (into < 0) {
        const int p0 = m.fp[faces[0]];
        const std::string n = p0 >= 0 && p0 < (int)m.parts.size() ? m.parts[p0] : std::string();
        into = cc_add_part(m, cc_named(cc_base(n).empty() ? std::string("part") : cc_base(n) + " copy", cc_tags(n)));
    }
    std::map<int, int> vm;
    for (int v : cc_face_verts(m, faces)) {
        const float* p = m.vert(v);
        const float x = p[0] + d[0], y = p[1] + d[1], z = p[2] + d[2];
        vm[v] = cc_add_vert(m, x, y, z);
    }
    for (int f : faces) {
        std::vector<int> c(m.corn(f), m.corn(f) + m.ncorn(f));
        for (int& k : c) k = vm[k];
        out.push_back(cc_add_face(m, into, c));
    }
    return out;
}

std::vector<int> cc_part_faces(const CamMesh& m, int part) {
    std::vector<int> out;
    for (int f = 0; f < m.nfaces(); f++)
        if (m.fp[f] == part) out.push_back(f);
    return out;
}

std::vector<int> cc_face_verts(const CamMesh& m, const std::vector<int>& faces) {
    std::vector<int> out;
    std::vector<char> seen(m.nverts(), 0);
    for (int f : faces) {
        if (f < 0 || f >= m.nfaces()) continue;
        for (int k = 0; k < m.ncorn(f); k++) {
            const int v = m.corn(f)[k];
            if (v >= 0 && v < (int)seen.size() && !seen[v]) {
                seen[v] = 1;
                out.push_back(v);
            }
        }
    }
    return out;
}

std::vector<int> cc_piece(const CamMesh& m, int f0, float tol) {
    if (f0 < 0 || f0 >= m.nfaces()) return {};
    const int part = m.fp[(size_t)f0], nf = m.nfaces(), nv = m.nverts();
    std::vector<int> up((size_t)nf);
    for (int f = 0; f < nf; f++) up[(size_t)f] = f;
    auto root = [&](int a) {
        while (up[(size_t)a] != a) {
            up[(size_t)a] = up[(size_t)up[(size_t)a]];
            a = up[(size_t)a];
        }
        return a;
    };
    auto join = [&](int a, int b) {
        a = root(a);
        b = root(b);
        if (a != b) up[(size_t)std::max(a, b)] = std::min(a, b);
    };
    // the faces sharing a vertex
    std::vector<int> user((size_t)nv, -1);
    for (int f = 0; f < nf; f++) {
        if (m.fp[(size_t)f] != part) continue;
        for (int k = 0; k < m.ncorn(f); k++) {
            const int v = m.corn(f)[k];
            if (v < 0 || v >= nv) continue;
            if (user[(size_t)v] < 0) user[(size_t)v] = f;
            else join(user[(size_t)v], f);
        }
    }
    // the open sides: one face of the part has the side (its two vertices, either way), no other
    std::map<std::pair<int, int>, std::pair<int, int>> side;   // its vertices - how many faces have it, the last
    for (int f = 0; f < nf; f++) {
        if (m.fp[(size_t)f] != part) continue;
        const int n = m.ncorn(f);
        for (int k = 0; k < n; k++) {
            const int a = m.corn(f)[k], b = m.corn(f)[(k + 1) % n];
            if (a == b || a < 0 || b < 0 || a >= nv || b >= nv) continue;
            auto& s = side[{std::min(a, b), std::max(a, b)}];
            s.first++;
            s.second = f;
        }
    }
    std::vector<std::array<int, 3>> open;   // its vertices, its face
    std::vector<int> ends;
    for (const auto& s : side)
        if (s.second.first == 1) {
            open.push_back({s.first.first, s.first.second, s.second.second});
            ends.push_back(s.first.first);
            ends.push_back(s.first.second);
        }
    if (!open.empty()) {
        // the open sides' ends at one place (within tol, as cc_weld finds them): one number, the first's
        std::sort(ends.begin(), ends.end());
        ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
        std::sort(ends.begin(), ends.end(), [&](int a, int b) { return m.vert(a)[0] < m.vert(b)[0] || (m.vert(a)[0] == m.vert(b)[0] && a < b); });
        std::map<int, int> at;
        const float t2 = tol * tol;
        for (size_t i = 0; i < ends.size(); i++) {
            if (at.count(ends[i])) continue;
            at[ends[i]] = ends[i];
            const float* p = m.vert(ends[i]);
            for (size_t j = i + 1; j < ends.size() && m.vert(ends[j])[0] - p[0] <= tol; j++) {
                if (at.count(ends[j])) continue;
                const float* q = m.vert(ends[j]);
                const float dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
                if (dx * dx + dy * dy + dz * dz <= t2) at[ends[j]] = ends[i];
            }
        }
        std::map<std::pair<int, int>, std::vector<int>> place;   // an open side's place - the faces with an open side there
        for (const auto& o : open) {
            const int a = at[o[0]], b = at[o[1]];
            if (a != b) place[{std::min(a, b), std::max(a, b)}].push_back(o[2]);
        }
        for (const auto& p : place)
            if (p.second.size() == 2) join(p.second[0], p.second[1]);
    }
    std::vector<int> out;
    const int r = root(f0);
    for (int f = 0; f < nf; f++)
        if (m.fp[(size_t)f] == part && root(f) == r) out.push_back(f);
    return out;
}

bool cc_bounds(const CamMesh& m, const std::vector<int>& verts, float mn[3], float mx[3]) {
    bool any = false;
    for (int v : verts) {
        if (v < 0 || v >= m.nverts()) continue;
        const float* p = m.vert(v);
        for (int k = 0; k < 3; k++) {
            mn[k] = any ? std::min(mn[k], p[k]) : p[k];
            mx[k] = any ? std::max(mx[k], p[k]) : p[k];
        }
        any = true;
    }
    return any;
}

void cc_move(CamMesh& m, const std::vector<int>& verts, const float d[3]) {
    for (int v : verts) {
        if (v < 0 || v >= m.nverts()) continue;
        for (int k = 0; k < 3; k++) m.v[(size_t)v * 3 + k] += d[k];
    }
}

std::vector<std::pair<double, int>> cc_ray(const CamMesh& m, const float o[3], const float d[3]) {
    std::vector<std::pair<double, int>> out;
    for (int f = 0; f < m.nfaces(); f++) {
        const int* c = m.corn(f);
        const int n = std::min(64, m.ncorn(f));
        double best = -1;
        for (int k = 1; k + 1 < n; k++) {
            const double t = ray_tri3(o, d, m.vert(c[0]), m.vert(c[k]), m.vert(c[k + 1]));
            if (t > 0 && (best < 0 || t < best)) best = t;
        }
        if (best > 0) out.push_back({best, f});
    }
    std::stable_sort(out.begin(), out.end(), [](const std::pair<double, int>& a, const std::pair<double, int>& b) { return a.first < b.first; });
    return out;
}

// ---------------------------------------------------------------- 21.11.2026 (S89): the edges
std::vector<int> cc_edge_faces(const CamMesh& m, int part, const float a[3], const float b[3], float tol) {
    std::vector<int> out;
    const float t2 = tol * tol;
    auto at = [&](int v, const float* p) {
        if (v < 0 || v >= m.nverts()) return false;
        const float* q = m.vert(v);
        const float dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
        return dx * dx + dy * dy + dz * dz <= t2;
    };
    for (int f = 0; f < m.nfaces(); f++) {
        if (part >= 0 && m.fp[f] != part) continue;
        const int n = m.ncorn(f);
        const int* c = m.corn(f);
        for (int k = 0; k < n; k++) {
            const int u = c[k], w = c[(k + 1) % n];
            if (u != w && ((at(u, a) && at(w, b)) || (at(u, b) && at(w, a)))) {
                out.push_back(f);
                break;
            }
        }
    }
    return out;
}

void cc_weld(CamMesh& m, const std::vector<int>& faces, float tol) {
    std::vector<int> vs = cc_face_verts(m, faces);
    std::sort(vs.begin(), vs.end(), [&](int a, int b) { return m.vert(a)[0] < m.vert(b)[0] || (m.vert(a)[0] == m.vert(b)[0] && a < b); });
    const float t2 = tol * tol;
    std::map<int, int> to;   // a vertex - the one it becomes
    for (size_t i = 0; i < vs.size(); i++) {
        if (to.count(vs[i])) continue;
        const float* p = m.vert(vs[i]);
        for (size_t j = i + 1; j < vs.size() && m.vert(vs[j])[0] - p[0] <= tol; j++) {
            if (to.count(vs[j])) continue;
            const float* q = m.vert(vs[j]);
            const float dx = q[0] - p[0], dy = q[1] - p[1], dz = q[2] - p[2];
            if (dx * dx + dy * dy + dz * dz <= t2) to[vs[j]] = vs[i];
        }
    }
    if (to.empty()) return;
    for (int f : faces) {
        if (f < 0 || f >= m.nfaces()) continue;
        for (int k = 0; k < m.ncorn(f); k++) {
            int& c = m.fv[(size_t)m.fs[f] + k];
            auto it = to.find(c);
            if (it != to.end()) c = it->second;
        }
    }
}

std::vector<int> cc_tidy(CamMesh& m, const std::vector<int>& faces) {
    std::vector<char> mine(m.nfaces(), 0);
    for (int f : faces)
        if (f >= 0 && f < m.nfaces()) mine[f] = 1;
    auto same = [&](int a, int b) {
        if (a == b) return true;
        const float* p = m.vert(a);
        const float* q = m.vert(b);
        return std::fabs(p[0] - q[0]) <= 0.01f && std::fabs(p[1] - q[1]) <= 0.01f && std::fabs(p[2] - q[2]) <= 0.01f;
    };
    auto area2 = [&](int a, int b, int c) {   // twice the triangle's area
        const float* p = m.vert(a);
        const float* q = m.vert(b);
        const float* r = m.vert(c);
        const double ux = q[0] - p[0], uy = q[1] - p[1], uz = q[2] - p[2], wx = r[0] - p[0], wy = r[1] - p[1], wz = r[2] - p[2];
        const double nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
        return std::sqrt(nx * nx + ny * ny + nz * nz);
    };
    CamMesh o;
    o.v = m.v;
    o.parts = m.parts;
    std::vector<int> out;
    auto add = [&](int part, const std::vector<int>& c, bool tidy) {
        o.fs.push_back((int)o.fv.size());
        o.fv.insert(o.fv.end(), c.begin(), c.end());
        o.fp.push_back(part);
        if (tidy) out.push_back(o.nfaces() - 1);
    };
    auto tri = [&](int part, int a, int b, int c) {
        if (area2(a, b, c) >= 2.0) add(part, {a, b, c}, true);
    };
    // (S89) a loop of corners, none twice: whole when flat and convex (the game fans a face from its corner 0: over a notch it would
    // lid it), else in triangles - a bent quad on its fold that bulges out (by its winding), the rest ear by ear in its plane
    auto put = [&](int part, const std::vector<int>& q) {
        const size_t nq = q.size();
        if (nq < 3) return;
        std::vector<double> P(nq * 3);   // from corner 0, in double (far from the room's middle too)
        const float* q0 = m.vert(q[0]);
        for (size_t i = 0; i < nq; i++)
            for (int k = 0; k < 3; k++) P[i * 3 + k] = (double)m.vert(q[i])[k] - (double)q0[k];
        double n[3] = {0, 0, 0}, cen[3] = {0, 0, 0};   // Newell's normal (twice the area along it), the middle
        for (size_t i = 0; i < nq; i++) {
            const double* a = &P[i * 3];
            const double* b = &P[((i + 1) % nq) * 3];
            n[0] += (a[1] - b[1]) * (a[2] + b[2]);
            n[1] += (a[2] - b[2]) * (a[0] + b[0]);
            n[2] += (a[0] - b[0]) * (a[1] + b[1]);
            for (int k = 0; k < 3; k++) cen[k] += a[k];
        }
        const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (len < 2.0) return;   // under 1 mm2
        double off = 0;
        for (size_t i = 0; i < nq; i++) {
            double s = 0;
            for (int k = 0; k < 3; k++) s += n[k] / len * (P[i * 3 + k] - cen[k] / (double)nq);
            off = std::max(off, std::fabs(s));
        }
        int ax = 0;   // in its plane: the axis it faces most, the other two turning as it does
        for (int k = 1; k < 3; k++)
            if (std::fabs(n[k]) > std::fabs(n[ax])) ax = k;
        const int u = (ax + 1) % 3, w = (ax + 2) % 3;
        const double sg = n[ax] > 0 ? 1.0 : -1.0;
        auto turn = [&](size_t a, size_t b, size_t c) {   // twice the area of a, b, c as the face turns (> 0: as it does)
            const double* A = &P[a * 3];
            const double* B = &P[b * 3];
            const double* C = &P[c * 3];
            return sg * ((B[u] - A[u]) * (C[w] - A[w]) - (B[w] - A[w]) * (C[u] - A[u]));
        };
        const double notch = std::max(2.0, 1e-3 * len);   // a notch under a thousandth of the face: none
        bool convex = true;
        for (size_t i = 0; i < nq && convex; i++) convex = turn((i + nq - 1) % nq, i, (i + 1) % nq) >= -notch;
        if (nq == 3 || (off <= 1.0 && convex)) {
            add(part, q, true);
            return;
        }
        if (nq == 4 && convex) {   // bent: corner 3 inside the plane of 0, 1, 2 - the fold 0-2 bulges out, else 1-3
            const double* b = &P[3];
            const double* c = &P[6];
            const double* d = &P[9];
            const double cr[3] = {b[1] * c[2] - b[2] * c[1], b[2] * c[0] - b[0] * c[2], b[0] * c[1] - b[1] * c[0]};
            if (cr[0] * d[0] + cr[1] * d[1] + cr[2] * d[2] <= 0) {
                tri(part, q[0], q[1], q[2]);
                tri(part, q[0], q[2], q[3]);
            } else {
                tri(part, q[1], q[2], q[3]);
                tri(part, q[1], q[3], q[0]);
            }
            return;
        }
        std::vector<size_t> r(nq);   // ear by ear: a corner that turns as the face does, no other corner in its triangle
        for (size_t i = 0; i < nq; i++) r[i] = i;
        while (r.size() > 3) {
            bool cut = false;
            for (size_t i = 0; i < r.size() && !cut; i++) {
                const size_t a = r[(i + r.size() - 1) % r.size()], b = r[i], c = r[(i + 1) % r.size()];
                if (turn(a, b, c) <= 0) continue;
                bool in = false;
                for (size_t j : r)
                    if (j != a && j != b && j != c && turn(a, b, j) >= 0 && turn(b, c, j) >= 0 && turn(c, a, j) >= 0) in = true;
                if (in) continue;
                tri(part, q[a], q[b], q[c]);
                r.erase(r.begin() + (std::ptrdiff_t)i);
                cut = true;
            }
            if (!cut) break;   // none (it crosses itself): the rest fanned
        }
        for (size_t i = 1; i + 1 < r.size(); i++) tri(part, q[r[0]], q[r[i]], q[r[i + 1]]);
    };
    for (int f = 0; f < m.nfaces(); f++) {
        const std::vector<int> c(m.corn(f), m.corn(f) + m.ncorn(f));
        bool bad = false;
        for (int v : c) bad = bad || v < 0 || v >= m.nverts();
        if (!mine[f] || bad) {
            add(m.fp[f], c, false);
            continue;
        }
        std::vector<int> q;
        for (int v : c)
            if (q.empty() || !same(q.back(), v)) q.push_back(v);
        while (q.size() > 1 && same(q.front(), q.back())) q.pop_back();
        // (S89) a corner twice (a weld of two not next to each other): a loop of its own each side of it
        std::vector<std::vector<int>> todo(1, q);
        while (!todo.empty()) {
            std::vector<int> L = std::move(todo.back());
            todo.pop_back();
            size_t ti = 0, tj = 0;
            for (size_t i = 0; i < L.size() && !tj; i++)
                for (size_t j = i + 1; j < L.size() && !tj; j++)
                    if (same(L[i], L[j])) {
                        ti = i;
                        tj = j;
                    }
            if (!tj) {
                put(m.fp[f], L);
                continue;
            }
            todo.emplace_back(L.begin() + (std::ptrdiff_t)ti, L.begin() + (std::ptrdiff_t)tj);
            std::vector<int> b(L.begin() + (std::ptrdiff_t)tj, L.end());
            b.insert(b.end(), L.begin(), L.begin() + (std::ptrdiff_t)ti);
            todo.push_back(std::move(b));
        }
    }
    m = std::move(o);
    cc_compact(m);
    return out;
}

std::vector<std::string> cc_names(const std::string& manifest, const std::string& room) {
    std::string names[256];   // as the game reads them: the last line of a number wins
    size_t at = 0;
    while (at < manifest.size()) {
        size_t e = manifest.find('\n', at);
        if (e == std::string::npos) e = manifest.size();
        const std::string line = manifest.substr(at, e - at);
        at = e + 1;
        int idx = -1;
        char st[32] = {0};
        if (sscanf(line.c_str(), "room_%d.dcroom %31s", &idx, st) == 2 && idx >= 0 && idx < 256) names[idx] = st;
    }
    auto up = [](std::string s) {
        for (char& ch : s) ch = (char)toupper((unsigned char)ch);
        return s;
    };
    const std::string want = up(room);
    for (int i = 0; i < 256; i++) {
        if (names[i].empty() || up(names[i]) != want) continue;
        char b[32];
        snprintf(b, sizeof b, "room_%03d.obj", i);
        return {b, names[i] + "_C.obj", names[i] + ".obj"};
    }
    return {};
}

bool cc_pack_files(const std::wstring& exe, const std::vector<std::string>& prefixes, std::map<std::string, std::string>& out,
                   std::string* err) {
    out.clear();
    auto fail = [&](const char* s) {
        out.clear();
        if (err) *err = s;
        return false;
    };
#ifdef _WIN32
    HMODULE h = LoadLibraryExW(exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!h) return fail("the game's exe does not open");
    HRSRC rs = FindResourceW(h, L"DCME_DATA", MAKEINTRESOURCEW(10));   // 10 = RT_RCDATA
    HGLOBAL hg = rs ? LoadResource(h, rs) : nullptr;
    const unsigned char* p = hg ? (const unsigned char*)LockResource(hg) : nullptr;
    const uint32_t n = rs ? (uint32_t)SizeofResource(h, rs) : 0;
    auto rd16 = [&](uint32_t o) { return (uint32_t)p[o] | ((uint32_t)p[o + 1] << 8); };
    auto rd32 = [&](uint32_t o) { return rd16(o) | (rd16(o + 2) << 16); };
    bool ok = p && n >= 12 && memcmp(p, "DCMEPAK1", 8) == 0;
    const uint32_t count = ok ? rd32(8) : 0;
    ok = ok && count > 0 && count <= 65536;
    uint32_t at = 12;
    for (uint32_t i = 0; ok && i < count; i++) {
        if (at + 2 > n) { ok = false; break; }
        const uint32_t nl = rd16(at);
        if (at + 2 + nl + 1 + 8 > n || p[at + 2 + nl] != 0) { ok = false; break; }
        const uint32_t off = rd32(at + 2 + nl + 1), sz = rd32(at + 2 + nl + 5);
        if (off > n || sz > n - off || off + sz >= n || p[off + sz] != 0) { ok = false; break; }
        std::string name((const char*)p + at + 2, nl);   // as dc_pak_norm makes a name (the pack's are so already)
        std::string key;
        size_t s0 = 0;
        while (s0 + 1 < name.size() && name[s0] == '.' && (name[s0 + 1] == '/' || name[s0 + 1] == '\\')) s0 += 2;
        for (size_t k = s0; k < name.size(); k++) {
            char c = name[k] == '\\' ? '/' : name[k];
            if (c == '/' && (key.empty() || key.back() == '/')) continue;
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            key += c;
        }
        for (const std::string& pre : prefixes)
            if (key.compare(0, pre.size(), pre) == 0) {
                out[key].assign((const char*)p + off, sz);
                break;
            }
        at += 2 + nl + 1 + 8;
    }
    const bool had = p != nullptr && n >= 8 && memcmp(p, "DCMEPAK1", 8) == 0;
    FreeLibrary(h);
    if (!ok) return fail(had ? "the game's pack is damaged" : "no pack in the game's exe");
    return true;
#else
    (void)exe;
    (void)prefixes;
    return fail("no pack outside Windows");
#endif
}

// ---------------------------------------------------------------- 21.11.2026 (S82): the shapes (ca_make)
namespace {

constexpr double kCaPi = 3.14159265358979323846;
constexpr double kCaVox = 50;           // the voxel (mm); a big room's larger: at most kCaMaxVox of them
constexpr double kCaMaxVox = 8.0e6;
constexpr double kCaGap = 100;          // the room's parts this close make one thing
constexpr double kCaMinNew = 4.0e6;     // a thing or a box under 4 litres (mm^3) is left out
constexpr double kCaUp = 50;            // a box at a wall takes in what reaches at most this much farther from the wall than its seed
constexpr double kCaDown = 200;         //   and at most this much nearer to it
constexpr double kCaGood = 0.7;         // the share of a box's new row (and of the box) reaching as far as its seed (or covered)
constexpr double kCaReach = 300;        // a free thing this close to the floor stands on it, this close to the ceiling hangs from it
constexpr double kCaFill = 0.6;         // a free thing filling less of its shape from above goes into the walls' boxes
constexpr double kCaThin = 100;         // a script's piece: its shape at least this much each way
constexpr double kCaTau = 100;          // the room's open space: farther than this from anything (the camera has room there)
constexpr double kCaJoin = 2.0e6;       // two boxes at the walls become one when that takes in at most this much of it (mm^3)

enum : uint8_t { kCaSurf = 1, kCaFree = 2, kCaOpen = 4, kCaIn = 8, kCaDil = 16, kCaSeen = 32, kCaWall = 64, kCaKept = 128 };

int ca_rnd(double x) { return (int)std::nearbyint(x); }   // a half to the even one, as the prototype's

struct CaGrid {
    int n[3] = {0, 0, 0};
    double S = kCaVox, lo[3] = {0, 0, 0};
    std::vector<uint8_t> b;
    size_t at(int i, int j, int k) const { return ((size_t)i * (size_t)n[1] + (size_t)j) * (size_t)n[2] + (size_t)k; }
    int vox(int ax, double c) const { return (int)std::floor((c - lo[ax]) / S); }
    void ijk(size_t c, int& i, int& j, int& k) const {
        k = (int)(c % (size_t)n[2]);
        j = (int)(c / (size_t)n[2] % (size_t)n[1]);
        i = (int)(c / ((size_t)n[1] * (size_t)n[2]));
    }
};

// the voxels 6-connected to `from` that hold the bits `need`, each to f once (kCaSeen marks them)
template <class F>
void ca_fill(CaGrid& g, size_t from, uint8_t need, F&& f) {
    const size_t sj = (size_t)g.n[2], si = (size_t)g.n[1] * sj;
    std::vector<uint32_t> st;
    st.push_back((uint32_t)from);
    g.b[from] |= kCaSeen;
    while (!st.empty()) {
        const size_t c = st.back();
        st.pop_back();
        f(c);
        int i, j, k;
        g.ijk(c, i, j, k);
        auto go = [&](bool in, size_t q) {
            if (in && (g.b[q] & need) == need && !(g.b[q] & kCaSeen)) {
                g.b[q] |= kCaSeen;
                st.push_back((uint32_t)q);
            }
        };
        go(i > 0, c - si);
        go(i + 1 < g.n[0], c + si);
        go(j > 0, c - sj);
        go(j + 1 < g.n[1], c + sj);
        go(k > 0, c - 1);
        go(k + 1 < g.n[2], c + 1);
    }
}

typedef std::pair<double, double> CaP;   // x z

// the convex hull, no point on its edges
std::vector<CaP> ca_hull(std::vector<CaP> p) {
    std::sort(p.begin(), p.end());
    p.erase(std::unique(p.begin(), p.end()), p.end());
    if (p.size() < 3) return p;
    auto cr = [](const CaP& o, const CaP& a, const CaP& b) {
        return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
    };
    std::vector<CaP> L, U;
    for (const CaP& q : p) {
        while (L.size() >= 2 && cr(L[L.size() - 2], L.back(), q) <= 0) L.pop_back();
        L.push_back(q);
    }
    for (size_t i = p.size(); i-- > 0;) {
        while (U.size() >= 2 && cr(U[U.size() - 2], U.back(), p[i]) <= 0) U.pop_back();
        U.push_back(p[i]);
    }
    L.pop_back();
    U.pop_back();
    L.insert(L.end(), U.begin(), U.end());
    return L;
}

// a footprint from above: the smallest rectangle round the hull (square to the axes when within 3 degrees of them); at each corner
// the biggest cut leaving out at most K of the points (each one a cell of half side h); kind 2 when the cuts take more than 5% of
// the rectangle (a cut under 0.5% of it stays off); area - what the shape covers
struct CaFoot {
    double ux = 1, uz = 0, a0 = 0, a1 = 0, b0 = 0, b1 = 0, ar = 0, area = 0;
    double cut[4][2] = {};
    int kind = 1;
};

bool ca_foot(const std::vector<CaP>& hh, const std::vector<CaP>& pts, double h, int K, CaFoot& f) {
    if (hh.size() < 3 || pts.empty()) return false;
    auto extent = [&](double ux, double uz) {
        f.ux = ux;
        f.uz = uz;
        f.a0 = f.b0 = 1e30;
        f.a1 = f.b1 = -1e30;
        for (const CaP& r : hh) {
            const double a = r.first * ux + r.second * uz, b = -r.first * uz + r.second * ux;
            f.a0 = std::min(f.a0, a);
            f.a1 = std::max(f.a1, a);
            f.b0 = std::min(f.b0, b);
            f.b1 = std::max(f.b1, b);
        }
        f.ar = (f.a1 - f.a0) * (f.b1 - f.b0);
    };
    double best = -1, bux = 1, buz = 0;
    for (size_t i = 0; i < hh.size(); i++) {
        const CaP& p = hh[i];
        const CaP& q = hh[(i + 1) % hh.size()];
        const double dx = q.first - p.first, dz = q.second - p.second, L = std::sqrt(dx * dx + dz * dz);
        if (L < 1e-9) continue;
        extent(dx / L, dz / L);
        if (best < 0 || f.ar < best - 1e-6) {
            best = f.ar;
            bux = f.ux;
            buz = f.uz;
        }
    }
    if (best < 0) return false;
    double an = std::fmod(std::atan2(buz, bux) * 180 / kCaPi, 90.0);
    if (an < 0) an += 90;
    if (std::min(an, 90 - an) < 3) {
        bux = 1;
        buz = 0;
    }
    extent(bux, buz);
    std::vector<double> pa(pts.size()), pb(pts.size()), pr(pts.size());
    for (size_t i = 0; i < pts.size(); i++) {
        pa[i] = pts[i].first * f.ux + pts[i].second * f.uz;
        pb[i] = -pts[i].first * f.uz + pts[i].second * f.ux;
    }
    const double qa[4] = {f.a0, f.a1, f.a1, f.a0}, qb[4] = {f.b0, f.b0, f.b1, f.b1}, sa[4] = {1, -1, -1, 1}, sb[4] = {1, 1, -1, -1};
    double got[4][3] = {};
    double sum = 0;
    for (int c = 0; c < 4; c++) {
        for (int deg = 15; deg < 80; deg += 5) {
            const double t = deg * kCaPi / 180, ct = std::cos(t), st = std::sin(t);
            for (size_t i = 0; i < pts.size(); i++)
                pr[i] = (pa[i] - qa[c]) * sa[c] * ct + (pb[i] - qb[c]) * sb[c] * st - h * (std::fabs(ct) + std::fabs(st));
            double s;
            if ((int)pr.size() > K) {
                std::nth_element(pr.begin(), pr.begin() + K, pr.end());
                s = pr[(size_t)K];
            } else s = *std::min_element(pr.begin(), pr.end());
            if (s <= 0) continue;
            const double la = std::min(s / ct, (f.a1 - f.a0) / 2), lb = std::min(s / st, (f.b1 - f.b0) / 2);
            if (la * lb / 2 > got[c][0]) {
                got[c][0] = la * lb / 2;
                got[c][1] = la;
                got[c][2] = lb;
            }
        }
        sum += got[c][0];
    }
    f.kind = sum > 0.05 * f.ar ? 2 : 1;
    f.area = f.ar;
    for (int c = 0; c < 4; c++) {
        const bool keep = f.kind == 2 && got[c][0] > 0.005 * f.ar;
        f.cut[c][0] = keep ? got[c][1] : 0;
        f.cut[c][1] = keep ? got[c][2] : 0;
        f.area -= f.cut[c][0] * f.cut[c][1] / 2;
    }
    return true;
}

// the room's own flat faces on an axis: their place (rounded to 1 mm) -> their area, in the order first met
struct CaPlanes {
    std::map<double, size_t> at;
    std::vector<std::pair<double, double>> v;
    void add(double c, double a) {
        if (c == 0) c = 0;   // no -0
        auto it = at.find(c);
        if (it == at.end()) {
            at[c] = v.size();
            v.push_back({c, a});
        } else v[it->second].second += a;
    }
};

struct CaVb {
    int b[6];   // voxels: x0 x1 y0 y1 z0 z1 (the ends out)
};
struct CaMb {
    double b[6];   // millimetres: x0 x1 y0 y1 z0 z1
};

}  // namespace

bool ca_make(const std::vector<float>& tris, std::vector<CaShape>& out, CaReport* rep, std::string* err) {
    out.clear();
    auto fail = [&](const char* why) {
        if (err) *err = why;
        return false;
    };
    const size_t nt = tris.size() / 9;
    if (nt == 0) return fail("the room has no faces");
    // the room's turn: its upright faces' normals, their angle modulo 90 degrees (by area)
    std::vector<double> ang(nt, -1), area(nt, 0);
    double hist[90] = {};
    for (size_t t = 0; t < nt; t++) {
        const float* p = &tris[t * 9];
        const double ax = p[3] - p[0], ay = p[4] - p[1], az = p[5] - p[2], bx = p[6] - p[0], by = p[7] - p[1], bz = p[8] - p[2];
        const double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx, len = std::sqrt(nx * nx + ny * ny + nz * nz);
        area[t] = len / 2;
        if (len < 1e-9 || std::fabs(ny) >= 0.3 * len) continue;
        double a = std::fmod(std::atan2(nz, nx) * 180 / kCaPi, 90.0);
        if (a < 0) a += 90;
        if (a >= 90) a = 0;
        ang[t] = a;
        hist[(int)a % 90] += area[t];
    }
    int pk = 0;
    double hb = -1;
    for (int i = 0; i < 90; i++) {
        const double v = hist[i] + hist[(i + 89) % 90] + hist[(i + 1) % 90];
        if (v > hb) {
            hb = v;
            pk = i;
        }
    }
    double sw = 0, sd = 0;
    for (size_t t = 0; t < nt; t++) {
        if (ang[t] < 0) continue;
        double d = std::fmod(ang[t] - pk + 45, 90.0);
        if (d < 0) d += 90;
        d -= 45;
        if (std::fabs(d) <= 2) {
            sw += area[t];
            sd += d * area[t];
        }
    }
    double yd = pk + (sw > 0 ? sd / sw : 0);
    if (yd > 45) yd -= 90;
    if (std::fabs(yd) < 0.5) yd = 0;
    const double yaw = yd * kCaPi / 180, cy = std::cos(yaw), sy = std::sin(yaw);
    // the room square to its walls: x' along (cos, sin), z' along (-sin, cos)
    std::vector<double> P(nt * 9);
    double mn[3] = {1e30, 1e30, 1e30}, mx[3] = {-1e30, -1e30, -1e30};
    for (size_t i = 0; i < nt * 3; i++) {
        const float* p = &tris[i * 3];
        double* q = &P[i * 3];
        q[0] = cy * p[0] + sy * p[2];
        q[1] = p[1];
        q[2] = -sy * p[0] + cy * p[2];
        for (int k = 0; k < 3; k++) {
            mn[k] = std::min(mn[k], q[k]);
            mx[k] = std::max(mx[k], q[k]);
        }
    }
    CaGrid g;
    double S = kCaVox;
    for (;;) {
        double cnt = 1;
        for (int k = 0; k < 3; k++) cnt *= std::ceil((mx[k] - mn[k] + 4 * S) / S);
        if (cnt <= kCaMaxVox) break;
        S = std::ceil(S * 1.1 / 10) * 10;
    }
    g.S = S;
    for (int k = 0; k < 3; k++) {
        g.lo[k] = mn[k] - 2 * S;
        g.n[k] = (int)std::ceil((mx[k] + 2 * S - g.lo[k]) / S);
    }
    g.b.assign((size_t)g.n[0] * (size_t)g.n[1] * (size_t)g.n[2], 0);
    const size_t N = g.b.size(), sj = (size_t)g.n[2], si = (size_t)g.n[1] * sj;
    // the faces into the voxels; the flat levels (floor, ceiling); each axis's flat planes
    std::map<double, double> lev;
    CaPlanes pl[3];
    for (size_t t = 0; t < nt; t++) {
        const double* a = &P[t * 9];
        const double* b = a + 3;
        const double* c = a + 6;
        auto dist = [](const double* p, const double* q) {
            return std::sqrt((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]));
        };
        const double e = std::max(std::max(dist(b, a), dist(c, a)), dist(c, b));
        const int n = std::max(2, (int)std::ceil(e / (S * 0.45)) + 1);
        for (int i = 0; i < n; i++)
            for (int j = 0; i + j <= n - 1; j++) {
                const double u = (double)i / (n - 1), v = (double)j / (n - 1);
                int q[3];
                for (int k = 0; k < 3; k++)
                    q[k] = std::clamp((int)std::floor((a[k] + u * (b[k] - a[k]) + v * (c[k] - a[k]) - g.lo[k]) / S), 0, g.n[k] - 1);
                g.b[g.at(q[0], q[1], q[2])] |= kCaSurf;
            }
        const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        const double nn[3] = {uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
        const double len = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
        if (len < 1e-9) continue;
        if (std::fabs(nn[1]) > 0.95 * len) lev[std::nearbyint(a[1] / 10) * 10 + 0.0] += len / 2;
        for (int k = 0; k < 3; k++)
            if (std::fabs(nn[k]) > 0.95 * len) pl[k].add(std::nearbyint((a[k] + b[k] + c[k]) / 3), len / 2);
    }
    if (lev.empty()) return fail("the room has no floor");
    double amax = 0;
    for (const auto& kv : lev) amax = std::max(amax, kv.second);
    double yf = -1e30, yc = 1e30;
    for (const auto& kv : lev)
        if (kv.second > 0.2 * amax) {
            yf = std::max(yf, kv.first);
            yc = std::min(yc, kv.first);
        }
    const int jf = g.vox(1, yf), jc = g.vox(1, yc);
    if (jf - jc < 8) return fail("the room's floor and ceiling are too close");
    // the room's own biggest plane in [c + l S, c + h S] (a voxel's edge is within one voxel of the face it stands for)
    auto snap = [&](int ax, double c, double l, double h) {
        double best = c, ba = 0;
        for (const auto& q : pl[ax].v)
            if (c + l * S - 0.5 <= q.first && q.first <= c + h * S + 0.5 && q.second > ba) {
                best = q.first;
                ba = q.second;
            }
        return best;
    };
    // the space to walk in: what is reached from the biggest empty area 1.2 m over the floor, between floor and ceiling
    for (int i = 2; i < g.n[0] - 2; i++)
        for (int j = jc + 1; j < jf; j++)
            for (int k = 2; k < g.n[2] - 2; k++) {
                uint8_t& c = g.b[g.at(i, j, k)];
                if (!(c & kCaSurf)) c |= kCaOpen;
            }
    const int yk = std::clamp(g.vox(1, yf - 1200), jc + 1, jf - 1);
    size_t best = (size_t)-1;
    long long bn = 0;
    for (int i = 0; i < g.n[0]; i++)
        for (int k = 0; k < g.n[2]; k++) {
            const size_t s0 = g.at(i, yk, k);
            if (!(g.b[s0] & kCaOpen) || (g.b[s0] & kCaSeen)) continue;
            long long cnt = 0;
            ca_fill(g, s0, kCaOpen, [&](size_t c) {
                if ((int)(c / sj % (size_t)g.n[1]) == yk) cnt++;
            });
            if (cnt > bn) {
                bn = cnt;
                best = s0;
            }
        }
    if (best == (size_t)-1) return fail("the room has no space to walk in");
    for (uint8_t& c : g.b) c &= (uint8_t)~kCaSeen;
    ca_fill(g, best, kCaOpen, [&](size_t c) { g.b[c] |= kCaFree; });
    for (uint8_t& c : g.b) c &= (uint8_t)~(kCaSeen | kCaOpen);
    auto solid = [&](int i, int j, int k) { return !(g.b[g.at(i, j, k)] & kCaFree); };
    // the shell: each side's commonest depth where that space begins (coming in from outside)
    auto side = [&](int ax, int sg) {
        const int ua = ax == 0 ? 2 : 0, n = g.n[ax];
        std::map<int, std::pair<long long, long long>> v;   // the depth -> its columns, the first one's order
        long long order = 0;
        for (int u = 0; u < g.n[ua]; u++)
            for (int j = jc + 1; j < jf; j++)
                for (int s = 0; s < n; s++) {
                    const int t = sg < 0 ? s : n - 1 - s;
                    if (!(g.b[ax == 0 ? g.at(t, j, u) : g.at(u, j, t)] & kCaFree)) continue;
                    auto it = v.find(s);
                    if (it == v.end()) v[s] = {1, order++};
                    else it->second.first++;
                    break;
                }
        int kb = 0;
        long long cb = -1, ob = 0;
        for (const auto& kv : v)
            if (kv.second.first > cb || (kv.second.first == cb && kv.second.second < ob)) {
                cb = kv.second.first;
                ob = kv.second.second;
                kb = kv.first;
            }
        return sg < 0 ? kb : n - kb;
    };
    const int i0 = side(0, -1), i1 = side(0, 1), k0 = side(2, -1), k1 = side(2, 1);
    if (i1 - i0 < 6 || k1 - k0 < 6) return fail("the room is too small");
    const double X0 = snap(0, g.lo[0] + i0 * S, -1, 0), X1 = snap(0, g.lo[0] + i1 * S, 0, 1);
    const double Z0 = snap(2, g.lo[2] + k0 * S, -1, 0), Z1 = snap(2, g.lo[2] + k1 * S, 0, 1);
    // what is inside the shell (a voxel in from each side: a wall's own voxels stay out); the parts closer than kCaGap - one thing
    for (int i = i0 + 1; i < i1 - 1; i++)
        for (int j = jc + 2; j < jf - 1; j++)
            for (int k = k0 + 1; k < k1 - 1; k++) {
                uint8_t& c = g.b[g.at(i, j, k)];
                if (!(c & kCaFree)) c |= kCaIn | kCaDil;
            }
    const int gd = std::max(1, ca_rnd(kCaGap / S));
    for (int it = 0; it < gd; it++) {
        for (size_t c = 0; c < N; c++) {
            if (!(g.b[c] & kCaDil)) continue;
            int i, j, k;
            g.ijk(c, i, j, k);
            if (i > 0) g.b[c - si] |= kCaOpen;
            if (i + 1 < g.n[0]) g.b[c + si] |= kCaOpen;
            if (j > 0) g.b[c - sj] |= kCaOpen;
            if (j + 1 < g.n[1]) g.b[c + sj] |= kCaOpen;
            if (k > 0) g.b[c - 1] |= kCaOpen;
            if (k + 1 < g.n[2]) g.b[c + 1] |= kCaOpen;
        }
        for (uint8_t& c : g.b)
            if (c & kCaOpen) c = (uint8_t)((c | kCaDil) & ~kCaOpen);
    }
    // each thing: off the walls - one shape round it (when it fills it well enough from above), else into the walls' boxes
    struct Th {
        CaShape s;
        bool square;
    };
    std::vector<Th> things;
    std::vector<uint32_t> comp;
    for (size_t c0 = 0; c0 < N; c0++) {
        if (!(g.b[c0] & kCaDil) || (g.b[c0] & kCaSeen)) continue;
        comp.clear();
        ca_fill(g, c0, kCaDil, [&](size_t c) {
            if (g.b[c] & kCaIn) comp.push_back((uint32_t)c);
        });
        if ((double)comp.size() * S * S * S < kCaMinNew) continue;
        int xa = 1 << 30, xb = -1, za = 1 << 30, zb = -1, ja = 1 << 30, jb = -1;
        for (uint32_t c : comp) {
            int i, j, k;
            g.ijk(c, i, j, k);
            xa = std::min(xa, i);
            xb = std::max(xb, i);
            za = std::min(za, k);
            zb = std::max(zb, k);
            ja = std::min(ja, j);
            jb = std::max(jb, j);
        }
        if (!(xa <= i0 + 1 || xb >= i1 - 2 || za <= k0 + 1 || zb >= k1 - 2)) {
            std::vector<std::pair<int, int>> cols;   // its cells from above
            for (uint32_t c : comp) {
                int i, j, k;
                g.ijk(c, i, j, k);
                cols.push_back({i, k});
            }
            std::sort(cols.begin(), cols.end());
            cols.erase(std::unique(cols.begin(), cols.end()), cols.end());
            std::vector<CaP> corners, centres;
            for (const auto& q : cols) {
                centres.push_back({g.lo[0] + (q.first + 0.5) * S, g.lo[2] + (q.second + 0.5) * S});
                for (int di = 0; di < 2; di++)
                    for (int dk = 0; dk < 2; dk++) corners.push_back({g.lo[0] + (q.first + di) * S, g.lo[2] + (q.second + dk) * S});
            }
            CaFoot f;
            if (ca_foot(ca_hull(corners), centres, S / 2, 8, f) && (double)cols.size() * S * S / std::max(1.0, f.area) >= kCaFill) {
                Th th;
                th.square = std::fabs(f.ux - 1) < 1e-9;
                CaShape& s = th.s;
                s.kind = f.kind;
                s.yaw = (float)(yaw + std::atan2(f.uz, f.ux));
                s.a0 = (float)f.a0;
                s.a1 = (float)f.a1;
                s.b0 = (float)f.b0;
                s.b1 = (float)f.b1;
                for (int q = 0; q < 4; q++) {
                    s.cut[q][0] = (float)f.cut[q][0];
                    s.cut[q][1] = (float)f.cut[q][1];
                }
                double top = g.lo[1] + ja * S, bot = g.lo[1] + (jb + 1) * S;
                if (yf - bot < kCaReach) bot = yf;
                if (top - yc < kCaReach) top = yc;
                s.y0 = (float)snap(1, top, 0, 1);
                s.y1 = (float)snap(1, bot, -1, 0);
                if (th.square) {
                    s.a0 = (float)snap(0, f.a0, 0, 1);
                    s.a1 = (float)snap(0, f.a1, -1, 0);
                    s.b0 = (float)snap(2, f.b0, 0, 1);
                    s.b1 = (float)snap(2, f.b1, -1, 0);
                }
                things.push_back(th);
                continue;
            }
        }
        for (uint32_t c : comp) g.b[c] |= kCaWall;
    }
    // what stands at the walls: each side's depth map (how far from its wall its things reach), cut into rectangles; a voxel
    // shows on its nearest wall and on each wall it is backed by solid all the way to
    std::vector<int> fx0((size_t)g.n[1] * sj), fx1(fx0.size()), fz0((size_t)g.n[0] * g.n[1]), fz1(fz0.size());
    for (int j = 0; j < g.n[1]; j++)
        for (int k = 0; k < g.n[2]; k++) {
            int t = i0;
            while (t < i1 && solid(t, j, k)) t++;
            fx0[(size_t)j * sj + k] = t;
            t = i1 - 1;
            while (t >= i0 && solid(t, j, k)) t--;
            fx1[(size_t)j * sj + k] = t;
        }
    for (int i = 0; i < g.n[0]; i++)
        for (int j = 0; j < g.n[1]; j++) {
            int t = k0;
            while (t < k1 && solid(i, j, t)) t++;
            fz0[(size_t)i * g.n[1] + j] = t;
            t = k1 - 1;
            while (t >= k0 && solid(i, j, t)) t--;
            fz1[(size_t)i * g.n[1] + j] = t;
        }
    struct Wv {
        int i, j, k, d[4], dmin;
        bool back[4];
    };
    std::vector<Wv> wv;
    for (size_t c = 0; c < N; c++) {
        if (!(g.b[c] & kCaWall)) continue;
        Wv w;
        g.ijk(c, w.i, w.j, w.k);
        w.d[0] = w.i - i0;
        w.d[1] = (i1 - 1) - w.i;
        w.d[2] = w.k - k0;
        w.d[3] = (k1 - 1) - w.k;
        w.dmin = std::min(std::min(w.d[0], w.d[1]), std::min(w.d[2], w.d[3]));
        w.back[0] = w.i < fx0[(size_t)w.j * sj + w.k];
        w.back[1] = w.i > fx1[(size_t)w.j * sj + w.k];
        w.back[2] = w.k < fz0[(size_t)w.i * g.n[1] + w.j];
        w.back[3] = w.k > fz1[(size_t)w.i * g.n[1] + w.j];
        wv.push_back(w);
    }
    const int up = ca_rnd(kCaUp / S), down = ca_rnd(kCaDown / S);
    struct Rect {
        int r[4];   // u0 u1 y0 y1
        int d;      // how far from the wall (voxels, the wall's own one counted)
    };
    // rectangles of near one depth, the deepest first: a seed grows by the line that is most its own depth
    auto rects = [&](const std::vector<int>& H, int U, int Y) {
        std::vector<char> cov((size_t)U * Y, 0);
        std::vector<int> ps((size_t)(U + 1) * (Y + 1), 0);
        std::vector<Rect> res;
        auto Hc = [&](int u, int y) { return H[(size_t)u * Y + y]; };
        for (;;) {
            int bu = -1, by = -1, bh = 0;
            for (int u = 0; u < U; u++)
                for (int y = 0; y < Y; y++)
                    if (!cov[(size_t)u * Y + y] && Hc(u, y) > bh) {
                        bh = Hc(u, y);
                        bu = u;
                        by = y;
                    }
            if (bh <= 0) break;
            const int d = bh;
            for (int u = 0; u < U; u++)   // the cells that count for this seed: covered already or reaching about as far
                for (int y = 0; y < Y; y++) {
                    const int h = Hc(u, y);
                    const int okc = cov[(size_t)u * Y + y] || (h > 0 && h >= d - down) ? 1 : 0;
                    ps[(size_t)(u + 1) * (Y + 1) + (y + 1)] =
                        okc + ps[(size_t)u * (Y + 1) + (y + 1)] + ps[(size_t)(u + 1) * (Y + 1) + y] - ps[(size_t)u * (Y + 1) + y];
                }
            auto goodn = [&](const int* r) {
                return ps[(size_t)r[1] * (Y + 1) + r[3]] - ps[(size_t)r[0] * (Y + 1) + r[3]] - ps[(size_t)r[1] * (Y + 1) + r[2]] +
                       ps[(size_t)r[0] * (Y + 1) + r[2]];
            };
            int r[4] = {bu, bu + 1, by, by + 1};
            for (;;) {
                int br[4] = {0, 0, 0, 0}, bgain = -1;
                double bkey = -1;
                bool have = false;
                for (int e = 0; e < 4; e++) {
                    int nr[4] = {r[0], r[1], r[2], r[3]};
                    nr[e] += e % 2 == 0 ? -1 : 1;
                    if (nr[0] < 0 || nr[2] < 0 || nr[1] > U || nr[3] > Y) continue;
                    int cnt = 0, good = 0, gain = 0;
                    bool deep = false;
                    auto cell = [&](int u, int y) {
                        const int h = Hc(u, y);
                        const bool cv = cov[(size_t)u * Y + y] != 0;
                        cnt++;
                        if (!cv && h > d + up) deep = true;
                        if (cv || (h > 0 && h >= d - down)) good++;
                        if (!cv && h > 0 && h >= d - down) gain++;
                    };
                    if (e < 2) {
                        const int col = e == 0 ? nr[0] : nr[1] - 1;
                        for (int y = r[2]; y < r[3]; y++) cell(col, y);
                    } else {
                        const int row = e == 2 ? nr[2] : nr[3] - 1;
                        for (int u = r[0]; u < r[1]; u++) cell(u, row);
                    }
                    if (deep || cnt == 0) continue;   // something deeper on that line: its own box
                    const double gm = (double)good / cnt;
                    if (gm < kCaGood) continue;
                    if ((double)goodn(nr) / ((double)(nr[1] - nr[0]) * (nr[3] - nr[2])) < kCaGood) continue;
                    if (gain <= 0) continue;
                    const double key = std::nearbyint(gm * 100) / 100;
                    if (!have || key > bkey || (key == bkey && gain > bgain)) {
                        have = true;
                        bkey = key;
                        bgain = gain;
                        std::copy(nr, nr + 4, br);
                    }
                }
                if (!have) break;
                std::copy(br, br + 4, r);
            }
            int dd = 0;
            for (int u = r[0]; u < r[1]; u++)
                for (int y = r[2]; y < r[3]; y++) {
                    if (!cov[(size_t)u * Y + y]) dd = std::max(dd, Hc(u, y));
                    cov[(size_t)u * Y + y] = 1;
                }
            res.push_back({{r[0], r[1], r[2], r[3]}, std::max(dd, d)});
        }
        return res;
    };
    const int lim[6] = {i0, i1, jc + 1, jf, k0, k1};   // the boxes stay in the shell
    std::vector<CaVb> wb;
    for (int sd_ = 0; sd_ < 4; sd_++) {
        const int ax = sd_ < 2 ? 0 : 2, sg = sd_ % 2 == 0 ? -1 : 1, ua = ax == 0 ? 2 : 0, U = g.n[ua], Y = g.n[1];
        std::vector<int> H((size_t)U * Y, 0);
        bool any = false;
        for (const Wv& w : wv) {
            if (w.d[sd_] != w.dmin && !w.back[sd_]) continue;
            int& h = H[(size_t)(ua == 2 ? w.k : w.i) * Y + w.j];
            h = std::max(h, w.d[sd_] + 1);
            any = true;
        }
        if (!any) continue;
        for (const Rect& q : rects(H, U, Y)) {
            if ((double)(q.r[1] - q.r[0]) * (q.r[3] - q.r[2]) * q.d * S * S * S < kCaMinNew) continue;
            CaVb b;
            if (ua == 0) {
                b.b[0] = q.r[0];
                b.b[1] = q.r[1];
                b.b[4] = sg < 0 ? k0 : k1 - 1 - q.d;
                b.b[5] = sg < 0 ? k0 + 1 + q.d : k1;
            } else {
                b.b[4] = q.r[0];
                b.b[5] = q.r[1];
                b.b[0] = sg < 0 ? i0 : i1 - 1 - q.d;
                b.b[1] = sg < 0 ? i0 + 1 + q.d : i1;
            }
            b.b[2] = q.r[2];
            b.b[3] = q.r[3];
            for (int e = 0; e < 6; e++) {   // a box a voxel off the shell's plane reaches it
                if (e % 2 == 0 && b.b[e] - lim[e] <= 1) b.b[e] = lim[e];
                if (e % 2 == 1 && lim[e] - b.b[e] <= 1) b.b[e] = lim[e];
            }
            wb.push_back(b);
        }
    }
    // the biggest first; a box mostly (80%) inside the ones kept already goes
    auto vvol = [](const CaVb& b) { return (long long)(b.b[1] - b.b[0]) * (b.b[3] - b.b[2]) * (b.b[5] - b.b[4]); };
    std::stable_sort(wb.begin(), wb.end(), [&](const CaVb& a, const CaVb& c) { return vvol(a) > vvol(c); });
    std::vector<CaVb> keep;
    for (const CaVb& a : wb) {
        long long in = 0, all = 0;
        for (int i = a.b[0]; i < a.b[1]; i++)
            for (int j = a.b[2]; j < a.b[3]; j++)
                for (int k = a.b[4]; k < a.b[5]; k++) {
                    all++;
                    if (g.b[g.at(i, j, k)] & kCaKept) in++;
                }
        if (all == 0 || (double)in / (double)all >= 0.8) continue;
        keep.push_back(a);
        for (int i = a.b[0]; i < a.b[1]; i++)
            for (int j = a.b[2]; j < a.b[3]; j++)
                for (int k = a.b[4]; k < a.b[5]; k++) g.b[g.at(i, j, k)] |= kCaKept;
    }
    // two boxes that leave the camera no room between them become one (the player: "as simple as can be, so the camera bumps
    // into things less"): the pair whose joint box takes in the least of the room's open space, while that is at most kCaJoin;
    // again, till no pair does
    int joined = 0;
    if (keep.size() > 1) {
        const int r = std::max(1, ca_rnd(kCaTau / S));
        std::vector<int> ball;   // the offsets within r voxels, 3 numbers each
        for (int a = -r; a <= r; a++)
            for (int b = -r; b <= r; b++)
                for (int c = -r; c <= r; c++)
                    if (a * a + b * b + c * c <= r * r) {
                        ball.push_back(a);
                        ball.push_back(b);
                        ball.push_back(c);
                    }
        const size_t P1 = (size_t)g.n[2] + 1, P2 = ((size_t)g.n[1] + 1) * P1;
        std::vector<int> ps(((size_t)g.n[0] + 1) * P2, 0);   // the open voxels' sums from the grid's corner
        for (int i = 0; i < g.n[0]; i++)
            for (int j = 0; j < g.n[1]; j++)
                for (int k = 0; k < g.n[2]; k++) {
                    bool open = (g.b[g.at(i, j, k)] & kCaFree) != 0;
                    for (size_t q = 0; open && q < ball.size(); q += 3) {
                        const int a = i + ball[q], b = j + ball[q + 1], c = k + ball[q + 2];
                        open = a >= 0 && b >= 0 && c >= 0 && a < g.n[0] && b < g.n[1] && c < g.n[2] && (g.b[g.at(a, b, c)] & kCaFree);
                    }
                    const size_t at = (size_t)(i + 1) * P2 + (size_t)(j + 1) * P1 + (size_t)(k + 1);
                    ps[at] = (open ? 1 : 0) + ps[at - P2] + ps[at - P1] + ps[at - 1] - ps[at - P2 - P1] - ps[at - P2 - 1] - ps[at - P1 - 1] +
                             ps[at - P2 - P1 - 1];
                }
        auto osum = [&](const int* b) -> long long {   // the open voxels in a box (an empty one: none)
            if (b[0] >= b[1] || b[2] >= b[3] || b[4] >= b[5]) return 0;
            auto P = [&](int i, int j, int k) { return (long long)ps[(size_t)i * P2 + (size_t)j * P1 + (size_t)k]; };
            return P(b[1], b[3], b[5]) - P(b[0], b[3], b[5]) - P(b[1], b[2], b[5]) - P(b[1], b[3], b[4]) + P(b[0], b[2], b[5]) +
                   P(b[0], b[3], b[4]) + P(b[1], b[2], b[4]) - P(b[0], b[2], b[4]);
        };
        const long long most = (long long)(kCaJoin / (S * S * S));
        for (;;) {
            int bp = -1, bq = -1;
            long long ba = 0, bv = 0;
            CaVb bu = {};
            for (size_t p = 0; p < keep.size(); p++)
                for (size_t q = p + 1; q < keep.size(); q++) {
                    const int* x = keep[p].b;
                    const int* y = keep[q].b;
                    CaVb u, in;
                    for (int e = 0; e < 6; e += 2) {
                        u.b[e] = std::min(x[e], y[e]);
                        u.b[e + 1] = std::max(x[e + 1], y[e + 1]);
                        in.b[e] = std::max(x[e], y[e]);
                        in.b[e + 1] = std::min(x[e + 1], y[e + 1]);
                    }
                    const long long add = osum(u.b) - osum(x) - osum(y) + osum(in.b);
                    if (add > most) continue;
                    const long long v = vvol(u);
                    if (bp < 0 || add < ba || (add == ba && v < bv)) {
                        bp = (int)p;
                        bq = (int)q;
                        ba = add;
                        bv = v;
                        bu = u;
                    }
                }
            if (bp < 0) break;
            keep[(size_t)bp] = bu;
            keep.erase(keep.begin() + bq);
            joined++;
        }
    }
    // into millimetres: a side on the shell's limit - the shell's plane, else the room's own plane within its voxel
    const double SH[6] = {X0, X1, yc, yf, Z0, Z1};
    std::vector<CaMb> mb;
    for (const CaVb& v : keep) {
        CaMb m;
        for (int e = 0; e < 6; e++) {
            if (v.b[e] == lim[e]) {
                m.b[e] = SH[e];
                continue;
            }
            const double c = g.lo[e / 2] + v.b[e] * S;
            m.b[e] = e % 2 == 0 ? snap(e / 2, c, 0, 1) : snap(e / 2, c, -1, 0);
        }
        for (int e = 0; e < 6; e += 2)
            if (m.b[e + 1] - m.b[e] < S * 0.5) {
                m.b[e] = g.lo[e / 2] + v.b[e] * S;
                m.b[e + 1] = g.lo[e / 2] + v.b[e + 1] * S;
            }
        mb.push_back(m);
    }
    // a box inside another one (give or take a voxel) goes
    auto mvol = [](const CaMb& b) { return (b.b[1] - b.b[0]) * (b.b[3] - b.b[2]) * (b.b[5] - b.b[4]); };
    std::stable_sort(mb.begin(), mb.end(), [&](const CaMb& a, const CaMb& c) { return mvol(a) > mvol(c); });
    std::vector<CaMb> kept;
    for (const CaMb& b : mb) {
        bool inside = false;
        for (const CaMb& c : kept) {
            bool in = true;
            for (int e = 0; e < 6 && in; e += 2) in = b.b[e] >= c.b[e] - S - 0.5 && b.b[e + 1] <= c.b[e + 1] + S + 0.5;
            if (in) {
                inside = true;
                break;
            }
        }
        if (!inside) kept.push_back(b);
    }
    CaShape shell;
    shell.kind = 0;
    shell.yaw = (float)yaw;
    shell.a0 = (float)X0;
    shell.a1 = (float)X1;
    shell.b0 = (float)Z0;
    shell.b1 = (float)Z1;
    shell.y0 = (float)yc;
    shell.y1 = (float)yf;
    out.push_back(shell);
    int oct = 0;
    for (const Th& th : things) {
        out.push_back(th.s);
        oct += th.s.kind == 2 ? 1 : 0;
    }
    for (const CaMb& b : kept) {
        CaShape s;
        s.kind = 1;
        s.yaw = (float)yaw;
        s.a0 = (float)b.b[0];
        s.a1 = (float)b.b[1];
        s.y0 = (float)b.b[2];
        s.y1 = (float)b.b[3];
        s.b0 = (float)b.b[4];
        s.b1 = (float)b.b[5];
        out.push_back(s);
    }
    if (rep) {
        rep->yaw = (float)yaw;
        rep->voxel = (float)S;
        rep->floor = (float)yf;
        rep->ceiling = (float)yc;
        rep->things = (int)things.size();
        rep->octagons = oct;
        rep->wall_boxes = (int)kept.size();
        rep->joined = joined;
    }
    return true;
}

bool ca_fit(const std::vector<float>& pts, float yaw, CaShape& out) {
    const size_t n = pts.size() / 3;
    if (n == 0) return false;
    const double cy = std::cos(yaw), sy = std::sin(yaw);
    std::vector<CaP> p;
    double ya = 1e30, yb = -1e30;
    for (size_t i = 0; i < n; i++) {
        const double x = pts[i * 3], y = pts[i * 3 + 1], z = pts[i * 3 + 2];
        p.push_back({cy * x + sy * z, -sy * x + cy * z});
        ya = std::min(ya, y);
        yb = std::max(yb, y);
    }
    const std::vector<CaP> hh = ca_hull(p);
    CaFoot f;
    if (!ca_foot(hh, hh, 0, 0, f)) {   // a line or a point from above: a box along it
        if (hh.empty()) return false;
        const CaP& a = hh.front();
        const CaP& b = hh.back();
        const double dx = b.first - a.first, dz = b.second - a.second, L = std::sqrt(dx * dx + dz * dz);
        f = CaFoot();
        f.ux = L > 1e-9 ? dx / L : 1;
        f.uz = L > 1e-9 ? dz / L : 0;
        f.a0 = a.first * f.ux + a.second * f.uz;
        f.a1 = f.a0 + L;
        f.b0 = f.b1 = -a.first * f.uz + a.second * f.ux;
    }
    bool wide = false;
    auto widen = [&](double& lo, double& hi) {
        if (hi - lo >= kCaThin) return;
        const double m = (lo + hi) / 2;
        lo = m - kCaThin / 2;
        hi = m + kCaThin / 2;
        wide = true;
    };
    widen(f.a0, f.a1);
    widen(f.b0, f.b1);
    widen(ya, yb);
    out = CaShape();
    out.kind = wide ? 1 : f.kind;
    out.yaw = (float)(yaw + std::atan2(f.uz, f.ux));
    out.a0 = (float)f.a0;
    out.a1 = (float)f.a1;
    out.b0 = (float)f.b0;
    out.b1 = (float)f.b1;
    out.y0 = (float)ya;
    out.y1 = (float)yb;
    if (out.kind == 2)
        for (int c = 0; c < 4; c++) {
            out.cut[c][0] = (float)f.cut[c][0];
            out.cut[c][1] = (float)f.cut[c][1];
        }
    return true;
}

std::vector<int> ca_add(CamMesh& m, int part, const CaShape& s) {
    double A[8], B[8];
    int n = 0;
    auto put = [&](double a, double b) {
        if (n > 0 && std::fabs(A[n - 1] - a) < 0.5 && std::fabs(B[n - 1] - b) < 0.5) return;
        A[n] = a;
        B[n] = b;
        n++;
    };
    if (s.kind == 2) {
        put(s.a0 + s.cut[0][0], s.b0);
        put(s.a1 - s.cut[1][0], s.b0);
        put(s.a1, s.b0 + s.cut[1][1]);
        put(s.a1, s.b1 - s.cut[2][1]);
        put(s.a1 - s.cut[2][0], s.b1);
        put(s.a0 + s.cut[3][0], s.b1);
        put(s.a0, s.b1 - s.cut[3][1]);
        put(s.a0, s.b0 + s.cut[0][1]);
        if (n > 1 && std::fabs(A[n - 1] - A[0]) < 0.5 && std::fabs(B[n - 1] - B[0]) < 0.5) n--;
    } else {
        put(s.a0, s.b0);
        put(s.a1, s.b0);
        put(s.a1, s.b1);
        put(s.a0, s.b1);
    }
    if (n < 3) return {};
    const double c = std::cos(s.yaw), sn = std::sin(s.yaw);
    const int v0 = m.nverts();
    for (int h = 0; h < 2; h++)
        for (int i = 0; i < n; i++)
            cc_add_vert(m, (float)std::round(A[i] * c - B[i] * sn), (float)std::round(h ? s.y1 : s.y0), (float)std::round(A[i] * sn + B[i] * c));
    // as cc_add_box's: the top, the foot, the sides - facing out (the shell's in)
    std::vector<std::vector<int>> fcs;
    std::vector<int> top, bot;
    for (int i = 0; i < n; i++) {
        top.push_back(v0 + i);
        bot.push_back(v0 + n + (n - i) % n);
    }
    fcs.push_back(top);
    fcs.push_back(bot);
    for (int i = 0; i < n; i++) fcs.push_back({v0 + i, v0 + n + i, v0 + n + (i + 1) % n, v0 + (i + 1) % n});
    std::vector<int> faces;
    for (std::vector<int>& f : fcs) {
        if (s.kind == 0) std::reverse(f.begin(), f.end());
        faces.push_back(cc_add_face(m, part, f));
    }
    return faces;
}

}  // namespace dc
