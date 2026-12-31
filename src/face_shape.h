// 25.12.2026 (S192, the player: "a section of its own in the studio, our editor of the faces... a person can add their HD pictures there
// and set the shapes up so that everything works... those curves over the texture, to correct them and see the result, for every
// character"): the contours of a face as they are edited - points, curves, what Mirror does. No window and no files here (faces.h - the
// files and the game's own contours, ui_faces.cpp - the page). The way of it is our face app's (tools\face_eyes\eyes_app.html)
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace dc {

struct FacePt { double x = 0, y = 0; int corner = 0; };   // in texels of the face's window; corner 1 - sharp
using FaceLine = std::vector<FacePt>;                     // a contour

constexpr int kFaceParts = 7;
struct FacePart { const char* id; bool line; uint32_t rgb; const char* name; const char* tip; };   // line: two ends, the others are closed
extern const FacePart kFacePart[kFaceParts];              // iris, open, lash, brow, hair, mouth, lipline: in the order they are drawn
int face_part_of(const std::string& id);                  // -1 - none

struct FaceShape {
    std::vector<FaceLine> part[kFaceParts];
    double ax = 0, ay = 0, aa = 0;                        // the axis between the halves: a point of it, its lean (0 - upright)
    int points() const;
};
// the same to a thousandth of a texel (the files keep three decimals); parts - the names of what is not ("axis, brow")
bool face_same(const FaceShape& a, const FaceShape& b, std::string* parts = nullptr);
bool face_same_part(const FaceShape& a, const FaceShape& b, int part);

// a point (a contour as a whole: pt -1)
struct FaceAt {
    int part = -1, line = -1, pt = -1;
    bool operator==(const FaceAt& o) const { return part == o.part && line == o.line && pt == o.pt; }
    bool operator<(const FaceAt& o) const { return part != o.part ? part < o.part : line != o.line ? line < o.line : pt < o.pt; }
};
using FaceXY = std::array<double, 2>;

// the curve through a contour's points: ten steps a segment, a closed one ends in its first point (the game's own curve)
std::vector<FaceXY> face_curve(const FaceLine& p, bool closed);
bool face_inside(const std::vector<FaceXY>& poly, double x, double y);

// ---- the axis
FaceXY face_refl(const FaceShape& s, double x, double y);          // the point on the other side
FaceXY face_refl_v(const FaceShape& s, double dx, double dy);      // a step on the other side
FaceXY face_on_axis(const FaceShape& s, double x, double y);       // the nearest point of it
double face_axis_dist(const FaceShape& s, double x, double y);     // with its sign: the side
// the point across the axis (within 0.6 of a texel of the reflection); t == p - it lies on the axis itself. false - none
bool face_twin(const FaceShape& s, const FaceAt& p, FaceAt& t);
bool face_axis_between(FaceShape& s);                              // the axis halfway between the two irises; false - no two of them

// ---- the changes. mirror: the twins go along, a point of the axis stays on it
// the picks moved by (dx, dy) from where they are in `from` (the shape as a drag began); side - the side the hand is on (its sign), the
// points there go by the step, those across by its reflection. all: every point is picked and there is no mirror - the axis goes too
void face_move(FaceShape& s, const FaceShape& from, const std::vector<FaceAt>& picks, double dx, double dy, bool mirror, double side);
// scaled about (cx, cy)
void face_scale(FaceShape& s, const FaceShape& from, const std::vector<FaceAt>& picks, double cx, double cy, double kx, double ky, bool mirror);
// a new point (x, y) between the point seg of the contour and the next one: where it is now (its twin beside it: picks_out)
FaceAt face_insert(FaceShape& s, int part, int line, int seg, double x, double y, bool mirror);
// the points away; a contour left with too few goes whole. How many points went
int face_delete(FaceShape& s, std::vector<FaceAt> picks, bool mirror);
void face_corner(FaceShape& s, const std::vector<FaceAt>& picks, int corner, bool mirror);
// a contour drawn point by point: with mirror one side of the axis - a pair; from the axis to the axis (a line: from the axis) - one
// symmetric contour. Its number in the part, -1 - too few points
int face_add(FaceShape& s, int part, FaceLine pts, bool mirror);
int face_add_circle(FaceShape& s, int part, double cx, double cy, double r, bool mirror);
// a contour's exact copy across the axis, in place of the one that is there; its number
int face_copy_across(FaceShape& s, int part, int line);

}  // namespace dc
