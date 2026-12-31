// The contours of the animated faces (faces.h): out with the model, the changed ones into textures\index.txt
#include "faces.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
#include <set>

#include "../deps/stb/stb_image.h"
#include "convert_out.h"   // rel_to
#include "export_log.h"

namespace dc {

namespace {

// out of the face app's rigs (r56\s191_iface_discs\scripts\gen_faces.py)
const FaceDef kFaces[] = {
    {"regina", 127, 0, 123, 116, 4, {0x07BCBED53582293Eull, 0x9CEE9F3292267325ull, 0x88024035FFAF7E72ull, 0xED0FFA31B23B52B3ull},
     90.5, 73.088, 0,
     R"J({"iris":[{"p":[[80.787,73.731,0],[79.697,76.363,0],[77.064,77.453,0],[74.432,76.363,0],[73.341,73.731,0],[73.59,71.354,0],[77.064,70.008,0],[79.697,71.098,0]]},{"p":[[100.213,73.731,0],[101.303,76.363,0],[103.936,77.453,0],[106.568,76.363,0],[107.659,73.731,0],[107.41,71.354,0],[103.936,70.008,0],[101.303,71.098,0]]}])J"
     R"J(,"open":[{"p":[[69.11,73.182,0],[72.788,69.934,0],[79.096,70.145,0],[84.104,75.193,0],[83.921,76.656,0],[81.453,77.57,0],[76.881,78.668,0],[70.207,76.29,0]]},{"p":[[111.89,73.182,0],[108.212,69.934,0],[101.904,70.145,0],[96.896,75.193,0],[97.079,76.656,0],[99.547,77.57,0],[104.119,78.668,0],[110.793,76.29,0]]}])J"
     R"J(,"lash":[{"p":[[68.914,73.443,0],[72.472,70.881,0],[77.834,70.46,0],[83.827,75.507,0]]},{"p":[[112.086,73.443,0],[108.528,70.881,0],[103.166,70.46,0],[97.173,75.507,0]]}])J"
     R"J(,"brow":[{"p":[[69.108,63.942,0],[74.89,66.149,0],[85.089,69.724,0],[86.666,67.411,0],[77.834,63.626,0]]},{"p":[[111.892,63.942,0],[106.11,66.149,0],[95.911,69.724,0],[94.334,67.411,0],[103.166,63.626,0]]}])J"
     R"J(,"hair":[{"p":[[58.173,90.647,0],[69.351,101.025,0],[69.562,99.133,0],[73.839,100.635,0],[70.298,94.507,0],[74.608,97.03,0],[67.774,82.416,0],[66.197,69.904,0],[67.669,70.956,0],[67.846,60.367,0],[71.947,51.43,0],[76.468,59.421,0],[83.196,64.152,0],[90.136,70.355,0],[90.766,66.36,0],[86.666,58.579,0],[90.556,63.1,0],[88.559,57.528,0],[87.087,52.797,0],[87.402,49.012,0],[89.189,54.374,0],[92.028,59.631,0],[92.659,56.161,0],[91.818,44.28,0],[96.339,43.439,0],[104.54,46.383,0],[111.479,56.266,0],[114.002,66.885,0],[113.687,74.35,0],[111.163,82.236,0],[103.528,96.723,0],[109.199,93.56,0],[107.971,96.723,0],[115.341,96.566,0],[120.836,89.385,0],[121.467,57.107,0],[108.745,39.024,0],[99.808,35.554,0],[95.182,37.657,0],[90.661,32.925,0],[80.988,27.669,0],[72.472,28.93,0],[69.108,34.608,0],[66.164,35.869,0],[61.748,48.171,0],[55.335,48.696,0],[54.178,62.995,0],[55.545,71.932,0],[50.288,72.668,0]]}])J"
     R"J(,"mouth":[{"p":[[79.775,100.639,0],[85.376,97.684,0],[88.576,97.41,0],[89.496,98.221,0],[90.5,98.463,0],[91.504,98.221,0],[92.424,97.41,0],[95.624,97.684,0],[101.225,100.639,0],[98.202,103.057,0],[93.97,105.355,0],[90.5,105.821,0],[87.03,105.355,0],[82.798,103.057,0]]}])J"
     R"J(,"lipline":[{"p":[[82.919,100.76,0],[86.304,100.76,0],[90.5,100.76,0],[94.696,100.76,0],[98.081,100.76,0]]}])J"
     R"J(})J"},
    {"gail", 6, 0, 100, 100, 3, {0x587D39AEC9154647ull, 0xAC91FCD5FFB542E7ull, 0x6E533C631DCC71E8ull},
     25.624, 53.931, 0,
     R"J({"iris":[{"p":[[15.411,53.163,0],[14.565,55.204,0],[12.524,56.05,0],[10.483,55.204,0],[9.638,53.163,0],[10.483,51.122,0],[12.524,50.277,0],[14.565,51.122,0]]},{"p":[[35.838,53.163,0],[36.683,55.204,0],[38.724,56.05,0],[40.765,55.204,0],[41.611,53.163,0],[40.765,51.122,0],[38.724,50.277,0],[36.683,51.122,0]]}])J"
     R"J(,"open":[{"p":[[5.588,53.232,0],[12.801,52.955,0],[16.477,53.718,0],[18.281,55.591,0],[15.09,56.839,0],[9.195,56.77,0]]},{"p":[[45.66,53.232,0],[38.447,52.955,0],[34.771,53.718,0],[32.968,55.591,0],[36.158,56.839,0],[42.054,56.77,0]]}])J"
     R"J(,"lash":[{"p":[[5.38,52.955,0],[8.848,52.4,0],[14.535,52.678,0],[18.281,54.966,0]]},{"p":[[45.868,52.955,0],[42.4,52.4,0],[36.713,52.678,0],[32.968,54.966,0]]}])J"
     R"J(,"brow":[{"p":[[3.369,47.406,0],[6.213,49.834,0],[13.911,50.458,0],[19.807,51.845,0],[20.639,51.29,0],[15.853,47.476,0]]},{"p":[[47.88,47.406,0],[45.036,49.834,0],[37.337,50.458,0],[31.442,51.845,0],[30.61,51.29,0],[35.395,47.476,0]]}])J"
     R"J(,"mouth":[{"p":[[12.521,82.327,0],[19.11,78.582,0],[23.688,79.275,0],[25.624,79.414,0],[28.335,79.137,0],[31.386,78.304,0],[38.461,82.188,0],[37.906,83.159,0],[34.022,84.2,0],[31.178,86.419,0],[25.624,86.835,0],[19.665,86.488,0],[16.96,83.922,0],[12.868,83.229,0]]}])J"
     R"J(,"lipline":[{"p":[[15.295,82.188,0],[20.705,81.911,0],[25.624,82.05,0],[30.277,81.841,0],[35.825,82.188,0]]}])J"
     R"J(})J"},
    {"rick", 7, 1, 121, 104, 1, {0x9C731114DEF5E5DBull},
     24.905, 61, 0,
     R"J({"iris":[{"p":[[15.666,60.254,0],[14.754,62.455,0],[12.552,63.367,0],[10.351,62.455,0],[9.439,60.254,0],[10.351,58.052,0],[12.552,57.14,0],[14.754,58.052,0]]},{"p":[[34.143,60.254,0],[35.055,62.455,0],[37.257,63.367,0],[39.458,62.455,0],[40.37,60.254,0],[39.458,58.052,0],[37.257,57.14,0],[35.055,58.052,0]]}])J"
     R"J(,"open":[{"p":[[5.979,60.133,0],[8.813,58.505,0],[13.819,58.505,0],[17.558,62.244,0],[14.603,64.114,0],[9.778,64.114,0]]},{"p":[[43.831,60.133,0],[40.996,58.505,0],[35.99,58.505,0],[32.251,62.244,0],[35.206,64.114,0],[40.031,64.114,0]]}])J"
     R"J(,"lash":[{"p":[[4.712,59.289,0],[9.658,58.324,0],[14,58.806,0],[17.8,61.58,0]]},{"p":[[45.097,59.289,0],[40.152,58.324,0],[35.809,58.806,0],[32.01,61.58,0]]}])J"
     R"J(,"brow":[{"p":[[1.636,50.001,0],[5.828,53.7,0],[15.116,55.932,0],[19.887,57.962,0],[21.237,56.394,0],[13.638,50.966,0],[8.15,49.82,0]]},{"p":[[48.173,50.001,0],[43.982,53.7,0],[34.694,55.932,0],[29.922,57.962,0],[28.572,56.394,0],[36.171,50.966,0],[41.659,49.82,0]]}])J"
     R"J(,"mouth":[{"p":[[11.557,86.268,0],[21.75,84.278,0],[24.905,84.519,0],[28.06,84.278,0],[38.252,86.268,0],[38.154,87.414,0],[35.116,89.284,0],[30.857,91.455,0],[24.905,92.239,0],[18.953,91.455,0],[14.693,89.284,0],[11.655,87.414,0]]}])J"
     R"J(,"lipline":[{"p":[[14.814,87.716,0],[21.689,87.293,0],[24.905,87.897,0],[28.12,87.293,0],[34.995,87.716,0]]}])J"
     R"J(})J"},
    {"kirk", 0, 2, 127, 125, 1, {0xBD548E98D1102F47ull},
     32.496, 71.945, 0,
     R"J({"iris":[{"p":[[21.063,72.678,0],[20.168,74.84,0],[18.005,75.736,0],[15.843,74.84,0],[14.948,72.678,0],[15.843,70.516,0],[18.005,69.621,0],[20.168,70.516,0]]},{"p":[[43.929,72.678,0],[44.824,74.84,0],[46.986,75.736,0],[49.149,74.84,0],[50.044,72.678,0],[49.149,70.516,0],[46.986,69.621,0],[44.824,70.516,0]]}])J"
     R"J(,"open":[{"p":[[11.201,73.349,0],[15.37,70.953,0],[20.641,71.241,0],[24.522,75.074,0],[23.995,75.985,0],[21.12,76.224,0],[18.389,77.278,0],[13.98,76.128,0]]},{"p":[[53.791,73.349,0],[49.622,70.953,0],[44.351,71.241,0],[40.47,75.074,0],[40.997,75.985,0],[43.872,76.224,0],[46.603,77.278,0],[51.011,76.128,0]]}])J"
     R"J(,"lash":[{"p":[[10.125,73.316,0],[14.352,70.838,0],[19.453,70.692,0],[24.846,74.627,0]]},{"p":[[54.867,73.316,0],[50.64,70.838,0],[45.539,70.692,0],[40.146,74.627,0]]}])J"
     R"J(,"brow":[{"p":[[25.939,72.222,0],[24.335,67.704,0],[15.442,64.862,0],[5.603,66.319,0],[15.66,67.923,0]]},{"p":[[39.053,72.222,0],[40.656,67.704,0],[49.55,64.862,0],[59.388,66.319,0],[49.332,67.923,0]]}])J"
     R"J(,"mouth":[{"p":[[19.726,103.454,0],[28.091,100.603,0],[32.496,100.92,0],[36.901,100.603,0],[45.266,103.454,0],[45.203,104.468,0],[41.147,106.306,0],[37.028,109.474,0],[32.496,110.045,0],[27.964,109.474,0],[23.845,106.306,0],[19.789,104.468,0]]}])J"
     R"J(,"lipline":[{"p":[[23.213,103.898,0],[29.168,103.771,0],[32.496,104.278,0],[35.824,103.771,0],[41.654,103.961,0]]}])J"
     R"J(})J"},
    {"npc202", 4, 0, 124, 124, 1, {0xB764E425F5214333ull},
     28.07, 73, 0,
     R"J({"iris":[{"p":[[16.59,73.287,0],[15.831,75.118,0],[14,75.877,0],[12.169,75.118,0],[11.411,73.287,0],[12.169,71.456,0],[14,70.698,0],[15.831,71.456,0]]},{"p":[[39.551,73.287,0],[40.309,75.118,0],[42.14,75.877,0],[43.971,75.118,0],[44.729,73.287,0],[43.971,71.456,0],[42.14,70.698,0],[40.309,71.456,0]]}])J"
     R"J(,"open":[{"p":[[5.695,73.569,0],[11.328,72.442,0],[16.68,72.555,0],[20.084,74.583,0],[16.028,75.371,0],[10.483,75.146,0]]},{"p":[[50.445,73.569,0],[44.812,72.442,0],[39.461,72.555,0],[36.057,74.583,0],[40.112,75.371,0],[45.657,75.146,0]]}])J"
     R"J(,"lash":[{"p":[[5.382,73.513,0],[11.071,72.217,0],[16.704,72.386,0],[20.253,74.132,0]]},{"p":[[50.758,73.513,0],[45.069,72.217,0],[39.436,72.386,0],[35.888,74.132,0]]}])J"
     R"J(,"brow":[{"p":[[2.823,67.711,0],[11.353,70.414,0],[21.379,71.428,0],[21.468,68.33,0],[13.976,67.485,0],[8.118,66.528,0]]},{"p":[[53.318,67.711,0],[44.788,70.414,0],[34.761,71.428,0],[34.673,68.33,0],[42.165,67.485,0],[48.023,66.528,0]]}])J"
     R"J(,"mouth":[{"p":[[16.273,104.772,0],[22.413,101.73,0],[28.07,101.955,0],[33.728,101.73,0],[39.868,104.772,0],[41.001,106.856,0],[37.509,108.433,0],[33.397,111.362,0],[28.07,112.32,0],[22.744,111.362,0],[18.632,108.433,0],[15.139,106.856,0]]}])J"
     R"J(,"lipline":[{"p":[[17.843,105.842,0],[23.645,105.279,0],[28.07,105.673,0],[32.263,105.11,0],[38.178,105.786,0]]}])J"
     R"J(})J"},
    {"npc303", 4, 0, 124, 124, 1, {0x0450C30AFC1FA12Eull},
     28.014, 74.014, 0,
     R"J({"iris":[{"p":[[15.39,74.062,0],[14.688,75.756,0],[12.994,76.458,0],[11.299,75.756,0],[10.597,74.062,0],[11.299,72.367,0],[12.994,71.665,0],[14.688,72.367,0]]},{"p":[[40.638,74.062,0],[41.34,75.756,0],[43.034,76.458,0],[44.729,75.756,0],[45.431,74.062,0],[44.729,72.367,0],[43.034,71.665,0],[41.34,72.367,0]]}])J"
     R"J(,"open":[{"p":[[6.243,74.547,0],[8.903,73.168,0],[14.913,72.675,0],[19.149,74.744,0],[15.701,76.222,0],[9.002,76.025,0]]},{"p":[[49.785,74.547,0],[47.125,73.168,0],[41.115,72.675,0],[36.879,74.744,0],[40.327,76.222,0],[47.026,76.025,0]]}])J"
     R"J(,"lash":[{"p":[[6.637,73.956,0],[11.662,72.379,0],[15.307,72.576,0],[18.854,74.448,0]]},{"p":[[49.391,73.956,0],[44.366,72.379,0],[40.721,72.576,0],[37.174,74.448,0]]}])J"
     R"J(,"brow":[{"p":[[2.696,69.128,0],[10.578,70.705,0],[21.908,72.084,0],[24.272,68.833,0],[14.42,67.355,0],[5.751,66.468,0]]},{"p":[[53.331,69.128,0],[45.45,70.705,0],[34.12,72.084,0],[31.756,68.833,0],[41.608,67.355,0],[50.277,66.468,0]]}])J"
     R"J(,"mouth":[{"p":[[16.739,105.162,0],[23.079,102.163,0],[26.267,101.992,0],[28.014,102.506,0],[29.761,101.992,0],[32.949,102.163,0],[39.289,105.162,0],[39.441,106.961,0],[36.462,109.017,0],[33.12,111.415,0],[28.014,112.272,0],[22.907,111.415,0],[18.557,108.331,0],[16.586,106.961,0]]}])J"
     R"J(,"lipline":[{"p":[[19.481,106.104,0],[24.278,105.761,0],[28.014,106.018,0],[31.75,105.761,0],[36.547,106.104,0]]}])J"
     R"J(})J"},
    {"npcdark", 0, 1, 126, 123, 1, {0x73A0AAE2C4E9CFFAull},
     34, 73, 0,
     R"J({"iris":[{"p":[[23.444,73.717,0],[22.403,76.231,0],[19.889,77.272,0],[17.375,76.231,0],[16.334,73.717,0],[17.375,71.203,0],[19.889,70.162,0],[22.403,71.203,0]]},{"p":[[44.556,73.717,0],[45.597,76.231,0],[48.111,77.272,0],[50.625,76.231,0],[51.666,73.717,0],[50.625,71.203,0],[48.111,70.162,0],[45.597,71.203,0]]}])J"
     R"J(,"open":[{"p":[[11.171,74.607,0],[16.42,72.472,0],[21.757,72.472,0],[25.672,75.674,0],[23.626,76.03,0],[21.757,76.742,0],[15.708,76.653,0]]},{"p":[[56.829,74.607,0],[51.58,72.472,0],[46.243,72.472,0],[42.328,75.674,0],[44.374,76.03,0],[46.243,76.742,0],[52.292,76.653,0]]}])J"
     R"J(,"lash":[{"p":[[11.438,73.539,0],[17.042,72.116,0],[22.024,72.472,0],[25.405,74.607,0]]},{"p":[[56.562,73.539,0],[50.958,72.116,0],[45.976,72.472,0],[42.595,74.607,0]]}])J"
     R"J(,"brow":[{"p":[[8.68,65.176,0],[10.281,66.422,0],[18.021,67.312,0],[24.96,70.781,0],[30.031,70.247,0],[30.565,67.756,0],[25.405,66.511,0],[19.978,62.33,0],[10.993,62.33,0],[7.167,63.575,0]]},{"p":[[59.32,65.176,0],[57.719,66.422,0],[49.979,67.312,0],[43.04,70.781,0],[37.969,70.247,0],[37.435,67.756,0],[42.595,66.511,0],[48.022,62.33,0],[57.007,62.33,0],[60.833,63.575,0]]}])J"
     R"J(,"mouth":[{"p":[[21.845,105.112,0],[29.891,101.863,0],[34,101.94,0],[38.109,101.863,0],[46.155,105.112,0],[45.923,106.582,0],[41.977,108.516,0],[38.496,110.604,0],[34,111.301,0],[29.504,110.604,0],[25.422,107.433,0],[22.077,106.582,0]]}])J"
     R"J(,"lipline":[{"p":[[23.798,105.653,0],[30.296,105.421,0],[34,105.731,0],[37.955,105.421,0],[43.989,105.576,0]]}])J"
     R"J(})J"},
    {"npc50c", 0, 1, 126, 127, 1, {0xBB6585B0D348EB65ull},
     31.6, 76, 0,
     R"J({"iris":[])J"
     R"J(,"lash":[{"p":[[9.758,78.383,0],[15.57,78.974,0],[21.481,78.678,0],[24.536,77.496,0]]},{"p":[[53.442,78.383,0],[47.629,78.974,0],[41.718,78.678,0],[38.664,77.496,0]]}])J"
     R"J(,"brow":[{"p":[[9.758,69.122,0],[14.428,71.191,0],[21.876,71.486,0],[26.21,72.57,0],[27.787,69.221,0],[24.24,67.644,0],[10.053,67.25,0]]},{"p":[[53.442,69.122,0],[48.771,71.191,0],[41.324,71.486,0],[36.989,72.57,0],[35.413,69.221,0],[38.959,67.644,0],[53.146,67.25,0]]}])J"
     R"J(,"mouth":[{"p":[[19.275,105.021,0],[27.32,101.818,0],[31.6,102.19,0],[35.879,101.818,0],[43.925,105.021,0],[42.062,106.138,0],[36.326,109.863,0],[31.6,110.608,0],[26.873,109.863,0],[21.137,106.138,0]]}])J"
     R"J(,"lipline":[{"p":[[23.148,105.244,0],[27.461,105.319,0],[31.6,105.915,0],[35.738,105.319,0],[40.208,105.319,0]]}])J"
     R"J(})J", true},
};

bool num(const json& j, double lim = 4096) { return j.is_number() && std::fabs(j.get<double>()) <= lim; }
double corner_of(const json& p) { return p.size() > 2 && p[2].is_number() ? (p[2].get<double>() != 0) : 0; }

// what is wrong with a costume's contours (empty: they are read)
std::string bad_shapes(const json& c) {
    if (!c.is_object()) return "not a list of parts";
    for (auto it = c.begin(); it != c.end(); ++it) {
        const int part = face_part_of(it.key());
        const FacePart* t = part < 0 ? nullptr : &kFacePart[part];
        if (!t) return "no part named " + it.key() + " (iris, open, lash, brow, hair, mouth, lipline)";
        if (!it->is_array()) return it.key() + ": not a list of contours";
        for (size_t k = 0; k < it->size(); k++) {
            const json& q = (*it)[k];
            const size_t least = t->line ? 2 : 3;
            if (!q.is_object() || !q.contains("p") || !q["p"].is_array() || q["p"].size() < least)
                return strfmt("%s %d: a contour is {\"p\": [points]}, %d points or more", t->id, (int)k, (int)least);
            for (const json& p : q["p"])
                if (!p.is_array() || p.size() < 2 || !num(p[0]) || !num(p[1])) return strfmt("%s %d: a point is [x, y, corner]", t->id, (int)k);
        }
    }
    return std::string();
}

FaceShape shape_of(const json& c, double ax, double ay, double aa) {   // of what bad_shapes has found nothing wrong with
    FaceShape s;
    s.ax = ax;
    s.ay = ay;
    s.aa = aa;
    for (int i = 0; i < kFaceParts; i++) {
        if (!c.contains(kFacePart[i].id)) continue;
        for (const json& q : c[kFacePart[i].id]) {
            FaceLine l;
            for (const json& p : q["p"]) l.push_back({p[0].get<double>(), p[1].get<double>(), corner_of(p) != 0});
            s.part[i].push_back(std::move(l));
        }
    }
    return s;
}

std::string dec3(double v) {
    std::string s = strfmt("%.3f", v);
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s == "-0" ? "0" : s;
}

}  // namespace

// the file: a contour a line, a point [x, y, corner]
std::string face_text(const FaceDef& f, const std::string& model, const std::map<int, FaceShape>& costumes, const std::string& texture) {
    std::string t = "{\n \"about\": [\n"
                    "  \"Where the eyes, the brows and the mouth are on the face: Dino Crisis ME moves them by these contours\",\n"
                    "  \"A point: [x, y, corner] in texels of the window u0, v0, w, h of the texture; corner 1 - sharp, 0 - smooth. " +
                    strfmt("face_%s.png shows them, numbered as here\",\n", f.id) +
                    "  \"iris - the dark of the eyes; open - the opening between the lids; lash - a line, the upper lashes; brow; hair - strands over the brows; "
                    "mouth - the lips; lipline - a line, where the lips meet\",\n"
                    "  \"The same for a picture of any size. Changed: drop this file on the studio's window, or put it into your mod, characters\\\\" + model + "\"\n ],\n";
    t += strfmt(" \"version\": 2,\n \"id\": \"%s\",\n \"texture\": \"%s\",\n \"u0\": %d, \"v0\": %d, \"w\": %d, \"h\": %d,\n", f.id, texture.c_str(), f.u0, f.v0, f.w, f.h);
    const FaceShape none, &x = costumes.empty() ? none : costumes.begin()->second;
    t += " \"axis\": {\"x\": " + dec3(x.ax) + ", \"y\": " + dec3(x.ay) + ", \"a\": " + dec3(x.aa) + ", \"on\": true},\n \"costumes\": {\n";
    size_t n = 0;
    for (auto& kv : costumes) {
        t += strfmt("  \"%d\": {\n", kv.first);
        bool first = true;
        for (int i = 0; i < kFaceParts; i++) {
            const auto& cs = kv.second.part[i];
            if (cs.empty() && i) continue;   // the face has none of it (of the iris it says so: the woman of ST50C)
            t += std::string(first ? "" : ",\n") + "   \"" + kFacePart[i].id + "\": [";
            first = false;
            for (size_t k = 0; k < cs.size(); k++) {
                t += std::string(k ? "," : "") + "\n    {\"p\": [";
                for (size_t p = 0; p < cs[k].size(); p++)
                    t += std::string(p ? ", [" : "[") + dec3(cs[k][p].x) + ", " + dec3(cs[k][p].y) + ", " + (cs[k][p].corner ? "1" : "0") + "]";
                t += "]}";
            }
            t += cs.empty() ? "]" : "\n   ]";
        }
        t += ++n < costumes.size() ? "\n  },\n" : "\n  }\n";
    }
    return t + " }\n}\n";
}

namespace {

// ---------------------------------------------------------------- the picture: the face large, the contours, the points' numbers
struct Paper {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
    Paper(int W, int H, uint32_t rgb) : w(W), h(H), px((size_t)W * H, bytes(rgb)) {}
    static uint32_t bytes(uint32_t rgb) { return 0xFF000000u | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF); }
    void put(int x, int y, uint32_t rgb, int a = 255) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        uint32_t& d = px[(size_t)y * w + x];
        const uint32_t s = bytes(rgb);
        uint32_t o = 0xFF000000u;
        for (int k = 0; k < 24; k += 8) o |= ((((s >> k) & 255u) * (uint32_t)a + ((d >> k) & 255u) * (uint32_t)(255 - a)) / 255u) << k;
        d = o;
    }
    void box(int x, int y, int W, int H, uint32_t rgb, int a = 255) {
        for (int j = 0; j < H; j++)
            for (int i = 0; i < W; i++) put(x + i, y + j, rgb, a);
    }
    void line(double x0, double y0, double x1, double y1, int t, uint32_t rgb) {
        const int n = std::max(1, (int)std::ceil(std::max(std::fabs(x1 - x0), std::fabs(y1 - y0))));
        for (int i = 0; i <= n; i++) box((int)std::lround(x0 + (x1 - x0) * i / n) - t / 2, (int)std::lround(y0 + (y1 - y0) * i / n) - t / 2, t, t, rgb);
    }
    // letters of 3 x 5 dots: a digit a row, its bits the dots
    int text(int x, int y, const std::string& s, int z, uint32_t rgb) {
        static const char* const abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,:/-_()[];";
        static const char* const dots[] = {"25755", "65656", "34443", "65556", "74647", "74644", "34553", "55755", "72227", "11152", "55655", "44447",
                                           "57755", "65555", "25552", "65644", "25563", "65655", "34216", "72222", "55557", "55552", "55775", "55255",
                                           "55222", "71247", "75557", "26227", "71747", "71317", "55711", "74717", "74757", "71122", "75757", "75717",
                                           "00002", "00024", "02020", "11244", "00700", "00007", "12221", "42224", "64446", "31113", "02024"};
        for (char c : s) {
            const char* at = strchr(abc, toupper((unsigned char)c));
            if (c != ' ' && at)
                for (int pass = 0; pass < 2; pass++)   // a dark edge first
                    for (int r = 0; r < 5; r++)
                        for (int b = 0; b < 3; b++)
                            if ((dots[at - abc][r] - '0') >> (2 - b) & 1) {
                                if (pass) box(x + b * z, y + r * z, z, z, rgb);
                                else box(x + b * z - 1, y + r * z - 1, z + 2, z + 2, 0x101010);
                            }
            x += 4 * z;
        }
        return x;
    }
};

// png - the model's texture in the export folder (the game's, or yours of any size), c - its window
bool draw_face(const fs::path& out, const FaceDef& f, int costume, const FaceShape& shape, const fs::path& png, const TexCrop& c) {
    const int Z = 12, L = 40, T = 26, W = L + f.w * Z + 28, H = T + f.h * Z + 84;
    int pw = 0, ph = 0, n = 0;
    unsigned char* own = stbi_load(path_u8(png).c_str(), &pw, &ph, &n, 4);
    const uint8_t* src = own ? own : (const uint8_t*)c.rgba.data();
    if (!own) {
        pw = c.w();
        ph = c.h();
    }
    Paper p(W, H, 0x202428);
    for (int y = 0; y < f.h * Z; y++)
        for (int x = 0; x < f.w * Z; x++) {
            const double u = (f.u0 - c.u0 + (x + 0.5) / Z) / c.w(), v = (f.v0 - c.v0 + (y + 0.5) / Z) / c.h();
            const uint8_t* q = src + 4 * ((size_t)std::clamp((int)(v * ph), 0, ph - 1) * pw + std::clamp((int)(u * pw), 0, pw - 1));
            p.put(L + x, T + y, (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2]);
        }
    if (own) stbi_image_free(own);
    for (int k = 0; k <= f.w; k += 10) {   // the texels
        p.box(L + k * Z, T, 1, f.h * Z, 0xFFFFFF, 48);
        p.text(L + k * Z - 4, 8, strfmt("%d", k), 2, 0xB0B8C0);
    }
    for (int k = 0; k <= f.h; k += 10) {
        p.box(L, T + k * Z, f.w * Z, 1, 0xFFFFFF, 48);
        p.text(6, T + k * Z - 5, strfmt("%d", k), 2, 0xB0B8C0);
    }
    for (int pass = 0; pass < 2; pass++)   // every curve, then every point over them
        for (int part = 0; part < kFaceParts; part++) {
            const FacePart& t = kFacePart[part];
            const auto& cs = shape.part[part];
            for (size_t k = 0; k < cs.size(); k++) {
                const FaceLine& P = cs[k];
                if (!pass) {
                    const auto q = face_curve(P, !t.line);
                    for (size_t i = 1; i < q.size(); i++) p.line(L + q[i - 1][0] * Z, T + q[i - 1][1] * Z, L + q[i][0] * Z, T + q[i][1] * Z, 2, t.rgb);
                    continue;
                }
                for (size_t i = 0; i < P.size(); i++) {
                    const int x = L + (int)std::lround(P[i].x * Z), y = T + (int)std::lround(P[i].y * Z);
                    p.box(x - 4, y - 4, 8, 8, 0x101010);
                    p.box(x - 3, y - 3, 6, 6, t.rgb);
                    p.text(x + 6, y - 11, i ? strfmt("%d", (int)i) : strfmt("%d/0", (int)k), 2, t.rgb);
                }
            }
        }
    int x = L, y = T + f.h * Z + 12;
    for (int part = 0; part < kFaceParts; part++) {
        const FacePart& t = kFacePart[part];
        if (shape.part[part].empty()) continue;
        p.box(x, y - 1, 12, 12, t.rgb);
        x = p.text(x + 18, y, t.id, 2, t.rgb) + 18;
    }
    p.text(L, y + 22, strfmt("face_%s.json, costume %d: points in texels of this window, numbered as in their lists; 1/0 - contour 1, point 0", f.id, costume), 2, 0xD0D8E0);
    p.text(L, y + 42, "your points, your picture of this texture: export the model again, they show here", 2, 0xD0D8E0);
    return write_png(out, W, H, p.px.data());
}

// the textures of a model in every place of it (a file and its part, once each)
std::vector<std::pair<const DiscFile*, int>> paints_of(const LibActor& a) {
    std::vector<std::pair<const DiscFile*, int>> v;
    if (a.nbones != 15) return v;   // people
    for (const LibTex& t : a.tex)
        if (t.f && std::find(v.begin(), v.end(), std::make_pair(t.f, t.part)) == v.end()) v.push_back({t.f, t.part});
    return v;
}
struct Worn { const FaceDef* def; int costume; TexCrop crop; const DiscFile* f; int part, k; };   // f, part, k: the texture k of the file's part
std::vector<Worn> worn_by(Disc& d, const LibActor& a) {
    std::vector<Worn> o;
    for (const auto& pl : paints_of(a)) {
        FileContent c;
        if (!analyze(d, *pl.first, c) || pl.second < 0 || pl.second >= (int)c.actors.size()) continue;
        const std::vector<TexCrop> cr = crops_for_model(c.vram, c.actors[(size_t)pl.second].model);
        for (const FaceHit& h : faces_on(c.vram, cr))
            if (std::none_of(o.begin(), o.end(), [&](const Worn& w) { return w.def == h.def && w.costume == h.costume; }))
                o.push_back({h.def, h.costume, cr[(size_t)h.crop], pl.first, pl.second, h.crop});
    }
    return o;
}

}  // namespace

std::vector<FaceHit> faces_on(const Vram& v, const std::vector<TexCrop>& crops) {
    std::vector<FaceHit> o;
    for (size_t i = 0; i < crops.size(); i++) {
        const TexCrop& c = crops[i];
        if (((c.tpage >> 7) & 3) != 1) continue;
        for (const FaceDef& f : kFaces) {
            if (f.u0 < c.u0 || f.v0 < c.v0 || f.u0 + f.w - 1 > c.u1 || f.v0 + f.h - 1 > c.v1) continue;
            const uint64_t k = texture_window_key(v, c.tpage, clut_x(c.clut), clut_y(c.clut), f.u0, f.v0, f.u0 + f.w - 1, f.v0 + f.h - 1);
            for (int n = 0; n < f.costumes; n++)
                if (k == f.key[n]) o.push_back({&f, n, (int)i});
        }
    }
    return o;
}

const FaceDef* face_of_name(const fs::path& p) {
    const std::string n = upper(path_u8(p.filename()));
    for (const FaceDef& f : kFaces)
        if (n == upper(std::string("face_") + f.id + ".json")) return &f;
    return nullptr;
}

bool has_face_files(const fs::path& dir) {
    std::error_code ec;
    for (auto& e : fs::directory_iterator(dir, ec))
        if (face_of_name(e.path())) return true;
    return false;
}

const std::vector<const FaceDef*>& face_defs() {
    static const std::vector<const FaceDef*> v = [] {
        std::vector<const FaceDef*> o;
        for (const FaceDef& f : kFaces) o.push_back(&f);
        return o;
    }();
    return v;
}

FaceShape face_game(const FaceDef& f) { return shape_of(json::parse(f.shapes), f.ax, f.ay, f.aa); }

bool face_file_shapes(const fs::path& p, std::map<int, FaceShape>& out, std::string& err) {
    out.clear();
    err.clear();
    const FaceDef* f = face_of_name(p);
    Bytes b;
    if (!f || !read_file(p, b)) {
        err = "cannot be read";
        return false;
    }
    json j;
    try {
        j = json::parse(b.begin(), b.end());
    } catch (const std::exception& e) {
        err = std::string(e.what()).substr(0, 120);
        return false;
    }
    if (!j.is_object() || !j.contains("costumes") || !j["costumes"].is_object()) {
        err = "no \"costumes\" in it";
        return false;
    }
    const std::pair<const char*, int> win[] = {{"u0", f->u0}, {"v0", f->v0}, {"w", f->w}, {"h", f->h}};
    for (auto& q : win)
        if (j.contains(q.first) && (!j[q.first].is_number() || j[q.first].get<double>() != q.second)) {
            err = strfmt("%s is the game's (%d): the window of the face, not to change", q.first, q.second);
            return false;
        }
    double ax[3] = {f->ax, f->ay, f->aa};
    if (j.contains("axis") && j["axis"].is_object()) {
        const char* const k[3] = {"x", "y", "a"};
        for (int i = 0; i < 3; i++)
            if (j["axis"].contains(k[i]) && num(j["axis"][k[i]])) ax[i] = j["axis"][k[i]].get<double>();
    }
    for (auto it = j["costumes"].begin(); it != j["costumes"].end(); ++it) {
        char* e = nullptr;
        const long n = strtol(it.key().c_str(), &e, 10);
        if (it.key().empty() || *e || n < 0 || n >= f->costumes) {
            err = strfmt("no costume %s of this face (0..%d)", it.key().c_str(), f->costumes - 1);
            out.clear();
            return false;
        }
        err = bad_shapes(it.value());
        if (!err.empty()) {
            err = "costume " + it.key() + ", " + err;
            out.clear();
            return false;
        }
        out[(int)n] = shape_of(it.value(), ax[0], ax[1], ax[2]);
    }
    return true;
}

bool face_file_changes(const fs::path& p, std::vector<FaceChange>& out, std::string& err) {
    out.clear();
    std::map<int, FaceShape> s;
    if (!face_file_shapes(p, s, err)) return false;
    const FaceDef* f = face_of_name(p);
    if (f->still) return true;   // no use of them in the game: as an export
    const FaceShape game = face_game(*f);
    for (auto& kv : s) {
        std::string parts;
        if (!face_same(kv.second, game, &parts)) out.push_back({f, kv.first, parts});
    }
    return true;
}

int export_faces(Disc& d, const Library& lib, int i, const fs::path& dir) {
    if (i < 0 || i >= (int)lib.actors.size()) return 0;
    const LibActor& la = lib.actors[(size_t)i];
    std::vector<Worn> mine = worn_by(d, la);
    if (mine.empty()) return 0;
    if (la.chr >= 0 && la.chr < (int)lib.chars.size())   // a face the character's model before this one wears: there
        for (int k : lib.chars[(size_t)la.chr].actors) {
            if (k == i) break;
            if (k < 0 || k >= (int)lib.actors.size()) continue;
            for (const Worn& w : worn_by(d, lib.actors[(size_t)k]))
                mine.erase(std::remove_if(mine.begin(), mine.end(), [&](const Worn& m) { return m.def == w.def && m.costume == w.costume; }), mine.end());
        }
    std::set<const FaceDef*> done;
    int n = 0;
    std::error_code ec;
    for (const Worn& w : mine) {
        if (!done.insert(w.def).second) continue;
        const FaceShape game = face_game(*w.def);
        std::map<int, FaceShape> cs;
        for (const Worn& m : mine)
            if (m.def == w.def) cs[m.costume] = game;
        const fs::path png = dir / u8path(w.crop.file_name()), js = dir / u8path(std::string("face_") + w.def->id + ".json");
        if (!fs::exists(png, ec)) write_png(png, w.crop.w(), w.crop.h(), w.crop.rgba.data());   // another room's paint of the model
        if (w.def->still) continue;
        if (!fs::exists(js, ec) && !write_text(js, face_text(*w.def, la.id, cs, w.crop.file_name()))) continue;
        std::map<int, FaceShape> there;   // the picture by the file that lies there
        std::string err;
        const bool own = face_file_shapes(js, there, err) && there.count(w.costume);
        n += draw_face(dir / u8path(std::string("face_") + w.def->id + ".png"), *w.def, w.costume, own ? there[w.costume] : game, png, w.crop);
    }
    return n;
}

std::vector<FaceSlot> face_slots(Disc& d, const Library& lib, const std::atomic<bool>* stop) {
    std::vector<FaceSlot> o;
    for (const LibChar& ch : lib.chars)   // in the order Export gives them out
        for (int k : ch.actors) {
            if (stop && *stop) return o;
            if (k < 0 || k >= (int)lib.actors.size()) continue;
            for (const Worn& w : worn_by(d, lib.actors[(size_t)k]))
                if (std::none_of(o.begin(), o.end(), [&](const FaceSlot& s) { return s.def == w.def && s.costume == w.costume; }))
                    o.push_back({w.def, w.costume, k, w.crop, w.f, w.part, w.k});
        }
    return o;
}

std::string face_model(Disc& d, const Library& lib, const FaceDef& f, int costume) {
    for (const FaceSlot& s : face_slots(d, lib))
        if (s.def == &f && s.costume == costume) return lib.actors[(size_t)s.actor].id;
    return std::string();
}

std::vector<fs::path> face_file_list(const fs::path& mods) {
    std::error_code ec;
    std::map<std::string, fs::path> files;   // in the order of their names
    if (fs::is_directory(mods / "characters", ec))
        for (auto& dd : fs::directory_iterator(mods / "characters", ec)) {
            std::error_code e2;
            if (!dd.is_directory(e2) || path_u8(dd.path().filename())[0] == '.') continue;
            for (auto& e : fs::directory_iterator(dd.path(), e2))
                if (e.is_regular_file(e2) && face_of_name(e.path())) files[upper(path_u8(e.path()))] = e.path();
        }
    std::vector<fs::path> o;
    for (auto& kv : files) o.push_back(kv.second);
    return o;
}

bool face_put(const fs::path& mods, const FaceDef& f, int costume, const FaceShape& s, const std::string& model, const std::string& texture,
              const std::function<bool(const fs::path&)>& bin, fs::path& at, std::string& err) {
    const FaceShape game = face_game(f);
    const bool own = !face_same(s, game);
    struct Have { fs::path p; std::map<int, FaceShape> c; bool ok; };
    std::vector<Have> v;
    std::string bad;
    at.clear();
    err.clear();
    for (const fs::path& p : face_file_list(mods)) {
        if (face_of_name(p) != &f) continue;
        Have h{p, {}, false};
        h.ok = face_file_shapes(p, h.c, bad);
        if (at.empty() && h.ok && h.c.count(costume)) at = p;
        v.push_back(std::move(h));
    }
    if (own) {
        if (at.empty()) at = mods / "characters" / u8path(model) / u8path(std::string("face_") + f.id + ".json");
        std::error_code ec;
        bool listed = false;
        for (Have& h : v) listed = listed || fs::equivalent(h.p, at, ec);
        if (!listed) v.push_back({at, {}, true});
    }
    std::error_code ec;
    for (Have& h : v) {
        const bool here = own && (h.p == at || fs::equivalent(h.p, at, ec));
        if (!h.ok) {
            if (!here) continue;
            if (!bin(h.p)) {
                err = "cannot put away " + path_u8(h.p);
                return false;
            }
            h.c.clear();
        }
        const auto it = h.c.find(costume);
        if (!here && (own || it == h.c.end() || face_same(it->second, game))) continue;   // another file with the costume: the first one is taken
        if (here) {
            h.c[costume] = s;
            for (auto& kv : h.c) kv.second.ax = s.ax, kv.second.ay = s.ay, kv.second.aa = s.aa;   // a file has one axis
        } else
            h.c.erase(it);
        bool any = false;
        for (auto& kv : h.c) any = any || !face_same(kv.second, game);
        if (!any) {
            if (fs::exists(h.p, ec) && !bin(h.p)) {
                err = "cannot put away " + path_u8(h.p);
                return false;
            }
            continue;
        }
        fs::create_directories(h.p.parent_path(), ec);
        if (!write_text(h.p, face_text(f, path_u8(h.p.parent_path().filename()), h.c, texture))) {
            err = "cannot write " + path_u8(h.p);
            return false;
        }
    }
    return true;
}

TexIndexTail face_index_tail(const fs::path& mods, std::vector<std::string>* notes) {
    TexIndexTail t;
    std::error_code ec;
    std::map<std::pair<const FaceDef*, int>, std::string> seen;
    for (const fs::path& fp : face_file_list(mods)) {
        const std::string rel = rel_to(fp, mods / "textures");
        const std::string shown = "characters\\" + path_u8(fp.parent_path().filename()) + "\\" + path_u8(fp.filename());
        std::vector<FaceChange> ch;
        std::string err;
        if (!face_file_changes(fp, ch, err)) {
            if (notes) notes->push_back(shown + ": " + err + ", skipped");
            continue;
        }
        for (const FaceChange& c : ch) {
            auto s = seen.insert({{c.def, c.costume}, shown});
            if (!s.second) {
                if (notes) notes->push_back(shown + strfmt(": costume %d is already taken from ", c.costume) + s.first->second);
                continue;
            }
            t.lines += strfmt("face %s %d %s\n", c.def->id, c.costume, rel.c_str());
            t.n++;
            t.time = std::max(t.time, (int64_t)fs::last_write_time(fp, ec).time_since_epoch().count());
        }
    }
    return t;
}

void convert_faces(const fs::path& mods, ConvertReport& rep) {
    std::vector<std::string> notes;
    const TexIndexTail t = face_index_tail(mods, &notes);
    for (auto& s : notes) rep.lines.push_back(s);
    if (!t.n || !tex_index_append(mods, t.lines, rep)) return;
    rep.lines.push_back(strfmt("faces: %d changed, listed in textures\\index.txt", t.n));
    rep.built++;
}

int faces_cli(Disc& d, int argc, char** argv) {
    Library lib;
    lib.build(d);
    for (const LibActor& a : lib.actors)
        for (const Worn& w : worn_by(d, a))
            std::cout << "face " << w.def->id << " " << w.costume << ": characters\\" << a.id << "\\" << w.crop.file_name() << "\n";
    if (argc < 4) return 0;
    std::vector<std::string> notes;
    const TexIndexTail t = face_index_tail(u8path(argv[3]), &notes);
    for (auto& s : notes) std::cout << s << "\n";
    std::cout << t.n << " changed\n" << t.lines;
    return 0;
}

}  // namespace dc
