// A face alive: the game's own frames of it on threads of their own, its looks, blinks, words and emotions (face_play.h)
#include "face_play.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "../deps/stb/stb_image.h"
#include "faces.h"

// the game's code, copied out of its sources (Dev_Clean\psxrecomp_v0823\runtime\src): not to be edited here (CMakeLists.txt compares them)
#if defined(__has_include)
#if __has_include("dc_facehd.h")
#include "dc_facehd.h"
#define DCME_FACEHD 1
#endif
#endif

namespace dc {

namespace {

// out of the face app (r56\s192_faces\scripts\gen_life.py): the emotions of each face - the brows' inner end, middle, outer end, eyes open wide,
// squint, lid down, pupil, corners of the mouth, mouth open, lips pressed, mouth wide; the mouth of each sound - at rest, then a, o, oo, ee, eh,
// m, f, s, sh: jaw, upper lip, wide, pucker, pressed, flat, upper teeth, lower teeth, tongue
struct Life { const char* id; float emo[kFaceEmotions][11]; float say[10][9]; };
const Life kLife[] = {
    {"regina",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.9, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.55, 0, 1, 0.6, 0.1, 0, 0},
      {1.1, 0.5, -0.3, 0.25, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-1, -0.3, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0.15, 0.5, 0, 0, 0.3, 0.6, 0, 0.3}, {1.05, 0.3, -0.3, 0.45, 0, 0.6, 0.3, 0, 0}, {0.35, 0.2, -0.95, 0.45, 0, 0, 0, 0, 0},
      {0.75, 0.2, 0.9, 0, 0, 0.9, 0.7, 0.55, 0}, {1.1, 0.15, 0.4, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.55, 0.15, 0.1, 0, 0, 0.6, 0.7, 0, 0},
      {0.85, 0.2, 0.5, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.85, 0.2, -0.2, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
    {"gail",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.85, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.45, 0, 1, 1, 0.1, 0, 0.2},
      {1.5, 0.9, -0.35, 0.65, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-0.9, -0.8, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0, -0.45, 0, 0, 0.35, 0.2, 0, 0.5}, {1.2, 0.3, -0.8, 0.45, 0, 0.3, 0.3, 0, 0}, {0.45, 0.15, -1, 0.55, 0, 0, 0, 0, 0},
      {0.55, 0.35, 0.1, 0, 0, 0.9, 0.7, 0.55, 0}, {0.8, 0.35, 0, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.3, 0.3, -0.05, 0, 0, 0.6, 0.7, 0, 0},
      {0.65, 0.2, 0, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.75, 0.35, -0.3, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
    {"rick",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.85, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.45, 0, 1, 1, 0.1, 0, 0.2},
      {1.1, 0.5, -0.3, 0.25, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-1, -0.3, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0, 0.1, 0, 0, 0, 0.6, 0, 0.8}, {1.1, 0.15, -0.55, 0.5, 0, 0.4, 0.3, 0, 0}, {0.65, 0, -1, 0.5, 0, 0, 0, 0, 0},
      {0.45, 0, 0.05, 0, 0, 0.9, 0.7, 0.55, 0}, {0.55, 0, -0.1, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.2, 0.6, -0.2, 0, 0, 0.6, 0.7, 0, 0},
      {0.35, 0, 0.25, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.45, 0, -0.25, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
    {"kirk",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.85, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.45, 0, 1, 1, 0.1, 0, 0.2},
      {1.1, 0.5, -0.3, 0.25, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-1, -0.3, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0.25, 0.5, 0, 0, 0.4, 0.6, 0, 0}, {1.25, 0.65, -0.55, 0.5, 0, 0.5, 0.3, 0, 0}, {0.35, 0.2, -0.75, 0.5, 0, 0, 0, 0, 0},
      {0.7, 0.2, 0.9, 0, 0, 0.9, 0.7, 0.55, 0}, {0.8, 0.25, 0.4, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.35, 0.3, 0.1, 0, 0, 0.6, 0.7, 0, 0},
      {0.7, 0.3, 0.5, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.7, 0.3, -0.3, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
    {"npc202",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.85, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.45, 0, 1, 1, 0.1, 0, 0.2},
      {1.1, 0.5, -0.3, 0.25, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-1, -0.3, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0.5, 0.5, 0, 0, 0, 0.6, 0, 0.8}, {1.25, 0.65, -0.55, 0.45, 0, 0.5, 0.3, 0, 0}, {0.35, 0.2, -0.75, 0.5, 0, 0, 0, 0, 0},
      {0.35, 0.6, 0.9, 0, 0, 0.9, 0.7, 0.55, 0}, {0.55, 0.4, 0.4, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.05, 0.85, 0.1, 0, 0, 0.6, 0.7, 0, 0},
      {0.35, 0.5, 0.5, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.45, 0.5, -0.3, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
    {"npc303",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.85, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.45, 0, 1, 1, 0.1, 0, 0.2},
      {1.1, 0.5, -0.3, 0.25, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-1, -0.3, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0.5, 0.5, 0, 0, 0, 0.6, 0, 0.8}, {1.25, 0.65, -0.55, 0.35, 0, 0, 0.3, 0, 0}, {0.35, 0.2, -0.75, 0.5, 0, 0, 0, 0, 0},
      {0.35, 0.6, 0.9, 0, 0, 0.9, 0.7, 0.55, 0}, {0.55, 0.4, 0.4, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.05, 0.85, 0.1, 0, 0, 0.6, 0.7, 0, 0},
      {0.35, 0.5, 0.5, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.45, 0.5, -0.3, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
    {"npcdark",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.85, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.45, 0, 1, 1, 0.1, 0, 0.2},
      {1.1, 0.5, -0.3, 0.25, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-1, -0.3, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0.5, 0.5, 0, 0, 0, 0.6, 0, 0.8}, {1.25, 0.65, -0.55, 0.35, 0, 0, 0.3, 0, 0}, {0.35, 0.2, -0.75, 0.5, 0, 0, 0, 0, 0},
      {0.35, 0.6, 0.9, 0, 0, 0.9, 0.7, 0.55, 0}, {0.55, 0.4, 0.4, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.05, 0.85, 0.1, 0, 0, 0.6, 0.7, 0, 0},
      {0.35, 0.5, 0.5, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.45, 0.5, -0.3, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
    {"npc50c",
     {{0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0}, {1.4, 1.8, 1.1, 0.9, 0, 0, 0.85, 0, 0.35, 0, -0.3}, {2, 0.4, -1.8, 1, 0, 0, 1, -0.3, 0.45, 0, 0.3},
      {-0.7, -0.4, 0.9, 0.55, 0, 0, 0.8, -0.4, 0, 0.85, 0.1}, {1.6, 0.3, -0.7, 0, 0.1, 0.45, 1, -0.8, 0, 0.3, -0.1}, {0.5, 0.7, 0.3, 0, 0.45, 0, 1, 1, 0.1, 0, 0.2},
      {1.1, 0.5, -0.3, 0.25, 0, 0.05, 1.05, -0.35, 0, 0.25, -0.1}, {-1, -0.3, 0.2, 0.1, 0.25, 0, 1, -0.15, 0, 0.55, 0.05}, {1.5, -0.2, -0.9, 0, 0.7, 0.3, 0.95, -0.7, 0.2, 0.2, 0.35},
      {0.1, 0.6, 0.4, 0, 0.35, 0.1, 1, 0.55, 0, 0.15, 0.1}},
     {{0, 0, 0, 0, 0, 0, 0, 0, 0}, {1.3, 0.5, 0.5, 0, 0, 0, 0.6, 0, 0.8}, {1.25, 0.65, -0.5, 0.45, 0, 0.5, 0.3, 0, 0}, {0.35, 0.2, -0.75, 0.5, 0, 0, 0, 0, 0},
      {0.35, 0.6, 0.9, 0, 0, 0.9, 0.7, 0.55, 0}, {0.55, 0.4, 0.4, 0, 0, 0.4, 0.6, 0.2, 0.3}, {0, 0, -0.05, 0, 1, 0, 0, 0, 0}, {0.05, 0.85, 0.1, 0, 0, 0.6, 0.7, 0, 0},
      {0.35, 0.5, 0.5, 0, 0, 0.8, 0.7, 0.55, 0.15}, {0.45, 0.5, -0.3, 0.45, 0, 0.5, 0.65, 0.5, 0}}},
};
// "Hello, how are you? All is well": the sound and its seconds
struct Said { int v; float s; };
const Said kPhrase[] = {{6, 0.09}, {8, 0.05}, {4, 0.11}, {7, 0.07}, {5, 0.12}, {8, 0.07}, {0, 0.08}, {8, 0.05}, {1, 0.15}, {8, 0.06}, {0, 0.05}, {8, 0.05}, {5, 0.1}, {8, 0.06}, {1, 0.2}, {0, 0.45}, {7, 0.07}, {8, 0.06}, {2, 0.14}, {0, 0.05}, {8, 0.05}, {2, 0.1}, {8, 0.05}, {2, 0.11}, {9, 0.08}, {2, 0.18}, {0, 1}};
const char* const kEmotion[kFaceEmotions] = {"Calm", "Surprise", "Fear", "Anger", "Sadness", "Joy", "Worry", "Resolve", "Pain", "Smirk"};

const Life& life_of(const FaceDef& f) {
    for (const Life& l : kLife)
        if (!strcmp(l.id, f.id)) return l;
    return kLife[0];
}
float clampf(float v, float a, float b) { return std::max(a, std::min(b, v)); }

// a change goes over one frame in between, a thirtieth of a second (the game's faces: DC_FACE_TWEEN 1)
float step_in(double u) { return u * 30 < 1 ? 0.5f : 1.0f; }

void put_emotion(const Life& l, int e, float k, FacePose& p) {
    const float *a = l.emo[0], *b = l.emo[std::clamp(e, 0, kFaceEmotions - 1)];
    float q[11];
    for (int i = 0; i < 11; i++) q[i] = a[i] + (b[i] - a[i]) * k;
    for (int i = 0; i < 3; i++) p.eyes[7 + i] = q[i];
    for (int i = 0; i < 4; i++) p.eyes[3 + i] = q[3 + i];
    p.mouth[0] = clampf(p.mouth[0] + q[8], 0, 1.3f);
    p.mouth[4] = clampf(p.mouth[4] + q[9], 0, 1);
    p.mouth[2] = clampf(p.mouth[2] + q[10], -1, 1);
    p.mouth[9] = q[7];
}

}  // namespace

const char* face_emotion(int i) { return kEmotion[std::clamp(i, 0, kFaceEmotions - 1)]; }

FacePose face_pose(const FaceDef& f, float dx, float dy, float lid, float open, int emotion, float strength) {
    const Life& l = life_of(f);
    FacePose p;
    p.eyes[0] = dx;
    p.eyes[1] = dy;
    p.eyes[2] = lid;
    for (int i = 0; i < 9; i++) p.mouth[i] = l.say[0][i] + (l.say[1][i] - l.say[0][i]) * open;   // open - as in "a"
    put_emotion(l, emotion, strength, p);
    return p;
}

FacePose face_live(const FaceDef& f, double t, bool talk, int emotion, float strength) {
    const Life& l = life_of(f);
    FacePose p;
    {   // it looks about: x, y (of the span 1.25 and 0.6 of a texel), how long
        static const float kLook[][3] = {{0, 0, 1.3f}, {-1, 0, 1.1f}, {0, 0, 0.7f}, {1, 0, 1.0f}, {0.6f, -0.5f, 0.8f}, {0, 0, 0.9f}, {-0.7f, 0.4f, 0.8f}, {1, 0, 0.9f}, {-1, 0, 1.0f}};
        constexpr int n = (int)(sizeof kLook / sizeof kLook[0]);
        double all = 0;
        for (auto& q : kLook) all += q[2];
        double u = std::fmod(t, all);
        for (int i = 0; i < n; i++) {
            if (u >= kLook[i][2]) {
                u -= kLook[i][2];
                continue;
            }
            const float *a = kLook[(i + n - 1) % n], *b = kLook[i], k = step_in(u);
            p.eyes[0] = (a[0] + (b[0] - a[0]) * k) * 1.25f;
            p.eyes[1] = (a[1] + (b[1] - a[1]) * k) * 0.625f;
            break;
        }
    }
    {   // a blink: half shut for a frame, shut, half shut for a frame
        const double u = std::fmod(t + 1.2, 3.7), fr = 1 / 30.0, th = fr + 0.067;
        p.eyes[2] = u < fr ? 0.5f : u < th ? 1.0f : u < th + fr ? 0.5f : 0.0f;
    }
    for (int i = 0; i < 9; i++) p.mouth[i] = l.say[0][i];
    if (talk) {
        double all = 0;
        for (auto& q : kPhrase) all += q.s;
        double u = std::fmod(t, all);
        constexpr int n = (int)(sizeof kPhrase / sizeof kPhrase[0]);
        for (int i = 0; i < n; i++) {
            if (u >= kPhrase[i].s) {
                u -= kPhrase[i].s;
                continue;
            }
            const float *a = l.say[kPhrase[(i + n - 1) % n].v], *b = l.say[kPhrase[i].v], k = step_in(u);
            for (int c = 0; c < 9; c++) p.mouth[c] = a[c] + (b[c] - a[c]) * k;
            break;
        }
    }
    put_emotion(l, emotion, strength, p);
    return p;
}

// ---------------------------------------------------------------- the frames
struct FacePlayer::Rig {
    uint64_t key = 0;
    bool ok = false;
    double ms = 0;
    std::shared_ptr<const FacePicture> pic;   // kept while the frames are made of it
#ifdef DCME_FACEHD
    FaceHd hd;
#endif
};

bool FacePlayer::can() {
#ifdef DCME_FACEHD
    return true;
#else
    return false;
#endif
}

FacePlayer::~FacePlayer() { stop(); }

void FacePlayer::stop() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    if (builder_.joinable()) builder_.join();
    if (framer_.joinable()) framer_.join();
    quit_ = false;
    want_ = have_ = 0;
    rig_.reset();
    src_ = FaceSource();
    out_ = Frame();
    fresh_ = false;
}

void FacePlayer::set(uint64_t key, const FaceSource& src, const FaceShape& shape) {
    if (!can() || !src.crop || !key || key == want_) return;
    {
        std::lock_guard<std::mutex> lk(mu_);
        src_ = src;
        shape_ = shape;
        want_ = key;
        if (!builder_.joinable()) {
            builder_ = std::thread([this] { build_loop(); });
            framer_ = std::thread([this] { frame_loop(); });
        }
    }
    cv_.notify_all();
}

void FacePlayer::pose(const FacePose& p) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (p == pose_) return;
        pose_ = p;
        pose_n_++;
    }
    cv_.notify_all();
}

bool FacePlayer::take(Frame& f) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!fresh_) return false;
    std::swap(f, out_);
    fresh_ = false;
    return true;
}

// the picture as it is on the disk, else the game's own pixels
static std::shared_ptr<const FacePicture> read_picture(const FaceSource& s) {
    auto p = std::make_shared<FacePicture>();
    const TexCrop& c = *s.crop;
    if (s.file.empty()) {
        p->w = c.w();
        p->h = c.h();
        p->rgba.resize(c.rgba.size() * 4);
        if (!c.rgba.empty()) memcpy(p->rgba.data(), c.rgba.data(), p->rgba.size());
    } else {
        Bytes b;
        int n = 0;
        if (!read_file(s.file, b) || b.empty()) return nullptr;
        unsigned char* px = stbi_load_from_memory(b.data(), (int)b.size(), &p->w, &p->h, &n, 4);
        if (!px) return nullptr;
        p->rgba.assign(px, px + (size_t)p->w * (size_t)p->h * 4);
        stbi_image_free(px);
    }
    if (p->w <= 0 || p->h <= 0 || p->rgba.size() != (size_t)p->w * (size_t)p->h * 4) return nullptr;
    p->ox = s.u0 - c.u0;
    p->oy = s.v0 - c.v0;
    p->sx = (double)p->w / c.w();
    p->sy = (double)p->h / c.h();
    return p;
}

void FacePlayer::build_loop() {
    std::unique_lock<std::mutex> lk(mu_);
    std::shared_ptr<const FacePicture> pic;
    uint64_t pic_id = 0;
    while (!quit_) {
        if (want_ == have_) {
            cv_.wait(lk);
            continue;
        }
        const uint64_t key = want_;
        const FaceSource src = src_;
        const FaceShape shape = shape_;
        lk.unlock();
        if (!pic || src.id != pic_id) {
            pic = read_picture(src);
            pic_id = src.id;
        }
        auto r = std::make_shared<Rig>();
        r->key = key;
        r->pic = pic;
        const auto t0 = std::chrono::steady_clock::now();
#ifdef DCME_FACEHD
        if (pic) {
            FhShape s;
            s.w = src.w;
            s.h = src.h;
            std::vector<FhCurve>* const to[kFaceParts] = {&s.iris, &s.open, &s.lash, &s.brow, &s.hair, &s.mouth, &s.lipline};
            for (int i = 0; i < kFaceParts; i++)
                for (const FaceLine& l : shape.part[i]) {
                    FhCurve q;
                    for (const FacePt& p : l) q.push_back({p.x, p.y, p.corner});
                    to[i]->push_back(std::move(q));
                }
            s.ax = shape.ax;
            s.ay = shape.ay;
            s.aa = shape.aa;
            FhPicture p;
            p.rgba = pic->rgba.data();
            p.w = pic->w;
            p.h = pic->h;
            p.ox = pic->ox;
            p.oy = pic->oy;
            p.sx = pic->sx;
            p.sy = pic->sy;
            r->ok = r->hd.build(s, p);
        }
#endif
        r->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        lk.lock();
        rig_ = r;
        have_ = key;
        cv_.notify_all();
    }
}

void FacePlayer::frame_loop() {
    std::unique_lock<std::mutex> lk(mu_);
    std::shared_ptr<const Rig> done;
    uint64_t done_n = 0;
    while (!quit_) {
        if (!rig_ || (rig_ == done && pose_n_ == done_n)) {
            cv_.wait(lk);
            continue;
        }
        const std::shared_ptr<const Rig> r = rig_;
        const FacePose p = pose_;
        const uint64_t n = pose_n_;
        lk.unlock();
        Frame f;
        f.key = r->key;
        f.pic = r->pic;
        f.ok = r->ok;
        f.built_ms = r->ms;
        const auto t0 = std::chrono::steady_clock::now();
#ifdef DCME_FACEHD
        if (r->ok) {
            const FhRect a = r->hd.eyes_rect(), b = r->hd.mouth_rect();
            f.eyes = {a.x, a.y, a.w, a.h};
            f.mouth = {b.x, b.y, b.w, b.h};
            if (a.w > 0 && a.h > 0) {
                const FhEyes e{p.eyes[0], p.eyes[1], p.eyes[2], p.eyes[3], p.eyes[4], p.eyes[5], p.eyes[6], p.eyes[7], p.eyes[8], p.eyes[9]};
                f.e.resize((size_t)a.w * a.h * 4);
                r->hd.eyes(e, f.e.data());
            }
            if (b.w > 0 && b.h > 0) {
                const FhMouth m{p.mouth[0], p.mouth[1], p.mouth[2], p.mouth[3], p.mouth[4], p.mouth[5], p.mouth[6], p.mouth[7], p.mouth[8], p.mouth[9]};
                f.m.resize((size_t)b.w * b.h * 4);
                r->hd.mouth(m, f.m.data());
            }
        }
#endif
        f.frame_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        lk.lock();
        done = r;
        done_n = n;
        std::swap(out_, f);
        fresh_ = true;
    }
}

}  // namespace dc
