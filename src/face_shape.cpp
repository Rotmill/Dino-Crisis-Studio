// The contours of a face as they are edited (face_shape.h)
#include "face_shape.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <set>

namespace dc {

const FacePart kFacePart[kFaceParts] = {
    {"iris", false, 0xFF5A45, "Iris", "The iris with its pupil: it moves with the look. Near its edge is enough, the edge itself is read from the picture"},
    {"open", false, 0x35C2E6, "Eye opening", "Along the inner edge of the lids: the iris shows inside it only"},
    {"lash", true, 0xB48CFF, "Upper lashes", "A line over the eye: the edge of the lid that comes down in a blink"},
    {"brow", false, 0xF2C14E, "Brows", "They go up and down and bend with the emotions. Where they are is enough, no need to trace them exactly"},
    {"hair", false, 0x7BD88F, "Hair over the brows", "Strands in front of the forehead: the brows go under them"},
    {"mouth", false, 0xE58AD8, "Mouth", "Both lips, all that moves in speech"},
    {"lipline", true, 0xFF9F6B, "Line of the lips", "A line where the lips meet, from corner to corner: the mouth opens there"},
};

int face_part_of(const std::string& id) {
    for (int i = 0; i < kFaceParts; i++)
        if (id == kFacePart[i].id) return i;
    return -1;
}

int FaceShape::points() const {
    int n = 0;
    for (auto& p : part)
        for (auto& l : p) n += (int)l.size();
    return n;
}

namespace {

constexpr double kSame = 0.0021;   // two values of three decimals

size_t least(int part) { return kFacePart[part].line ? 2 : 3; }
bool there(const FaceShape& s, const FaceAt& a) {
    return a.part >= 0 && a.part < kFaceParts && a.line >= 0 && a.line < (int)s.part[a.part].size() && a.pt >= 0 &&
           a.pt < (int)s.part[a.part][(size_t)a.line].size();
}
FacePt& pt(FaceShape& s, const FaceAt& a) { return s.part[a.part][(size_t)a.line][(size_t)a.pt]; }
const FacePt& pt(const FaceShape& s, const FaceAt& a) { return s.part[a.part][(size_t)a.line][(size_t)a.pt]; }

FaceXY center(const FaceLine& l, bool closed) {
    const auto c = face_curve(l, closed);
    double x = 0, y = 0;
    for (auto& q : c) {
        x += q[0];
        y += q[1];
    }
    return {x / std::max<size_t>(1, c.size()), y / std::max<size_t>(1, c.size())};
}

FaceLine across(const FaceShape& s, const FaceLine& l) {
    FaceLine o = l;
    for (FacePt& p : o) {
        const FaceXY r = face_refl(s, p.x, p.y);
        p.x = r[0];
        p.y = r[1];
    }
    return o;
}

}  // namespace

bool face_same_part(const FaceShape& a, const FaceShape& b, int part) {
    const auto &A = a.part[part], &B = b.part[part];
    if (A.size() != B.size()) return false;
    for (size_t k = 0; k < A.size(); k++) {
        if (A[k].size() != B[k].size()) return false;
        for (size_t i = 0; i < A[k].size(); i++)
            if (std::fabs(A[k][i].x - B[k][i].x) > kSame || std::fabs(A[k][i].y - B[k][i].y) > kSame || (A[k][i].corner != 0) != (B[k][i].corner != 0)) return false;
    }
    return true;
}

bool face_same(const FaceShape& a, const FaceShape& b, std::string* parts) {
    std::string d;
    if (std::fabs(a.ax - b.ax) > kSame || std::fabs(a.ay - b.ay) > kSame || std::fabs(a.aa - b.aa) > kSame) d = "axis";
    for (int i = 0; i < kFaceParts; i++)
        if (!face_same_part(a, b, i)) d += (d.empty() ? "" : ", ") + std::string(kFacePart[i].id);
    if (parts) *parts = d;
    return d.empty();
}

std::vector<FaceXY> face_curve(const FaceLine& P, bool closed) {
    const int n = (int)P.size();
    std::vector<FaceXY> out;
    if (n < 3) {
        for (const FacePt& p : P) out.push_back({p.x, p.y});
        return out;
    }
    out.reserve((size_t)n * 10 + 1);
    for (int i = 0; i < (closed ? n : n - 1); i++) {
        const FacePt &p1 = P[(size_t)i], &p2 = P[(size_t)((i + 1) % n)];
        const FacePt &p0 = P[(size_t)(closed ? (i - 1 + n) % n : std::max(0, i - 1))], &p3 = P[(size_t)(closed ? (i + 2) % n : std::min(n - 1, i + 2))];
        const double m1x = p1.corner ? 0 : (p2.x - p0.x) / 2, m1y = p1.corner ? 0 : (p2.y - p0.y) / 2;
        const double m2x = p2.corner ? 0 : (p3.x - p1.x) / 2, m2y = p2.corner ? 0 : (p3.y - p1.y) / 2;
        for (int k = 0; k < 10; k++) {
            const double t = k / 10.0, t2 = t * t, t3 = t2 * t;
            const double a = 2 * t3 - 3 * t2 + 1, b = t3 - 2 * t2 + t, c = 3 * t2 - 2 * t3, d = t3 - t2;
            out.push_back({a * p1.x + b * m1x + c * p2.x + d * m2x, a * p1.y + b * m1y + c * p2.y + d * m2y});
        }
    }
    if (closed) out.push_back(out.front());
    else out.push_back({P.back().x, P.back().y});
    return out;
}

bool face_inside(const std::vector<FaceXY>& poly, double x, double y) {
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const FaceXY &a = poly[i], &b = poly[j];
        if ((a[1] > y) != (b[1] > y) && x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0]) in = !in;
    }
    return in;
}

// ---------------------------------------------------------------- the axis
FaceXY face_refl_v(const FaceShape& s, double dx, double dy) {
    const double ux = std::sin(s.aa), uy = std::cos(s.aa), t = dx * ux + dy * uy;
    return {2 * t * ux - dx, 2 * t * uy - dy};
}
FaceXY face_refl(const FaceShape& s, double x, double y) {
    const FaceXY v = face_refl_v(s, x - s.ax, y - s.ay);
    return {s.ax + v[0], s.ay + v[1]};
}
FaceXY face_on_axis(const FaceShape& s, double x, double y) {
    const double ux = std::sin(s.aa), uy = std::cos(s.aa), t = (x - s.ax) * ux + (y - s.ay) * uy;
    return {s.ax + t * ux, s.ay + t * uy};
}
double face_axis_dist(const FaceShape& s, double x, double y) { return (x - s.ax) * std::cos(s.aa) - (y - s.ay) * std::sin(s.aa); }

bool face_twin(const FaceShape& s, const FaceAt& p, FaceAt& t) {
    if (!there(s, p)) return false;
    const FacePt& q = pt(s, p);
    const FaceXY r = face_refl(s, q.x, q.y);
    double best = 0.6;
    bool ok = false;
    const auto& L = s.part[p.part];
    for (int l = 0; l < (int)L.size(); l++)
        for (int i = 0; i < (int)L[(size_t)l].size(); i++) {
            if (l == p.line && i == p.pt) continue;
            const FacePt& o = L[(size_t)l][(size_t)i];
            const double d = std::hypot(o.x - r[0], o.y - r[1]);
            if (d < best) {
                best = d;
                t = {p.part, l, i};
                ok = true;
            }
        }
    if (ok) return true;
    if (std::fabs(face_axis_dist(s, q.x, q.y)) < 0.05) {
        t = p;
        return true;
    }
    return false;
}

bool face_axis_between(FaceShape& s) {
    std::vector<FaceXY> c;
    for (const FaceLine& l : s.part[0]) c.push_back(center(l, true));
    if (c.size() < 2) return false;
    double best = -1;
    FaceXY p{}, q{};
    for (size_t i = 0; i < c.size(); i++)
        for (size_t j = i + 1; j < c.size(); j++)
            if (std::fabs(c[i][0] - c[j][0]) > best) {
                best = std::fabs(c[i][0] - c[j][0]);
                p = c[i];
                q = c[j];
            }
    if (p[0] > q[0]) std::swap(p, q);
    const double vx = q[0] - p[0], vy = q[1] - p[1];
    s.ax = (p[0] + q[0]) / 2;
    s.ay = (p[1] + q[1]) / 2;
    s.aa = std::atan2(-vy, vx);   // across the line between them, down
    if (std::fabs(s.aa) < 1e-9) s.aa = 0;
    return true;
}

// ---------------------------------------------------------------- the changes
namespace {
// every point of the contour is picked: it moves as it is, and so does the one across it; a point by itself - its twin comes to the exact
// reflection of it
bool whole(const FaceShape& s, const std::set<FaceAt>& in, const FaceAt& a) {
    const int n = (int)s.part[a.part][(size_t)a.line].size();
    for (int i = 0; i < n; i++)
        if (!in.count({a.part, a.line, i})) return false;
    return true;
}
}  // namespace

void face_move(FaceShape& s, const FaceShape& from, const std::vector<FaceAt>& picks, double dx, double dy, bool mirror, double side) {
    s = from;
    const std::set<FaceAt> in(picks.begin(), picks.end());
    if (mirror && side == 0) {   // the hand on a point of the axis: along it
        const FaceXY q = face_on_axis(from, from.ax + dx, from.ay + dy);
        dx = q[0] - from.ax;
        dy = q[1] - from.ay;
    }
    const FaceXY r = face_refl_v(from, dx, dy);
    for (const FaceAt& a : in) {
        if (!there(from, a)) continue;
        const FacePt& o = pt(from, a);
        FacePt& n = pt(s, a);
        FaceAt t;
        const bool tw = mirror && face_twin(from, a, t);
        if (tw && t == a) {
            const FaceXY q = face_on_axis(from, o.x + dx, o.y + dy);
            n.x = q[0];
            n.y = q[1];
            continue;
        }
        const double d = face_axis_dist(from, o.x, o.y);
        const bool over = mirror && side != 0 && d * side < 0;   // across from the hand
        n.x = o.x + (over ? r[0] : dx);
        n.y = o.y + (over ? r[1] : dy);
        if (!tw || in.count(t)) continue;
        if (whole(from, in, a)) {
            pt(s, t).x = pt(from, t).x + (over ? dx : r[0]);
            pt(s, t).y = pt(from, t).y + (over ? dy : r[1]);
        } else {
            const FaceXY q = face_refl(from, n.x, n.y);
            pt(s, t).x = q[0];
            pt(s, t).y = q[1];
        }
    }
    if (!mirror && !in.empty() && (int)in.size() == from.points()) {   // the whole drawing: its axis with it
        s.ax = from.ax + dx;
        s.ay = from.ay + dy;
    }
}

void face_scale(FaceShape& s, const FaceShape& from, const std::vector<FaceAt>& picks, double cx, double cy, double kx, double ky, bool mirror) {
    s = from;
    const std::set<FaceAt> in(picks.begin(), picks.end());
    for (const FaceAt& a : in) {
        if (!there(from, a)) continue;
        const FacePt& o = pt(from, a);
        FacePt& n = pt(s, a);
        n.x = cx + (o.x - cx) * kx;
        n.y = cy + (o.y - cy) * ky;
        FaceAt t;
        if (!mirror || !face_twin(from, a, t)) continue;
        if (t == a) {
            const FaceXY q = face_on_axis(from, n.x, n.y);
            n.x = q[0];
            n.y = q[1];
        } else if (!in.count(t)) {
            const bool w = whole(from, in, a);
            const FaceXY r = w ? face_refl_v(from, n.x - o.x, n.y - o.y) : face_refl(from, n.x, n.y);
            pt(s, t).x = r[0] + (w ? pt(from, t).x : 0);
            pt(s, t).y = r[1] + (w ? pt(from, t).y : 0);
        }
    }
}

FaceAt face_insert(FaceShape& s, int part, int line, int seg, double x, double y, bool mirror) {
    if (part < 0 || part >= kFaceParts || line < 0 || line >= (int)s.part[part].size()) return FaceAt();
    const bool closed = !kFacePart[part].line;
    const int n = (int)s.part[part][(size_t)line].size();
    if (seg < 0 || seg >= (closed ? n : n - 1)) return FaceAt();
    const FaceAt a{part, line, seg}, b{part, line, (seg + 1) % n};
    FaceAt ta, tb;
    const bool ha = mirror && face_twin(s, a, ta), hb = mirror && face_twin(s, b, tb);
    FacePt np{x, y, 0};
    if (ha && hb && ta == b && tb == a) {   // the segment lies across the axis: the point on it
        const FaceXY q = face_on_axis(s, x, y);
        np.x = q[0];
        np.y = q[1];
        FaceLine& L = s.part[part][(size_t)line];
        L.insert(L.begin() + seg + 1, np);
        return {part, line, seg + 1};
    }
    int at = -1;   // where its twin goes: after this point of the contour ta.line
    if (ha && hb && ta.line == tb.line) {
        const int m = (int)s.part[part][(size_t)ta.line].size();
        auto next = [&](int i, int j) { return closed ? (i + 1) % m == j : i + 1 == j; };
        if (next(ta.pt, tb.pt)) at = ta.pt;
        else if (next(tb.pt, ta.pt)) at = tb.pt;
        if (ta.line == line && at == seg) at = -1;
    }
    int mine = seg + 1;
    if (at >= 0) {
        const FaceXY r = face_refl(s, x, y);
        const FacePt rp{r[0], r[1], 0};
        FaceLine& T = s.part[part][(size_t)ta.line];
        if (ta.line != line || at > seg) T.insert(T.begin() + at + 1, rp);
        else {
            T.insert(T.begin() + at + 1, rp);
            mine++;
        }
    }
    FaceLine& L = s.part[part][(size_t)line];
    L.insert(L.begin() + mine, np);
    return {part, line, mine};
}

int face_delete(FaceShape& s, std::vector<FaceAt> picks, bool mirror) {
    std::set<FaceAt> go;
    for (const FaceAt& a : picks) {
        if (!there(s, a)) continue;
        go.insert(a);
        FaceAt t;
        if (mirror && face_twin(s, a, t)) go.insert(t);
    }
    int n = 0;
    for (auto it = go.rbegin(); it != go.rend(); ++it) {   // from the last on: the numbers before stay
        FaceLine& L = s.part[it->part][(size_t)it->line];
        L.erase(L.begin() + it->pt);
        n++;
    }
    for (int p = 0; p < kFaceParts; p++)
        for (size_t l = s.part[p].size(); l-- > 0;) {
            bool touched = false;
            for (const FaceAt& a : go) touched = touched || (a.part == p && a.line == (int)l);
            if (touched && s.part[p][l].size() < least(p)) {
                n += (int)s.part[p][l].size();
                s.part[p].erase(s.part[p].begin() + (std::ptrdiff_t)l);
            }
        }
    return n;
}

void face_corner(FaceShape& s, const std::vector<FaceAt>& picks, int corner, bool mirror) {
    for (const FaceAt& a : picks) {
        if (!there(s, a)) continue;
        pt(s, a).corner = corner ? 1 : 0;
        FaceAt t;
        if (mirror && face_twin(s, a, t)) pt(s, t).corner = corner ? 1 : 0;
    }
}

int face_add(FaceShape& s, int part, FaceLine pts, bool mirror) {
    if (part < 0 || part >= kFaceParts || pts.size() < least(part)) return -1;
    const bool line = kFacePart[part].line;
    auto& L = s.part[part];
    const int first = (int)L.size();
    if (mirror) {
        auto on = [&](const FacePt& p) { return std::fabs(face_axis_dist(s, p.x, p.y)) <= 0.3; };
        auto onto = [&](FacePt p) {
            const FaceXY q = face_on_axis(s, p.x, p.y);
            p.x = q[0];
            p.y = q[1];
            return p;
        };
        int sg = 0;
        bool one = true;
        for (const FacePt& p : pts) {
            if (on(p)) continue;
            const int k = face_axis_dist(s, p.x, p.y) > 0 ? 1 : -1;
            if (!sg) sg = k;
            one = one && k == sg;
        }
        one = one && sg;
        if (one && !line && on(pts.front()) && on(pts.back())) {   // half of a closed one, from the axis to the axis
            pts.front() = onto(pts.front());
            pts.back() = onto(pts.back());
            const FaceLine half = across(s, FaceLine(pts.begin() + 1, pts.end() - 1));
            pts.insert(pts.end(), half.rbegin(), half.rend());
            L.push_back(std::move(pts));
            return first;
        }
        if (one && line && (on(pts.front()) || on(pts.back()))) {   // half of a line, from the axis
            if (!on(pts.front())) std::reverse(pts.begin(), pts.end());
            pts.front() = onto(pts.front());
            const FaceLine half = across(s, FaceLine(pts.begin() + 1, pts.end()));
            FaceLine all(half.rbegin(), half.rend());
            all.insert(all.end(), pts.begin(), pts.end());
            L.push_back(std::move(all));
            return first;
        }
        if (one) {
            FaceLine other = across(s, pts);
            L.push_back(std::move(pts));
            L.push_back(std::move(other));
            return first;
        }
    }
    L.push_back(std::move(pts));
    return first;
}

int face_add_circle(FaceShape& s, int part, double cx, double cy, double r, bool mirror) {
    if (part < 0 || part >= kFaceParts || kFacePart[part].line || !(r > 0)) return -1;
    FaceLine p;
    for (int k = 0; k < 8; k++) {
        const double a = k * 3.14159265358979323846 / 4;
        p.push_back({cx + std::cos(a) * r, cy + std::sin(a) * r, 0});
    }
    const int first = (int)s.part[part].size();
    s.part[part].push_back(p);
    if (mirror && std::fabs(face_axis_dist(s, cx, cy)) > r) s.part[part].push_back(across(s, p));
    return first;
}

int face_copy_across(FaceShape& s, int part, int line) {
    if (part < 0 || part >= kFaceParts || line < 0 || line >= (int)s.part[part].size()) return -1;
    auto& L = s.part[part];
    const bool closed = !kFacePart[part].line;
    FaceLine copy = across(s, L[(size_t)line]);
    const FaceXY c = center(copy, closed);
    int old = -1;
    double best = 3;   // the former copy: its middle is there
    for (int k = 0; k < (int)L.size(); k++) {
        if (k == line) continue;
        const FaceXY q = center(L[(size_t)k], closed);
        const double d = std::hypot(q[0] - c[0], q[1] - c[1]);
        if (d < best) {
            best = d;
            old = k;
        }
    }
    if (old >= 0) L[(size_t)old] = std::move(copy);
    else {
        L.push_back(std::move(copy));
        old = (int)L.size() - 1;
    }
    return old;
}

}  // namespace dc
