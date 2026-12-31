#include "view3d.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gl {
#define DCGL_DEF(ret, name, args) PFN_##name name = nullptr;
DCGL_FUNCS(DCGL_DEF)
#undef DCGL_DEF
bool load() {
    bool ok = true;
#define DCGL_LOAD(ret, name, args)                                         \
    name = (PFN_##name)SDL_GL_GetProcAddress("gl" #name);                  \
    if (!name) ok = false;
    DCGL_FUNCS(DCGL_LOAD)
#undef DCGL_LOAD
    return ok;
}
}  // namespace gl

namespace dc {

// ---------------------------------------------------------------- матрицы (столбцы, как в GL)
struct M4 { float m[16]; };
static M4 m4_mul(const M4& a, const M4& b) {
    M4 r;
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
static M4 perspective(float fovy, float asp, float zn, float zf) {
    float f = 1.0f / tanf(fovy / 2);
    M4 r{};
    r.m[0] = f / asp; r.m[5] = f; r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1; r.m[14] = 2 * zf * zn / (zn - zf);
    return r;
}
static M4 look_at(const float e[3], const float t[3]) {
    float f[3] = {t[0] - e[0], t[1] - e[1], t[2] - e[2]};
    float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (auto& v : f) v /= fl;
    float up[3] = {0, 1, 0};
    float s[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
    float sl = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    for (auto& v : s) v /= sl;
    float u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
    M4 r{};
    r.m[0] = s[0]; r.m[4] = s[1]; r.m[8] = s[2];
    r.m[1] = u[0]; r.m[5] = u[1]; r.m[9] = u[2];
    r.m[2] = -f[0]; r.m[6] = -f[1]; r.m[10] = -f[2];
    r.m[12] = -(s[0] * e[0] + s[1] * e[1] + s[2] * e[2]);
    r.m[13] = -(u[0] * e[0] + u[1] * e[1] + u[2] * e[2]);
    r.m[14] = f[0] * e[0] + f[1] * e[1] + f[2] * e[2];
    r.m[15] = 1;
    return r;
}

// координаты игры (мм, Y вниз, Z вперёд) → вид (м, Y вверх): (x, -y, -z) / 1000
static inline void to_view(float x, float y, float z, float o[3]) { o[0] = x * 0.001f; o[1] = -y * 0.001f; o[2] = -z * 0.001f; }

// (06.11.2026: aId - the triangle's place in set_mesh's list, for ids_in_box)
// (12.11.2026, S45: aZb - TriFx::zback: uZb added to the clip z - the depth of its corners kZBack times farther from the eye, the
// place on the screen the same)
// 13.11.2026 (S52, plan 4.9 p.2): the game's depth step of a Studio's depth decision (pt_renderer.c bk_mv_view and its bkq block,
// o[12] x (1 - bk_zrel)): a polygon the bake moves (pull, push, a rule's move, a layer's behind) goes toward the eye or away from
// it as its move does against the ray to its middle - 0.12 % of its depth a layer (2 mm of the move a layer, up to 4; a move over
// 8.5 mm - one), less what the move itself gives at that distance, at most 5 %; a move sideways (cos with the ray under 0.1) - none.
// The depth k times along the ray: the clip z + -P[14] (1 - 1 / k), the place on the screen the same (as kZBack). mv - the move,
// cen - the triangle's middle (the view's m), uDEye - the eye, uDP - -P[14]
#define DSTEP_GLSL R"(
float dstep(vec3 mv, vec3 cen){ float ml = length(mv); if (ml <= 0.0) return 0.0;
  vec3 c = cen - uDEye; float cl = length(c), d = dot(mv, c);
  if (cl <= 0.001 || d == 0.0 || abs(d) < 0.1 * ml * cl) return 0.0;
  float mm = ml * 1000.0, lv = mm <= 8.5 ? clamp(floor(mm * 0.5 + 0.5), 1.0, 4.0) : 1.0;
  float add = min(0.05, lv * 0.0012 - abs(d) / (cl * cl)); if (add <= 0.0) return 0.0;
  return uDP * (1.0 - 1.0 / (1.0 + (d < 0.0 ? -add : add))); }
)"
static const char* kVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec2 aUV; layout(location=2) in vec4 aCol; layout(location=3) in vec3 aNrm;
layout(location=4) in float aId; layout(location=5) in float aGp; layout(location=6) in float aZb;
layout(location=7) in vec3 aMv; layout(location=8) in vec3 aCen; layout(location=9) in float aEmOff; layout(location=10) in vec3 aLm;
uniform mat4 uMVP; uniform int uLit; uniform float uZb; uniform vec3 uDEye; uniform float uDP;
out vec2 vUV; out vec4 vCol; out float vL; flat out float vId; out vec3 vP; out vec3 vN; flat out float vGp; flat out float vSm; flat out float vEmOff; out vec3 vLm;)" DSTEP_GLSL R"(
void main(){ gl_Position = uMVP*vec4(aPos,1.0); if (mod(aZb, 2.0) > 0.5) gl_Position.z += uZb; gl_Position.z += dstep(aMv, aCen);
  vUV=aUV; vCol=aCol; vId=aId; vP=aPos; vN=aNrm; vGp=aGp; vSm = aZb > 1.5 ? 1.0 : 0.0; vEmOff=aEmOff; vLm=aLm;
  vL = uLit!=0 ? 0.45+0.55*max(dot(normalize(aNrm), normalize(vec3(0.35,0.85,0.4))),0.0) : 1.0; })";
// (06.11.2026: uIdOn - ids_in_box: the triangle's number + 1 in the colour, after the same test of transparent texels)
// (08.11.2026, S22f: uStp - a see-through triangle as the PS1 draws it: only its texels with STP set are blended (alpha 0.75 in
// the page), the others are solid; 1 - its solid texels only, 2 - its see-through ones only, 0 - all; no texture - all see-through)
// (09.11.2026, S36: uLitOn - View3D::LitTable, the game's table of lamps as the PS1 lights a thing of the game at that point: the
// ambient, directional 1 or else the first lamp of set 1 in reach, directional 2 or else the first of set 2; a lamp - its colour
// x strength x (1 - d / reach) x cos, a directional - its colour x (the vector . n); the side that faces the eye, at most 255 / 128)
// (10.11.2026, S37j: uGame - View3D::GameLight, as dc_raster.frag draws the room: the painted light (raw - the texel, no texture -
// the vertex colour), a polygon of the relight map - the texel x its light (at most 255 / 128) on the side it was baked for (both
// for a two-sided one), then the moon and the glowing fixtures' light; uBl - a blended texel: only its painted light; a texel of
// a glowing texture takes no fixture's light)
// (12.11.2026, S47: uOpq - Opaque (MTri::opq): a texel the PS1 leaves see-through (0000) taken as the black it draws (8000, STP) -
// solid in a solid triangle, blended in a see-through one, as the other STP texels)
// (13.12.2026, S125c, the player: "some polygons light up on their back: the light falls from above and the polygon glows from below;
// it should be in shadow, dark"): the view draws a back by its look (X-ray, Wireframe: every back) and the backs of two-sided and
// see-through polygons (the game too: two_sided always, tex_two in Modern); a polygon of the map on the side it was not baked for
// (one not marked Two-sided) - no lamp of the map reaches it: the bake's ambient x the texel (uGAmb; its painted light no longer),
// then the moon and the fixtures by the side the eye sees (nAt), as before
// (09.12.2026, S113: vSm - a polygon the bake's "smooth" smooths (TriFx::sn), as dc_raster.frag draws it: no relight map (its
// painted light - the texel x its smoothed colours), the moon and the fixtures by its corners' normal turned to the side of its
// face that looks at the eye (the face's normal by the derivatives of the place, taken before any discard); nAt - the normal
// of the lit views)
// (14.12.2026, S139b, the game session: "losing the relight in Full is not allowed"; the player: "Full lighting is the baked light
// on the environment and the same light, dynamic, on the dynamic objects, characters and enemies"): uRelOn - the room's relight
// map is live in the view (set_game_light got a map: My light, My light + original); then a polygon of "smooth" takes its map as
// any other, and the moon and the fixtures go by its face's normal, not its corners' (the game sets no bit 4096 while the room's
// relight is live); its colours ("rgb") stay - they change its painted light only. Without a live map (Original, the painted
// light until the map is baked) as S113
// (14.12.2026, S129, the player: "mark the area of a texture that glows, as an emissive"): uEmN areas of the batch's texture (uEmR -
// the box u0 v0 u1 v1 in its page's texels, uEmP - round, soft, power; uEmM - the batch's UV to its page's texels): a polygon of the
// relight map (both its sides) - its texel times the most of their power at the texel's middle added to its light (glow_cover)
// (14.12.2026, S137, the player: "only certain lamps should glow"; "a sharp emissive - the edges should be smoothable"): vEmOff - the
// areas of its texture this triangle does not glow with (bit n the n-th, set_emissive); a soft area (soft > 0) at the point the
// fragment samples, fading smoothly across its texels (glow_cover_at), a sharp one at the texel's middle as before
// (14.12.2026, S130, the player: "my light and the original light shown at once" - his pick: the painted light and my lamps over it):
// uPaint - My light + original: a polygon of the relight map on the side it was baked for - its painted light (as Original, c0)
// plus its texel times what the map's light has over the bake's ambient (uGAmb: the lamps' light, their shadows, the bounces); on
// its other side the painted light alone; then the emissive, the moon and the fixtures as My light. The studio's view only
// (19.12.2026, S171, the player in ST404: "if the texture is already emissive, show it glowing in the studio; I need no double
// emissive, no over-light"; to the rule put to him - "In the studio and in the game"): uGlS - a texel of the game's glowing list
// (RL_GLOWS, fl & 1) glows by itself where the room's light is live (uRelOn: My light, My light + original, Light map): at least
// its own colour (an emissive of power 1), the brighter of that and its painted light, not their sum; an emissive area adds
// nothing on it (rel only), the moon after it as before. dc_raster.frag - the same (the game session). DCME_GLOWS_SELF=0 - off
// (19.12.2026, S172, as the game made it: dc_raster.frag F_GLOWOK and g_col): not a glowing line bound to a room (RL_GLOW_ROOM,
// bit 4 of fl: a one-colour or shared window - the ST10F railings) and not paint of pure black (the game's "off": max of the
// vertex colour under 0.5 of 255)
// (20.12.2026, S175, the player: "there are scenes where I picked the very polygons the emissive must glow on ... and you applied
// it to everything ... to the whole texture"; "what already glows in the game stays as it is ... if there already was an emissive,
// an already glowing material, you just replace it with my parameters ... if not, you leave the emissive as it is"): uGlS is off
// unless asked for (DCME_GLOWS_SELF=1) - a polygon of the game's glowing list keeps its painted light, as the game draws it.
// uEmG - such a polygon (RL_GLOWS alone of the low four flags) that an emissive area of its texture glows on (an area of the
// batch that vEmOff does not take off it: every polygon with the texture, or the picked ones) is lit as a polygon of the map with
// that area instead of its paint; without a patch in the map it keeps the paint. Not with My light + original (the paint is the
// base there). dc_raster.frag emRepl - the same. DCME_EMIS_GLOWS=0 - areas do not act on the game's glowing textures, as before
// (22.12.2026, S182, the player: "without the dynamic parts is just how the light map must be baked; they are dynamic because they
// appear and disappear"): uRlR - the row of the room's lamps under the table of polygons (relight.h relight_live_row; -1 none): a
// polygon of the room with no patch in the map (what moves, comes or goes, a later version, his Dynamic) is lit by them live as the
// game lights it (dc_raster.frag rlObjLit, rlPaintTone, rlShoulder: the ambient, the map's mean light, the directional lights and
// each lamp by its falloff, beam, face and cosine; no shadow of the walls; its texel keeps the colour of its paint without the
// paint's light). It showed them in their painted light before - the game does not. DCME_VIEW_LIVE=0 - as before
// (25.12.2026, S193): uMvd - pieces of the room moved by a ride (View3D::set_moves): a polygon's texel of the map is where it was baked
// (vLm), its side - by the turn of its face there and here (the derivatives of both places); 0 - by its place, as before
// (25.12.2026, S194, the player: "maybe you simply make the lift a dynamic object?"): fl & 64 (set_move_light) - a polygon that stands
// while walls with lamps ride past it (the platform of a lift): the light the map has on it, its own shadows in it, times what the
// lamps give there now over what they give at home (rlFollow: the ambient, the directional lights, the lamps that stand, the ones
// that ride by their falloff and cosine; at most twice; the lamps' row, texel 15 + 8 b: from where lamp b is to its home place, how much
// of it is out)
// (25.12.2026, S190): the sky (RL_SKY, fl & 32) - its texel x its painted colours in every light of the view, as the game draws it
// (dc_raster.frag F_SKY): no light of the map or the lamps, no moon, no fixture's light
static const char* kFS = R"(#version 330 core
in vec2 vUV; in vec4 vCol; in float vL; flat in float vId; in vec3 vP; in vec3 vN; flat in float vGp; flat in float vSm; flat in float vEmOff; in vec3 vLm; out vec4 o;
uniform int uGame; uniform int uBl; uniform int uUnlit; uniform int uPaint; uniform int uLmOnly; uniform int uRelOn; uniform sampler2D uLm; uniform sampler2D uLmT; uniform sampler2D uGlw; uniform int uGN;
uniform int uGlS; uniform int uEmG;
uniform int uMoon; uniform vec3 uMDir; uniform vec3 uMCol; uniform vec3 uGAmb; uniform int uEmN; uniform vec4 uEmR[8]; uniform vec4 uEmP[8]; uniform vec4 uEmM;
uniform sampler2D uTex; uniform int uTexOn; uniform int uColOn; uniform float uAlpha; uniform vec4 uFlat; uniform vec4 uMul; uniform int uIdOn;
uniform int uStp; uniform int uOpq;
uniform int uLitOn; uniform vec3 uEye; uniform vec3 uLAmb; uniform int uLDOn; uniform vec3 uLD[2]; uniform vec3 uLDC[2];
uniform int uLN; uniform vec4 uLP[32]; uniform vec4 uLC[32];
uniform int uLAll; uniform vec4 uLS[32]; uniform vec4 uLU[32]; uniform vec4 uLA[32]; uniform vec4 uLW[32];
uniform int uRlR; uniform int uMvd;
vec3 gDx, gDy, gLx, gLy;
vec3 nAt(vec3 e) {
  vec3 n = vN; float nl = length(n);
  n = nl > 1e-12 ? n / nl : (length(e) > 1e-9 ? normalize(e) : vec3(0.0, 1.0, 0.0));
  if (vSm > 0.5) {
    vec3 f = cross(gDx, gDy); float fq = length(f);
    if (fq > 1e-20) { f /= fq; if (dot(f, e) < 0.0) f = -f; return uRelOn != 0 ? f : (dot(n, f) < 0.0 ? -n : n); }
  }
  if (dot(n, e) < 0.0) n = -n;
  return n; }
float edgeOf(float a, float i, float o) { if (a <= i) return 1.0; if (a >= o) return 0.0; float t = (o - a) / (o - i); return t * t * (3.0 - 2.0 * t); }
float spotAt(int i, vec3 q) {
  vec3 d = uLS[i].xyz, u = uLU[i].xyz, v = cross(d, u);
  float z = dot(q, d);
  if (z <= 0.0) return 0.0;
  float x = dot(q, u), y = dot(q, v);
  if (uLS[i].w < 1.5) return edgeOf(length(vec2(x, y)), uLW[i].x + z * uLA[i].z, uLW[i].x + z * uLA[i].x);
  return edgeOf(abs(x), uLW[i].x + z * uLA[i].z, uLW[i].x + z * uLA[i].x) * edgeOf(abs(y), uLW[i].y + z * uLA[i].w, uLW[i].y + z * uLA[i].y); }
vec3 litAt(vec3 p, vec3 n) {
  vec3 L = uLAmb; bool t1 = (uLDOn & 1) != 0, t2 = (uLDOn & 2) != 0;
  if (t1) L += uLDC[0] * max(dot(n, uLD[0]), 0.0);
  if (t2) L += uLDC[1] * max(dot(n, uLD[1]), 0.0);
  for (int i = 0; i < 32; i++) {
    if (i >= uLN) break;
    bool s2 = uLC[i].w > 1.5;
    if (uLAll == 0 && (s2 ? t2 : t1)) continue;
    vec3 d = uLP[i].xyz - p; float dd = length(d);
    if (dd > uLP[i].w) continue;
    if (uLAll == 0) { if (s2) t2 = true; else t1 = true; }
    float ndl = dd > 1e-6 ? max(dot(n, d / dd), 0.0) : 1.0;
    float f = uLS[i].w > 0.5 ? spotAt(i, -d) : 1.0;
    L += uLC[i].rgb * ((1.0 - dd / uLP[i].w) * ndl * f);
  }
  return L; }
float emAt() {
  vec2 s = vUV * uEmM.xy + uEmM.zw, sc = floor(s) + 0.5; float e = 0.0; int off = int(vEmOff + 0.5);
  for (int i = 0; i < 8; i++) {
    if (i >= uEmN) break;
    if (((off >> i) & 1) != 0) continue;
    vec4 R = uEmR[i], P = uEmP[i];
    vec2 p = P.y > 0.0 ? s : sc;
    vec2 h = max((R.zw - R.xy) * 0.5, vec2(0.0)), q = abs(p - (R.xy + R.zw) * 0.5);
    float r = clamp(P.x, 0.0, 1.0) * min(h.x, h.y);
    vec2 d = q - (h - r);
    float sd = length(max(d, vec2(0.0))) + min(max(d.x, d.y), 0.0) - r;
    float k = P.y > 0.0 ? smoothstep(0.0, 1.0, clamp(-sd / P.y, 0.0, 1.0)) : (sd <= 0.0 ? 1.0 : 0.0);
    e = max(e, k * P.z);
  }
  return e; }
vec4 rlT(int x) { return texelFetch(uLmT, ivec2(x, uRlR), 0); }
float rlSpot(int b, vec3 r) {
  vec4 t2 = rlT(10 + b * 8), t3 = rlT(11 + b * 8), t4 = rlT(12 + b * 8), t5 = rlT(13 + b * 8);
  float z = dot(r, t2.xyz);
  if (z <= 0.0) return 0.0;
  float x = dot(r, t3.xyz), y = dot(r, t4.xyz);
  bool rect = t5.z > 0.5;
  vec2 io, oo;
  for (int i = 0; i < 2; i++) {
    float an = (rect && i == 1) ? t3.w : t2.w, ar = (rect && i == 1) ? t5.y : t5.x;
    float a = clamp(an, 1.0, 89.0), sf = clamp(t4.w, 0.0, a), h = max(ar, 0.0) * 0.5;
    oo[i] = h + z * tan(radians(a));
    io[i] = h + z * tan(radians(a - sf));
  }
  if (!rect) return edgeOf(length(vec2(x, y)), io.x, oo.x);
  return edgeOf(abs(x), io.x, oo.x) * edgeOf(abs(y), io.y, oo.y); }
vec3 rlFace(int b, vec3 P, vec3 C, vec3 Lc) {
  vec4 t5 = rlT(13 + b * 8);
  if (!(t5.x > 0.0)) return Lc;
  vec3 su = rlT(11 + b * 8).xyz, sv = rlT(12 + b * 8).xyz, r = P - C;
  vec2 q = vec2(dot(r, su), dot(r, sv)), h = vec2(t5.x, t5.z > 0.5 ? t5.y : t5.x) * 0.5;
  if (t5.z > 0.5) q = clamp(q, -h, h);
  else { float l = length(q); if (l > h.x) q *= h.x / l; }
  vec3 toQ = (C + su * q.x + sv * q.y) - P;
  float lq = length(toQ);
  return lq > 1e-3 ? toQ / lq : Lc; }
bool rlDirIn(int d, vec3 P, vec3 L) {
  vec4 a0 = rlT(712 + d * 3);
  if (a0.x > 0.5 && !(dot(a0.yzw - P, L) > 0.0)) return false;
  vec4 a1 = rlT(713 + d * 3);
  if (a1.x > 0.5) {
    vec4 a2 = rlT(714 + d * 3);
    if (a1.x < 1.5) return all(greaterThanEqual(P, a1.yzw)) && all(lessThanEqual(P, a2.xyz));
    vec3 r = P - a1.yzw;
    return dot(r, r) <= a2.x * a2.x;
  }
  return true; }
float rlWrap(float nol, float sinA2) {
  float sa = sqrt(clamp(sinA2, 0.0, 1.0));
  if (nol >= sa) return nol;
  if (nol <= -sa) return nol + sa;
  return (sa + nol) * (sa + nol) / (4.0 * max(sa, 1e-4)); }
vec3 rlDirs(vec3 P, vec3 N) {
  vec3 E = vec3(0.0);
  int nd = int(rlT(1).w + 0.5);
  for (int d = 0; d < 2; d++) {
    if (d >= nd) break;
    vec3 L = rlT(3 + d * 2).xyz;
    if (!rlDirIn(d, P, L)) continue;
    E += rlT(2 + d * 2).rgb * max(dot(N, L), 0.0);
  }
  return E; }
float rlLamp(int b, vec3 P, vec3 N, vec3 sh) {
  vec4 t0 = rlT(8 + b * 8) + vec4(sh, 0.0), t6 = rlT(14 + b * 8);
  bool cap = t6.w > 0.5;
  vec3 toL = t0.xyz - P, capA = vec3(0.0), capB = vec3(0.0);
  if (cap) {
    capA = toL - t6.xyz * t6.w; capB = toL + t6.xyz * t6.w;
    vec3 ab = capB - capA;
    toL = capA + ab * clamp(-dot(capA, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
  }
  float d2 = dot(toL, toL);
  if (d2 >= t0.w * t0.w) return 0.0;
  float dd = sqrt(d2);
  vec3 L = dd > 1e-3 ? toL / dd : N;
  float sinA2 = 0.0;
  if (cap) {
    vec3 m = 0.5 * (normalize(capA) + normalize(capB));
    float lm = length(m);
    if (lm > 1e-4) L = m / lm;
    sinA2 = clamp(1.0 - lm * lm, 0.0, 1.0);
  }
  float att = 1.0 - dd / t0.w;
  if (int(rlT(9 + b * 8).w + 0.5) == 2) {
    att *= rlSpot(b, P - t0.xyz);
    if (att > 0.0) L = rlFace(b, P, t0.xyz, L);
  }
  float ndl = cap ? max(rlWrap(dot(N, L), sinA2), 0.0) : dot(N, L);
  return att > 0.0 && ndl > 0.0 ? att * ndl : 0.0; }
vec3 rlLive(vec3 P, vec3 N) {
  vec3 E = rlT(0).rgb + rlT(1).rgb + rlDirs(P, N);
  int nb = int(rlT(0).w + 0.5);
  for (int b = 0; b < 64; b++) {
    if (b >= nb) break;
    E += rlT(9 + b * 8).rgb * (rlLamp(b, P, N, vec3(0.0)) * (1.0 - rlT(15 + b * 8).w));
  }
  return E; }
vec3 rlFollow(vec3 P, vec3 N) {
  vec3 S = rlT(0).rgb + vec3(0.01) + rlDirs(P, N), W = vec3(0.0), H = vec3(0.0);
  int nb = int(rlT(0).w + 0.5);
  for (int b = 0; b < 64; b++) {
    if (b >= nb) break;
    vec4 t7 = rlT(15 + b * 8);
    vec3 c = rlT(9 + b * 8).rgb, n = c * rlLamp(b, P, N, vec3(0.0));
    if (t7 == vec4(0.0)) S += n;
    else { W += n * (1.0 - t7.w); H += c * rlLamp(b, P, N, t7.xyz); }
  }
  return min((S + W) / (S + H), vec3(2.0)); }
vec3 rlShoulder(vec3 c, float knee) {
  if (!(knee > 0.0)) return min(c, vec3(255.0));
  float m = max(c.r, max(c.g, c.b));
  if (!(m > knee)) return max(c, vec3(0.0));
  float w = max(255.0 - knee, 1.0);
  return max(c, vec3(0.0)) * ((knee + w * (1.0 - exp(-(m - knee) / w))) / m); }
vec3 rlObj(vec3 alb, vec3 g, vec3 c0, vec3 P, vec3 N) {
  vec3 pc = g * (255.0 / 128.0);
  vec3 a = alb * clamp(pc / max(max(pc.r, max(pc.g, pc.b)), 0.03), vec3(0.0), vec3(1.0));
  vec3 E = clamp(rlLive(P, N), vec3(0.0), vec3(255.0 / 128.0));
  if (uPaint != 0) return min(c0 + a * max(E - clamp(rlT(0).rgb, vec3(0.0), vec3(255.0 / 128.0)), vec3(0.0)), vec3(1.0));
  vec4 lk = rlT(718);
  return rlShoulder(a * E * 255.0, lk.w > 0.5 ? lk.y : 0.0) / 255.0; }
vec3 gameAt(vec3 t) {
  int gp = int(vGp + 0.5), pid = gp & 65535, fl = gp >> 16;
  bool tex = (fl & 8) == 0;
  vec3 g = vCol.rgb, alb = uLmOnly != 0 ? vec3(0.5) : (tex ? t : g);
  if (uUnlit != 0) return alb;
  vec3 c = !tex ? g : ((fl & 4) != 0 ? t : min(t * g * (255.0 / 128.0), vec3(1.0)));
  if (uBl != 0 || (fl & 32) != 0) return c;
  vec3 c0 = c;
  vec3 e = uEye - vP, n = nAt(e);
  bool rel = false;
  int emAll = (1 << uEmN) - 1;
  bool emG = uEmG != 0 && uPaint == 0 && tex && (fl & 15) == 1 && uEmN > 0 && (int(vEmOff + 0.5) & emAll) != emAll;
  if (pid > 0 && ((fl & 15) == 0 || emG) && (vSm < 0.5 || uRelOn != 0)) {
    ivec2 tb = ivec2((pid & 255) * 4, pid >> 8);
    vec4 t0 = texelFetch(uLmT, tb, 0);
    if (t0.w > 0.5) {
      rel = true;
      vec4 t3 = texelFetch(uLmT, tb + ivec2(3, 0), 0);
      vec3 pr = vec3(vP.x, -vP.y, -vP.z) * 1000.0, er = vec3(uEye.x, -uEye.y, -uEye.z) * 1000.0;
      float side = dot(t3.xyz, er - pr);
      if (uMvd != 0) { side = dot(cross(gDx, gDy), e) * dot(cross(gLx, gLy), vec3(t3.x, -t3.y, -t3.z)); pr = vec3(vLm.x, -vLm.y, -vLm.z) * 1000.0; }
      if (t3.w < 0.0 || side > 0.0) {
        vec4 t1 = texelFetch(uLmT, tb + ivec2(1, 0), 0), t2 = texelFetch(uLmT, tb + ivec2(2, 0), 0);
        vec3 rel = pr - t0.xyz;
        vec2 st = clamp(vec2(dot(rel, t1.xyz), dot(rel, t2.xyz)), vec2(0.0), vec2(t0.w, abs(t3.w)));
        vec3 E = textureLod(uLm, (vec2(t1.w, t2.w) + st) / vec2(textureSize(uLm, 0)), 0.0).rgb;
        if ((fl & 64) != 0 && uRlR >= 0) E *= rlFollow(pr, normalize(t3.xyz));
        c = uPaint != 0 ? min(c0 + alb * max(clamp(E, vec3(0.0), vec3(255.0 / 128.0)) - clamp(uGAmb, vec3(0.0), vec3(255.0 / 128.0)), vec3(0.0)), vec3(1.0))
                        : min(alb * clamp(E, vec3(0.0), vec3(255.0 / 128.0)), vec3(1.0));
      } else c = uPaint != 0 ? c0 : min(alb * clamp(uGAmb, vec3(0.0), vec3(255.0 / 128.0)), vec3(1.0));
    } else if (uRlR >= 0 && uRelOn != 0 && !emG)
      c = rlObj(alb, g, c0, vec3(vP.x, -vP.y, -vP.z) * 1000.0, vec3(n.x, -n.y, -n.z));
  }
  if (rel && tex && uEmN > 0) c = min(c + alb * emAt(), vec3(1.0));
  if (uGlS != 0 && uRelOn != 0 && tex && !rel && (fl & 17) == 1 && max(g.r, max(g.g, g.b)) >= 0.5 / 255.0) c = max(c, alb);
  if (uMoon != 0) c = min(c + alb * uMCol * clamp((dot(n, uMDir) + 0.2) / 1.2, 0.0, 1.0), vec3(1.0));
  if (!tex || (fl & 1) == 0)
    for (int i = 0; i < 64; i++) {
      if (i >= uGN) break;
      vec4 gP = texelFetch(uGlw, ivec2(2 * i, 0), 0);
      vec3 toL = gP.xyz - vP; float d2 = dot(toL, toL);
      if (d2 >= gP.w * gP.w) continue;
      vec3 gC = texelFetch(uGlw, ivec2(2 * i + 1, 0), 0).rgb;
      float d = sqrt(d2), fa = 1.0 - d / gP.w; fa *= fa;
      float ndl = d <= 1e-6 ? 1.0 : dot(n, toL / d);
      c = min(c + alb * gC * (fa * clamp((ndl + 0.25) / 1.25, 0.0, 1.0)), vec3(1.0));
    }
  return c; }
void main(){ gDx = dFdx(vP); gDy = dFdy(vP); gLx = dFdx(vLm); gLy = dFdy(vLm);
  vec4 t = uTexOn!=0 ? texture(uTex, vUV) : vec4(0.72,0.72,0.72,1.0);
  if (uOpq != 0 && uTexOn != 0 && t.a < 0.5) t = vec4(0.0, 0.0, 0.0, 0.75);
  if (t.a * uMul.a < 0.5) discard;
  if (uStp != 0 && (uStp == 1) == (uTexOn == 0 || t.a < 0.9)) discard;
  if (uIdOn != 0) { uint i = uint(vId + 0.5) + 1u; o = vec4(float(i & 255u), float((i >> 8) & 255u), float((i >> 16) & 255u), 255.0) / 255.0; return; }
  vec3 c;
  if (uGame != 0) c = gameAt(uLmOnly != 0 ? vec3(0.5) : t.rgb) * uMul.rgb;
  else if (uLitOn != 0) {
    vec3 n = nAt(uEye - vP);
    c = t.rgb * uMul.rgb * min(litAt(vP, n), vec3(255.0 / 128.0));
  } else c = t.rgb * uMul.rgb * (uColOn!=0 ? vCol.rgb*2.0 : vec3(1.0)) * vL;
  if (uFlat.a > 0.0) c = uFlat.rgb;
  o = vec4(c, uAlpha); })";
static const char* kLVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aCol; uniform mat4 uMVP; out vec3 vC;
void main(){ gl_Position = uMVP*vec4(aPos,1.0); vC=aCol; })";
static const char* kLFS = R"(#version 330 core
in vec3 vC; out vec4 o; void main(){ o = vec4(vC,1.0); })";
// 02.11.2026 (4.2 rest, F11): outlines - the triangles into the mask in a flat colour (red: all of them, green: what the
// picture's depth lets through), then over the picture the line around the mask: the nearest covered pixel within uW px - the
// line, one pixel further - a dark rim; only hidden coverage near - at a third of the strength. One triangle covers the view
// (13.11.2026, S52: aMv, aCen - the depth step of the picture, dstep)
static const char* kOVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=7) in vec3 aMv; layout(location=8) in vec3 aCen;
uniform mat4 uMVP; uniform vec3 uDEye; uniform float uDP;)" DSTEP_GLSL R"(
void main(){ gl_Position = uMVP*vec4(aPos,1.0); gl_Position.z += dstep(aMv, aCen); })";
static const char* kOFS = R"(#version 330 core
uniform vec4 uC; out vec4 o; void main(){ o = uC; })";
static const char* kEVS = R"(#version 330 core
void main(){ gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0); })";
static const char* kEFS = R"(#version 330 core
uniform sampler2D uM; uniform vec4 uC; uniform int uW; out vec4 o;
void main(){ ivec2 p = ivec2(gl_FragCoord.xy), mx = textureSize(uM, 0) - 1;
  if (texelFetch(uM, p, 0).r > 0.5) discard;
  int n = uW + 1; float da = 1e9, dv = 1e9;
  for (int y = -n; y <= n; y++) for (int x = -n; x <= n; x++) {
    vec4 m = texelFetch(uM, clamp(p + ivec2(x, y), ivec2(0), mx), 0);
    float d = float(x * x + y * y);
    if (m.r > 0.5) da = min(da, d);
    if (m.g > 0.5) dv = min(dv, d);
  }
  float w = float(uW), r = (w + 1.0) * (w + 1.0);
  bool vis = dv <= r; float d = vis ? dv : da;
  if (d > r) discard;
  float k = vis ? 1.0 : 0.33;
  o = d <= w * w + 0.5 ? vec4(uC.rgb, uC.a * k) : vec4(0.04, 0.045, 0.055, 0.75 * uC.a * k); })";

static unsigned compile(const char* vs, const char* fs) {
    auto sh = [](GLenum t, const char* src) {
        unsigned s = gl::CreateShader(t);
        gl::ShaderSource(s, 1, &src, nullptr);
        gl::CompileShader(s);
        GLint ok = 0;
        gl::GetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[1024]; gl::GetShaderInfoLog(s, 1024, nullptr, log); SDL_Log("shader: %s", log); }
        return s;
    };
    unsigned p = gl::CreateProgram();
    unsigned a = sh(GL_VERTEX_SHADER, vs), b = sh(GL_FRAGMENT_SHADER, fs);
    gl::AttachShader(p, a);
    gl::AttachShader(p, b);
    gl::LinkProgram(p);
    gl::DeleteShader(a);
    gl::DeleteShader(b);
    return p;
}

View3D::~View3D() {
    if (!ok_) return;
    clear();
    gl::DeleteBuffers(1, &vbo_);
    gl::DeleteVertexArrays(1, &vao_);
    gl::DeleteBuffers(1, &lvbo_);
    gl::DeleteVertexArrays(1, &lvao_);
    gl::DeleteBuffers(1, &mvbo_);
    gl::DeleteVertexArrays(1, &mvao_);
    gl::DeleteBuffers(1, &fvbo_);        // 11.11.2026 (S37p): the figure's
    gl::DeleteVertexArrays(1, &fvao_);
    drop_mask();   // 02.11.2026 (4.2 rest, F11): the outlines' mask, buffers and programs, if made
    if (ovbo_) gl::DeleteBuffers(1, &ovbo_);
    if (ovao_) gl::DeleteVertexArrays(1, &ovao_);
    if (evao_) gl::DeleteVertexArrays(1, &evao_);
    if (oprog_) gl::DeleteProgram(oprog_);
    if (eprog_) gl::DeleteProgram(eprog_);
    drop_ids();   // 06.11.2026 (box select)
    if (fbo_) { gl::DeleteFramebuffers(1, &fbo_); glDeleteTextures(1, &color_); gl::DeleteRenderbuffers(1, &depth_); }
}

void View3D::drop_ids() {
    if (ifbo_) gl::DeleteFramebuffers(1, &ifbo_);
    if (itex_) glDeleteTextures(1, &itex_);
    if (idepth_) gl::DeleteRenderbuffers(1, &idepth_);
    ifbo_ = itex_ = idepth_ = 0;
    iw_ = ih_ = 0;
}

bool View3D::init() {
    if (ok_) return true;
    prog_ = compile(kVS, kFS);
    lprog_ = compile(kLVS, kLFS);
    gl::GenVertexArrays(1, &vao_);
    gl::GenBuffers(1, &vbo_);
    gl::BindVertexArray(vao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, vbo_);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, p));
    gl::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, uv));
    gl::VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void*)offsetof(Vtx, c));
    gl::VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, n));
    gl::VertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, id));   // 06.11.2026: the number (box select)
    gl::VertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, gp));   // 10.11.2026 (S37j): GameLight
    gl::VertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, zb));   // 12.11.2026 (S45): behind by depth
    gl::VertexAttribPointer(7, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, mv));    // 13.11.2026 (S52): the depth step
    gl::VertexAttribPointer(8, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, cen));
    gl::VertexAttribPointer(9, 1, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, emoff));   // 14.12.2026 (S137): set_emissive
    gl::VertexAttribPointer(10, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, lm));   // 25.12.2026 (S193): set_moves
    for (int i = 0; i < 11; i++) gl::EnableVertexAttribArray(i);
    gl::GenVertexArrays(1, &lvao_);
    gl::GenBuffers(1, &lvbo_);
    gl::BindVertexArray(lvao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, lvbo_);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
    gl::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void*)12);
    gl::EnableVertexAttribArray(0);
    gl::EnableVertexAttribArray(1);
    // 01.11.2026 (item 20): the models of mods - the same vertices as the game's triangles, in a buffer of their own
    gl::GenVertexArrays(1, &mvao_);
    gl::GenBuffers(1, &mvbo_);
    gl::BindVertexArray(mvao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, mvbo_);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, p));
    gl::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, uv));
    gl::VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void*)offsetof(Vtx, c));
    gl::VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, n));
    for (int i = 0; i < 4; i++) gl::EnableVertexAttribArray(i);
    // 11.11.2026 (S37p): the figure (set_figure) - the same vertices, a buffer of its own
    gl::GenVertexArrays(1, &fvao_);
    gl::GenBuffers(1, &fvbo_);
    gl::BindVertexArray(fvao_);
    gl::BindBuffer(GL_ARRAY_BUFFER, fvbo_);
    gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, p));
    gl::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, uv));
    gl::VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void*)offsetof(Vtx, c));
    gl::VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void*)offsetof(Vtx, n));
    for (int i = 0; i < 4; i++) gl::EnableVertexAttribArray(i);
    gl::BindVertexArray(0);
    ok_ = true;
    return true;
}

void View3D::forget_pages() {
    for (auto& kv : pages_) glDeleteTextures(1, &kv.second);
    pages_.clear();
    dirty_ = true;
    clear_figure();   // 11.11.2026 (S37p): its pictures went (its owner sets it again)
}

void View3D::clear() {
    for (auto& kv : pages_) glDeleteTextures(1, &kv.second);
    pages_.clear();
    verts_.clear();
    lbase_.clear();
    batches_.clear();
    tsrc_.clear();
    mods_.clear();
    mod_tris_ = 0;
    lines_.clear();
    outl_.clear();     // 02.11.2026 (4.2 rest, F11): the outlines go with the view (gen() counts it)
    overts_.clear();
    odirty_ = true;
    skin_.clear();
    sv_.clear();
    sn_.clear();
    bone_links_.clear();
    bone_pts_.clear();
    ntris_ = 0;
    dirty_ = true;
    mods_v_.clear();   // 01.11.2026 (item 20): the models of mods go with the view
    mverts_.clear();
    mbatches_.clear();
    mskel_on_ = false;
    hide_game_ = false;
    mdirty_ = true;
    gen_++;
    mesh_gen_++;   // (S37j) the triangles went: a light set on them is not of what comes
    clear_figure();   // 11.11.2026 (S37p): the figure goes with the view
}

unsigned View3D::page(const Vram& v, uint16_t tpage, uint16_t clut) {
    const uint64_t key = ((uint64_t)tpage << 16) | clut;
    auto it = pages_.find(key);
    if (it != pages_.end()) return it->second;
    std::vector<uint32_t> px;
    // (08.11.2026, S22f: the texels with STP set - alpha 0.75: a see-through triangle blends only them, as the PS1; no picture -
    // all of them, a see-through shape in its vertex colour is blended whole)
    if (tpage == 0xFFFF) px.assign(256 * 256, 0xBFFFFFFFu);   // 06.10.2026: no picture (a shape in its vertex colour)
    else v.decode_rect(tpage, clut_x(clut), clut_y(clut), 0, 0, 256, 256, px, 0xBF);
    return put_page(key, px.data());
}

unsigned View3D::put_page(uint64_t key, const uint32_t* px) {
    unsigned t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    pages_[key] = t;
    return t;
}

// 09.11.2026 (S33): a level - its triangles as set_mesh puts a room's (the solid ones first, then the see-through ones; by their
// picture), a picture of pics a page (key 1 << 40 and its place; none - the white page of a shape)
void View3D::set_level(const std::vector<LevelTri>& tris, const std::vector<std::vector<uint32_t>>& pics, bool keep_view) {
    mesh_gen_++;   // (S37j) not a room's triangles: Lit "As in the game" leaves them
    if (keep_view) { verts_.clear(); batches_.clear(); tsrc_.clear(); skin_.clear(); sv_.clear(); sn_.clear(); }
    else clear();
    if (!keep_view)   // every picture now: a triangle shown later (Ceilings) finds its page when pics are gone
        for (size_t i = 0; i < pics.size(); i++)
            if (pics[i].size() == 256 * 256) put_page((1ull << 40) | (uint64_t)i, pics[i].data());
    std::vector<int> order(tris.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        if (tris[a].semi != tris[b].semi) return !tris[a].semi;
        return tris[a].pic < tris[b].pic;
    });
    verts_.reserve(tris.size() * 3);
    tsrc_.reserve(tris.size());
    for (int i : order) {
        const LevelTri& t = tris[i];
        TriSrc s;
        s.tpage = 0;
        s.clut = 0;
        const uint64_t key = t.pic >= 0 ? ((1ull << 40) | (uint64_t)t.pic) : 0xFFFF0000ull;
        auto pg = pages_.find(key);
        if (pg != pages_.end()) s.page = pg->second;
        else if (t.pic >= 0 && t.pic < (int)pics.size() && pics[t.pic].size() == 256 * 256) s.page = put_page(key, pics[t.pic].data());
        else {
            std::vector<uint32_t> white(256 * 256, 0xBFFFFFFFu);
            s.page = put_page(0xFFFF0000ull, white.data());
        }
        s.semi = t.semi;
        s.mode = t.mode;
        float p[3][3];
        for (int k = 0; k < 3; k++) to_view(t.p[k][0], t.p[k][1], t.p[k][2], p[k]);
        float e1[3], e2[3], n[3];
        for (int k = 0; k < 3; k++) { e1[k] = p[1][k] - p[0][k]; e2[k] = p[2][k] - p[0][k]; }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        for (int j = 0; j < 3; j++) {
            Vtx x;
            memcpy(x.p, p[j], sizeof x.p);
            s.u[j] = t.u[j];
            s.v[j] = t.v[j];
            x.c[0] = t.rgb[j] & 0xFF; x.c[1] = (t.rgb[j] >> 8) & 0xFF; x.c[2] = (t.rgb[j] >> 16) & 0xFF; x.c[3] = 255;
            memcpy(x.n, n, sizeof n);
            x.id = (float)i;
            verts_.push_back(x);
        }
        tsrc_.push_back(s);
    }
    rebatch();
    lbase_.resize(verts_.size() * 3);
    for (size_t i = 0; i < verts_.size(); i++) memcpy(&lbase_[i * 3], verts_[i].p, sizeof verts_[i].p);
    ntris_ = (int)tris.size();
    lit = false;
    if (!keep_view) fit();
    dirty_ = true;
}

// 09.11.2026 (S35): the rooms of a level moved by hand - their triangles shifted in place while the hold lasts (a game mm is
// 0.001 of the view's metre, its Y and Z the other way)
void View3D::level_shift(const std::vector<int>& grp, const std::vector<float>& d) {
    if (lbase_.size() != verts_.size() * 3) return;
    const int ng = (int)(d.size() / 3);
    for (size_t i = 0; i < verts_.size(); i++) {
        Vtx& x = verts_[i];
        const int id = (int)x.id, g = id >= 0 && id < (int)grp.size() ? grp[id] : -1;
        const float* b = &lbase_[i * 3];
        if (g >= 0 && g < ng) {
            x.p[0] = b[0] + d[3 * g] * 0.001f;
            x.p[1] = b[1] - d[3 * g + 1] * 0.001f;
            x.p[2] = b[2] - d[3 * g + 2] * 0.001f;
        } else memcpy(x.p, b, sizeof x.p);
    }
    dirty_ = true;
}

// 25.12.2026 (S193): view3d.h
void View3D::set_moves(const std::vector<int>& of, const std::vector<float>& mv, const std::vector<int>& lof, const std::vector<float>& ld,
                       const std::vector<std::pair<int, int>>& more) {
    const size_t nb = tsrc_.size() * 3;   // set_mesh's; the rest - what a call before this one drew once more
    if (verts_.size() > nb) {
        verts_.resize(nb);
        while (!batches_.empty() && batches_.back().first >= (int)nb) batches_.pop_back();
        dirty_ = true;
    }
    if (verts_.size() < nb) return;
    if (mbase_gen_ != mesh_gen_) {
        if (of.empty()) return;
        mbase_.resize(verts_.size() * 9);
        for (size_t i = 0; i < verts_.size(); i++) {
            memcpy(&mbase_[i * 9], verts_[i].p, 3 * sizeof(float));
            memcpy(&mbase_[i * 9 + 3], verts_[i].n, 3 * sizeof(float));
            memcpy(&mbase_[i * 9 + 6], verts_[i].cen, 3 * sizeof(float));
        }
        mbase_gen_ = mesh_gen_;
    }
    const int nm = (int)(mv.size() / 12), nl = (int)(ld.size() / 3);
    auto put = [&](Vtx& x, const float* b, int m, int l) {
        memcpy(x.lm, b, sizeof x.lm);   // the place it was baked at
        if (l >= 0 && l < nl) {
            x.lm[0] += ld[(size_t)l * 3] * 0.001f;
            x.lm[1] -= ld[(size_t)l * 3 + 1] * 0.001f;
            x.lm[2] -= ld[(size_t)l * 3 + 2] * 0.001f;
        }
        if (m == -2) {   // not drawn: past the far plane, no area
            x.p[0] = x.p[1] = x.p[2] = 1e7f;
            return;
        }
        if (m < 0 || m >= nm) {
            memcpy(x.p, b, sizeof x.p);
            memcpy(x.n, b + 3, sizeof x.n);
            memcpy(x.cen, b + 6, sizeof x.cen);
            return;
        }
        const float* R = &mv[(size_t)m * 12];
        // the view's axes: x, -y, -z, in metres - the turn's terms between x and the others change their sign
        auto turn = [&](const float* q, float* o) {
            o[0] = R[0] * q[0] - R[1] * q[1] - R[2] * q[2];
            o[1] = -R[3] * q[0] + R[4] * q[1] + R[5] * q[2];
            o[2] = -R[6] * q[0] + R[7] * q[1] + R[8] * q[2];
        };
        turn(b, x.p);
        turn(b + 3, x.n);
        turn(b + 6, x.cen);
        const float T[3] = {R[9] * 0.001f, -R[10] * 0.001f, -R[11] * 0.001f};
        for (int q = 0; q < 3; q++) {
            x.p[q] += T[q];
            if (x.mv[0] != 0 || x.mv[1] != 0 || x.mv[2] != 0) x.cen[q] += T[q];
        }
    };
    for (size_t i = 0; i < nb; i++) {
        Vtx& x = verts_[i];
        const size_t id = (size_t)(x.id + 0.5f);
        put(x, &mbase_[i * 9], id < of.size() ? of[id] : -1, id < lof.size() ? lof[id] : -1);
    }
    if (!more.empty()) {
        if (mid_gen_ != mesh_gen_) {
            mid_gen_ = mesh_gen_;
            mid_.clear();
            for (size_t i = 0; i < tsrc_.size(); i++) mid_.push_back({(int)(verts_[i * 3].id + 0.5f), (int)i});
            std::sort(mid_.begin(), mid_.end());
        }
        const size_t nbat = batches_.size();
        for (const auto& q : more)
            for (auto it = std::lower_bound(mid_.begin(), mid_.end(), std::make_pair(q.first, -1)); it != mid_.end() && it->first == q.first; ++it) {
                const int v0 = it->second * 3;
                size_t b = 0;   // its batch
                while (b < nbat && !(v0 >= batches_[b].first && v0 < batches_[b].first + batches_[b].count)) b++;
                if (b >= nbat) continue;
                for (int k = 0; k < 3; k++) {
                    Vtx x = verts_[(size_t)(v0 + k)];
                    put(x, &mbase_[(size_t)(v0 + k) * 9], q.second, (size_t)q.first < lof.size() ? lof[(size_t)q.first] : -1);
                    verts_.push_back(x);
                }
                Batch B = batches_[b];
                B.first = (int)verts_.size() - 3;
                B.count = 3;
                const Batch& L = batches_.back();
                if (batches_.size() > nbat && L.tex == B.tex && L.semi == B.semi && L.mode == B.mode && L.back == B.back && L.ghost == B.ghost &&
                    L.mod == B.mod && L.texrule == B.texrule && L.opq == B.opq && L.tpage == B.tpage && L.clut == B.clut && L.first + L.count == B.first)
                    batches_.back().count += 3;
                else batches_.push_back(B);
            }
    }
    if (of.empty()) mbase_gen_ = 0;
    dirty_ = true;
}

void View3D::set_move_light(const std::vector<int>& poly, const std::vector<float>& live, const std::vector<uint8_t>& stands) {
    if (!poly.empty() && game_map_) {
        for (Vtx& x : verts_) {
            const size_t i = (size_t)(x.id + 0.5f);
            if (i >= poly.size() || poly[i] < 0 || poly[i] >= 65536) continue;
            const int f = ((int)(x.gp / 65536.f) & 63) | (i < stands.size() && stands[i] ? 64 : 0);   // (S194)
            const float g = (float)(f * 65536 + poly[i]);
            if (g != x.gp) {
                x.gp = g;
                dirty_ = true;
            }
        }
    }
    if (live_row_ >= 0 && lm_tab_ && live.size() == (size_t)1024 * 4) {
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, lm_tab_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, live_row_, 1024, 1, GL_RGBA, GL_FLOAT, live.data());
        glBindTexture(GL_TEXTURE_2D, 0);
    }
}

void View3D::set_mesh(const std::vector<MTri>& tris, const Vram& v, bool keep_view, const std::vector<TriFx>* fx) {
    mesh_gen_++;
    if (keep_view) { verts_.clear(); batches_.clear(); tsrc_.clear(); skin_.clear(); sv_.clear(); sn_.clear(); }   // mods_ stay
    else clear();
    // 06.11.2026: the marks of each triangle (by its place in tris)
    auto fx_of = [&](const MTri* t) -> const TriFx* {
        const size_t i = (size_t)(t - tris.data());
        return fx && i < fx->size() ? &(*fx)[i] : nullptr;
    };
    auto ghost = [&](const MTri* t) { const TriFx* f = fx_of(t); return f && f->ghost; };
    // порядок: непрозрачные, затем полупрозрачные; внутри — по странице/палитре (06.11.2026: ghosts after all of them)
    std::vector<const MTri*> order;
    for (auto& t : tris) order.push_back(&t);
    std::stable_sort(order.begin(), order.end(), [&](const MTri* a, const MTri* b) {
        const bool ga = ghost(a), gb = ghost(b);
        if (ga != gb) return !ga;
        bool sa = a->code & 2, sb = b->code & 2;
        if (sa != sb) return !sa;
        if (a->tpage != b->tpage) return a->tpage < b->tpage;
        return a->clut < b->clut;
    });
    // a two-sided one's back: the same corners the other way round, after all the others (the view draws it while it culls)
    auto put = [&](const MTri* t, bool back) {
        const TriFx* f = fx_of(t);
        TriSrc s;
        s.tpage = t->tpage;
        s.clut = t->clut;
        s.page = page(v, t->tpage, t->clut);
        s.semi = (t->code & 2) != 0;
        s.mode = (t->tpage >> 5) & 3;
        s.back = back;
        s.ghost = f && f->ghost;
        s.texrule = back && f && f->tex_two && !f->two_sided;   // (S36) gone under a camera of the game
        s.opq = t->opq != 0;   // (S47) Opaque
        float p[3][3];
        for (int k = 0; k < 3; k++) to_view(t->v[k].x, t->v[k].y, t->v[k].z, p[k]);
        float e1[3], e2[3], n[3];
        for (int i = 0; i < 3; i++) { e1[i] = p[1][i] - p[0][i]; e2[i] = p[2][i] - p[0][i]; }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        if (back) for (float& c : n) c = -c;
        float mv[3] = {0, 0, 0}, cen[3] = {0, 0, 0};   // (S52) the depth step of its move
        if (f && (f->mv[0] != 0 || f->mv[1] != 0 || f->mv[2] != 0)) {
            to_view(f->mv[0], f->mv[1], f->mv[2], mv);
            for (int i = 0; i < 3; i++) cen[i] = (p[0][i] + p[1][i] + p[2][i]) / 3.0f;
        }
        for (int j = 0; j < 3; j++) {
            const int k = back ? (j == 0 ? 0 : 3 - j) : j;   // the back: 0 2 1
            Vtx x;
            memcpy(x.p, p[k], sizeof x.p);
            s.u[j] = t->v[k].u;
            s.v[j] = t->v[k].v;
            x.c[0] = t->rgb[k] & 0xFF; x.c[1] = (t->rgb[k] >> 8) & 0xFF; x.c[2] = (t->rgb[k] >> 16) & 0xFF; x.c[3] = 255;
            memcpy(x.n, n, sizeof n);
            x.id = (float)(t - tris.data());
            x.zb = f && f->zback ? 1.0f : 0.0f;   // (S45) a twin that loses: behind by depth, in place
            if (f && f->sn) {   // (S113) its corner's smoothed normal (game axes -> the view's: x, -y, -z), the back's the other way
                const float sg = back ? -1.0f : 1.0f;
                x.n[0] = sg * f->n[k][0];
                x.n[1] = -sg * f->n[k][1];
                x.n[2] = -sg * f->n[k][2];
                x.zb += 2.0f;
            }
            memcpy(x.mv, mv, sizeof mv);
            memcpy(x.cen, cen, sizeof cen);
            verts_.push_back(x);
        }
        tsrc_.push_back(s);
    };
    std::vector<const MTri*> backs;
    int drawn = 0;
    for (const MTri* t : order) {
        put(t, false);
        const TriFx* f = fx_of(t);
        if (f && !f->one && (f->two_sided || f->tex_two)) backs.push_back(t);   // (S77) one - only its front
        drawn += f && f->ghost ? 0 : 1;
    }
    for (const MTri* t : backs) put(t, true);
    rebatch();
    ntris_ = drawn;
    lit = false;
    if (!keep_view) fit();
    dirty_ = true;
}

void View3D::set_actor(const Model& m, const Vram& v) {
    clear();
    std::vector<const APrim*> order;
    for (auto& p : m.prims) order.push_back(&p);
    std::stable_sort(order.begin(), order.end(), [](const APrim* a, const APrim* b) {
        if (a->tpage != b->tpage) return a->tpage < b->tpage;
        return a->clut < b->clut;
    });
    for (const APrim* p : order) {
        TriSrc s;
        s.tpage = p->tpage;
        s.clut = p->clut;
        s.page = page(v, p->tpage, p->clut);
        s.semi = false;
        s.mode = 0;
        for (int k = 0; k < 3; k++) {
            int vi = p->vi[k] < m.verts.size() ? p->vi[k] : 0;
            Vtx x{};
            s.u[k] = (uint8_t)(p->uv[k] & 0xFF);
            s.v[k] = (uint8_t)(p->uv[k] >> 8);
            x.c[0] = x.c[1] = x.c[2] = 128; x.c[3] = 255;
            verts_.push_back(x);
            skin_.push_back(SkinV{vi, m.vbone[vi]});
        }
        tsrc_.push_back(s);
    }
    rebatch();
    sv_ = m.verts;
    sn_ = m.norms;
    for (size_t i = 0; i < m.bones.size(); i++)
        if (m.bones[i].parent >= 0) bone_links_.push_back({m.bones[i].parent, (int)i});
    ntris_ = (int)m.prims.size();
    lit = true;
    std::vector<BoneXf> rest;
    rest_bones(m, rest);
    pose_actor(rest);
    fit();
}

// a triangle inside a window of mods takes its picture: UV over the window as over the game's texels (u - u0 + 0.5 of its
// width); else its page (u + 0.5 of 256). The order of the triangles stays (the skin of a model is by it)
void View3D::rebatch() {
    if (verts_.size() > tsrc_.size() * 3) verts_.resize(tsrc_.size() * 3);   // 25.12.2026 (S193): set_moves's second copies
    batches_.clear();
    mod_tris_ = 0;
    for (size_t i = 0; i < tsrc_.size(); i++) {
        const TriSrc& s = tsrc_[i];
        const ModTex* m = nullptr;
        for (const ModTex& w : mods_) {
            if (w.tpage != s.tpage || w.clut != s.clut) continue;
            bool in = true;
            for (int k = 0; k < 3 && in; k++) in = s.u[k] >= w.u0 && s.u[k] <= w.u1 && s.v[k] >= w.v0 && s.v[k] <= w.v1;
            if (in) { m = &w; break; }
        }
        for (int k = 0; k < 3; k++) {
            Vtx& x = verts_[i * 3 + k];
            if (m) {
                x.uv[0] = (s.u[k] - m->u0 + 0.5f) / (m->u1 - m->u0 + 1);
                x.uv[1] = (s.v[k] - m->v0 + 0.5f) / (m->v1 - m->v0 + 1);
            } else {
                x.uv[0] = (s.u[k] + 0.5f) / 256.0f;
                x.uv[1] = (s.v[k] + 0.5f) / 256.0f;
            }
        }
        const unsigned tex = m ? m->tex : s.page;
        if (m) mod_tris_++;
        const bool opq = s.opq && !m;   // (S47) Opaque: the page's texels 0000 (a picture of mods keeps its own alpha)
        if (batches_.empty() || batches_.back().tex != tex || batches_.back().semi != s.semi || batches_.back().mode != s.mode ||
            batches_.back().back != s.back || batches_.back().ghost != s.ghost || batches_.back().texrule != s.texrule ||
            batches_.back().opq != opq)
            batches_.push_back(Batch{tex, (int)i * 3, 0, s.semi, s.mode, s.back, s.ghost, m != nullptr, s.texrule, opq, s.tpage, s.clut,
                                     {m ? (float)(m->u1 - m->u0 + 1) : 256.f, m ? (float)(m->v1 - m->v0 + 1) : 256.f,
                                      m ? (float)m->u0 : 0.f, m ? (float)m->v0 : 0.f}});   // (S129) its texture's page
        batches_.back().count += 3;
    }
    dirty_ = true;
}

std::string View3D::tri_debug(int id) {
    std::string r;
    for (size_t i = 0; i < tsrc_.size() && i * 3 + 2 < verts_.size(); i++) {
        if ((int)lroundf(verts_[i * 3].id) != id) continue;
        const TriSrc& s = tsrc_[i];
        const Vtx* x = &verts_[i * 3];
        r += strfmt("view triangle %d%s: page %04X clut %04X uv %d,%d %d,%d %d,%d -> %.4f,%.4f %.4f,%.4f %.4f,%.4f, colours %02X%02X%02X %02X%02X%02X "
                    "%02X%02X%02X, semi %d mode %d, its page %u", (int)i, s.back ? " (back)" : "", s.tpage, s.clut, s.u[0], s.v[0], s.u[1], s.v[1], s.u[2],
                    s.v[2], x[0].uv[0], x[0].uv[1], x[1].uv[0], x[1].uv[1], x[2].uv[0], x[2].uv[1], x[0].c[0], x[0].c[1], x[0].c[2], x[1].c[0], x[1].c[1],
                    x[1].c[2], x[2].c[0], x[2].c[1], x[2].c[2], (int)s.semi, s.mode, s.page);
        for (size_t b = 0; b < batches_.size(); b++) {
            const Batch& B = batches_[b];
            if ((int)i * 3 < B.first || (int)i * 3 >= B.first + B.count) continue;
            r += strfmt("; batch %d of %d: picture %u%s, mod %d back %d ghost %d texrule %d", (int)b, (int)batches_.size(), B.tex,
                        B.tex == s.page ? " (its page)" : " (NOT its page)", (int)B.mod, (int)B.back, (int)B.ghost, (int)B.texrule);
            if (!ok_) break;
            GLint tw = 0, th = 0;
            glBindTexture(GL_TEXTURE_2D, B.tex);
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &tw);
            glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &th);
            if (tw <= 0 || th <= 0 || tw > 4096 || th > 4096) break;
            std::vector<uint32_t> px((size_t)tw * th);
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
            float lo[2] = {1, 1}, hi[2] = {0, 0};
            for (int k = 0; k < 3; k++)
                for (int a = 0; a < 2; a++) { lo[a] = std::min(lo[a], x[k].uv[a]); hi[a] = std::max(hi[a], x[k].uv[a]); }
            double sum[4] = {0, 0, 0, 0};
            int n = 0;
            for (int yy = std::max(0, (int)floorf(lo[1] * th)); yy <= std::min(th - 1, (int)floorf(hi[1] * th)); yy++)
                for (int xx = std::max(0, (int)floorf(lo[0] * tw)); xx <= std::min(tw - 1, (int)floorf(hi[0] * tw)); xx++, n++) {
                    const uint32_t c = px[(size_t)yy * tw + xx];
                    for (int k = 0; k < 4; k++) sum[k] += (c >> (8 * k)) & 0xFF;
                }
            if (n) r += strfmt(", %dx%d, under its UV %d texels, mean %.0f %.0f %.0f alpha %.0f", tw, th, n, sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n);
            break;
        }
        r += "\n";
    }
    return r;
}

void View3D::set_mod_tex(const std::vector<ModTex>& m) {
    auto same = [](const ModTex& a, const ModTex& b) {
        return a.tpage == b.tpage && a.clut == b.clut && a.u0 == b.u0 && a.v0 == b.v0 && a.u1 == b.u1 && a.v1 == b.v1 && a.tex == b.tex;
    };
    if (m.size() == mods_.size() && std::equal(m.begin(), m.end(), mods_.begin(), same)) return;
    mods_ = m;
    rebatch();
}

// 11.11.2026 (S37p): the figure over the view - its triangles by picture (a window of mods over its page, else the page), in
// the view's space
void View3D::set_figure(const std::vector<FigTri>& tris, const Vram& v) {
    clear_figure();
    if (!ok_) return;
    struct One { unsigned tex; const ModTex* m; const FigTri* t; };
    std::vector<One> all;
    all.reserve(tris.size());
    for (const FigTri& t : tris) {
        const ModTex* m = nullptr;
        for (const ModTex& w : mods_) {
            if (w.tpage != t.tpage || w.clut != t.clut) continue;
            bool in = true;
            for (int k = 0; k < 3 && in; k++) in = t.u[k] >= w.u0 && t.u[k] <= w.u1 && t.v[k] >= w.v0 && t.v[k] <= w.v1;
            if (in) { m = &w; break; }
        }
        all.push_back(One{m ? m->tex : page(v, t.tpage, t.clut), m, &t});
    }
    std::stable_sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.tex < b.tex; });
    fverts_.reserve(all.size() * 3);
    for (const One& o : all) {
        if (fbatches_.empty() || fbatches_.back().tex != o.tex) fbatches_.push_back(FigBatch{o.tex, (int)fverts_.size(), 0});
        for (int k = 0; k < 3; k++) {
            Vtx x{};
            to_view(o.t->p[k][0], o.t->p[k][1], o.t->p[k][2], x.p);
            x.n[0] = o.t->n[k][0]; x.n[1] = -o.t->n[k][1]; x.n[2] = -o.t->n[k][2];
            if (o.m) {
                x.uv[0] = (o.t->u[k] - o.m->u0 + 0.5f) / (o.m->u1 - o.m->u0 + 1);
                x.uv[1] = (o.t->v[k] - o.m->v0 + 0.5f) / (o.m->v1 - o.m->v0 + 1);
            } else {
                x.uv[0] = (o.t->u[k] + 0.5f) / 256.0f;
                x.uv[1] = (o.t->v[k] + 0.5f) / 256.0f;
            }
            x.c[0] = x.c[1] = x.c[2] = 128;
            x.c[3] = 255;
            fverts_.push_back(x);
        }
        fbatches_.back().count += 3;
    }
}

void View3D::pose_actor(const std::vector<BoneXf>& b) {
    for (size_t i = 0; i < skin_.size(); i++) {
        const SkinV& s = skin_[i];
        if (s.bone >= (int)b.size()) continue;
        const BoneXf& x = b[s.bone];
        float v[3] = {(float)sv_[s.vi][0], (float)sv_[s.vi][1], (float)sv_[s.vi][2]}, w[3];
        mulv(x.r, v, w);
        to_view(w[0] + x.t[0], w[1] + x.t[1], w[2] + x.t[2], verts_[i].p);
        float n[3] = {(float)sn_[s.vi][0], (float)sn_[s.vi][1], (float)sn_[s.vi][2]}, nn[3];
        mulv(x.r, n, nn);
        verts_[i].n[0] = nn[0]; verts_[i].n[1] = -nn[1]; verts_[i].n[2] = -nn[2];
    }
    bone_pts_.clear();
    for (auto& l : bone_links_) {
        float a[3], c[3];
        to_view(b[l.first].t[0], b[l.first].t[1], b[l.first].t[2], a);
        to_view(b[l.second].t[0], b[l.second].t[1], b[l.second].t[2], c);
        bone_pts_.insert(bone_pts_.end(), {a[0], a[1], a[2], 1.0f, 0.8f, 0.1f, c[0], c[1], c[2], 1.0f, 0.3f, 0.1f});
    }
    dirty_ = true;
    pose_mods(b);
}

// 01.11.2026 (STUDIO_REVIEW_1101 item 20): the models of mods
void View3D::set_mod_geo(std::vector<ModVtx> v, std::vector<ModBatch> b, const ModSkel* skel) {
    mods_v_ = std::move(v);
    mbatches_ = std::move(b);
    mskel_on_ = skel != nullptr;
    if (skel) mskel_ = *skel;
    mverts_.resize(mods_v_.size());
    for (size_t i = 0; i < mods_v_.size(); i++) {
        const ModVtx& s = mods_v_[i];
        Vtx& x = mverts_[i];
        to_view(s.p[0], s.p[1], s.p[2], x.p);
        x.n[0] = s.n[0]; x.n[1] = -s.n[1]; x.n[2] = -s.n[2];
        x.uv[0] = s.uv[0]; x.uv[1] = s.uv[1];
        memcpy(x.c, s.c, 4);
    }
    mdirty_ = true;
}

// as the game moves a model of mods on a skeleton (dc_meshrep.cpp retarget, transform_inst): the bones turn as the game's, their
// joints stand where the glTF has them (its own proportions; a joint it has not - the game's offset from the parent's);
// a vertex follows its bones by weight: R (p - J') + T'
void View3D::pose_mods(const std::vector<BoneXf>& b) {
    if (!mskel_on_ || mods_v_.empty()) return;
    const size_t nb = std::min(std::min(b.size(), mskel_.parent.size()), std::min(mskel_.rest.size(), (size_t)64));
    if (!nb) return;
    std::vector<std::array<float, 3>> Jn(nb), Tn(nb);
    int root = 0;
    for (size_t f = 0; f < nb; f++) {
        const int par = mskel_.parent[f];
        const bool hp = par >= 0 && par < (int)f;
        if (!hp && f && mskel_.parent[(size_t)root] >= 0) root = (int)f;
        for (int k = 0; k < 3; k++)
            Jn[f][k] = mskel_.jhave[f] ? mskel_.jpos[f][k] : (hp ? Jn[(size_t)par][k] + mskel_.rest[f][k] - mskel_.rest[(size_t)par][k] : mskel_.rest[f][k]);
        float d[3];
        const float* R = hp ? b[(size_t)par].r.m : b[f].r.m;
        for (int k = 0; k < 3; k++) d[k] = hp ? Jn[f][k] - Jn[(size_t)par][k] : Jn[f][k] - mskel_.rest[f][k];
        for (int r = 0; r < 3; r++) Tn[f][r] = (hp ? Tn[(size_t)par][r] : b[f].t[r]) + R[r * 3] * d[0] + R[r * 3 + 1] * d[1] + R[r * 3 + 2] * d[2];
    }
    for (size_t i = 0; i < mods_v_.size(); i++) {
        const ModVtx& s = mods_v_[i];
        float v[3] = {0, 0, 0}, n[3] = {0, 0, 0}, ws = 0;
        for (int k = 0; k < 4; k++) {
            const float w = s.jw[k];
            if (w <= 0) continue;
            const size_t bi = s.jb[k] < nb ? s.jb[k] : (size_t)root;
            const float* R = b[bi].r.m;
            const float l[3] = {s.p[0] - Jn[bi][0], s.p[1] - Jn[bi][1], s.p[2] - Jn[bi][2]};
            for (int r = 0; r < 3; r++) {
                v[r] += w * (R[r * 3] * l[0] + R[r * 3 + 1] * l[1] + R[r * 3 + 2] * l[2] + Tn[bi][r]);
                n[r] += w * (R[r * 3] * s.n[0] + R[r * 3 + 1] * s.n[1] + R[r * 3 + 2] * s.n[2]);
            }
            ws += w;
        }
        if (ws <= 0) continue;
        to_view(v[0] / ws, v[1] / ws, v[2] / ws, mverts_[i].p);
        mverts_[i].n[0] = n[0]; mverts_[i].n[1] = -n[1]; mverts_[i].n[2] = -n[2];
    }
    mdirty_ = true;
}

void View3D::set_lines2(const std::vector<float>& l) {
    lines2_.clear();
    for (size_t i = 0; i + 5 < l.size(); i += 6) {
        float p[3];
        to_view(l[i], l[i + 1], l[i + 2], p);
        lines2_.insert(lines2_.end(), {p[0], p[1], p[2], l[i + 3], l[i + 4], l[i + 5]});
    }
}

void View3D::set_lines(const std::vector<float>& l) {
    lines_.clear();
    for (size_t i = 0; i + 5 < l.size(); i += 6) {
        float p[3];
        to_view(l[i], l[i + 1], l[i + 2], p);
        lines_.insert(lines_.end(), {p[0], p[1], p[2], l[i + 3], l[i + 4], l[i + 5]});
    }
}

// 02.11.2026 (4.2 rest, F11): the outlines in view space, each one's range and box (its corners give its place on the screen)
void View3D::set_outlines(const std::vector<Outline>& o) {
    outl_.clear();
    overts_.clear();
    // 02.11.2026 (4.2 rest, b2b fixes): the outlines of one look (width and colour: a group's picks) in one draw - one mask and one
    // line pass around them all, in the order their first one came
    std::vector<bool> done(o.size(), false);
    for (size_t a = 0; a < o.size(); a++) {
        if (done[a]) continue;
        OutlineDraw d;
        d.first = (int)(overts_.size() / 9);   // (S52) a corner: its place, its polygon's move, the triangle's middle
        d.px = std::clamp(o[a].px, 1, 4);
        memcpy(d.col, o[a].col, sizeof d.col);
        for (int k = 0; k < 3; k++) { d.lo[k] = 1e30f; d.hi[k] = -1e30f; }
        for (size_t b = a; b < o.size(); b++) {
            const Outline& s = o[b];
            if (done[b] || std::clamp(s.px, 1, 4) != d.px || memcmp(s.col, d.col, sizeof d.col) != 0) continue;
            done[b] = true;
            const size_t n = s.tris.size() / 9 * 9;
            const bool smv = s.mv.size() >= n;
            for (size_t t = 0; t < n; t += 9) {
                float p[3][3], mv[3] = {0, 0, 0}, cen[3] = {0, 0, 0};
                for (int c = 0; c < 3; c++) to_view(s.tris[t + c * 3], s.tris[t + c * 3 + 1], s.tris[t + c * 3 + 2], p[c]);
                if (smv && (s.mv[t] != 0 || s.mv[t + 1] != 0 || s.mv[t + 2] != 0)) {
                    to_view(s.mv[t], s.mv[t + 1], s.mv[t + 2], mv);
                    for (int k = 0; k < 3; k++) cen[k] = (p[0][k] + p[1][k] + p[2][k]) / 3.0f;
                }
                for (int c = 0; c < 3; c++) {
                    for (int k = 0; k < 3; k++) { overts_.push_back(p[c][k]); d.lo[k] = std::min(d.lo[k], p[c][k]); d.hi[k] = std::max(d.hi[k], p[c][k]); }
                    overts_.insert(overts_.end(), mv, mv + 3);
                    overts_.insert(overts_.end(), cen, cen + 3);
                }
            }
        }
        d.count = (int)(overts_.size() / 9) - d.first;
        if (d.count) outl_.push_back(d);
    }
    odirty_ = true;
}

std::string View3D::outline_info() const {
    std::string s = strfmt("outlines %d, mask %s\n", (int)outl_.size(), mfbo_ ? "made" : mask_bad_ ? "failed" : "not made");
    for (const OutlineDraw& d : outl_)
        s += strfmt("  %d triangles, line %d px, colour %.2f %.2f %.2f alpha %.2f, box on the last frame x %d..%d y %d..%d\n", d.count / 3, d.px,
                    d.col[0], d.col[1], d.col[2], d.col[3], d.box[0], d.box[2], d.box[1], d.box[3]);
    return s;
}

void View3D::drop_mask() {
    if (mfbo_) gl::DeleteFramebuffers(1, &mfbo_);
    if (mtex_) glDeleteTextures(1, &mtex_);
    mfbo_ = mtex_ = 0;
}

// each outline inside its box on the screen (GL pixels, from the bottom): the mask cleared there, its triangles drawn into it
// twice (all; through the picture's depth), the line drawn around it over the picture (alpha of the picture kept)
void View3D::draw_outlines(const float m[16], int w, int h) {
    if (outl_.empty() || mask_bad_) return;
    if (!oprog_) {
        oprog_ = compile(kOVS, kOFS);
        eprog_ = compile(kEVS, kEFS);
        gl::GenVertexArrays(1, &ovao_);
        gl::GenBuffers(1, &ovbo_);
        gl::BindVertexArray(ovao_);
        gl::BindBuffer(GL_ARRAY_BUFFER, ovbo_);
        gl::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 36, (void*)0);
        gl::VertexAttribPointer(7, 3, GL_FLOAT, GL_FALSE, 36, (void*)12);   // 13.11.2026 (S52): the depth step of the picture
        gl::VertexAttribPointer(8, 3, GL_FLOAT, GL_FALSE, 36, (void*)24);
        gl::EnableVertexAttribArray(0);
        gl::EnableVertexAttribArray(7);
        gl::EnableVertexAttribArray(8);
        gl::GenVertexArrays(1, &evao_);
        odirty_ = true;
    }
    if (!mfbo_) {
        glGenTextures(1, &mtex_);
        glBindTexture(GL_TEXTURE_2D, mtex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl::GenFramebuffers(1, &mfbo_);
        gl::BindFramebuffer(GL_FRAMEBUFFER, mfbo_);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, mtex_, 0);
        gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
        const bool done = gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_);
        if (!done) { drop_mask(); mask_bad_ = true; SDL_Log("view3d: the outlines' mask could not be made"); return; }
    }
    if (odirty_) {
        gl::BindBuffer(GL_ARRAY_BUFFER, ovbo_);
        gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(overts_.size() * sizeof(float)), overts_.data(), GL_DYNAMIC_DRAW);
        odirty_ = false;
    }
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glEnable(GL_SCISSOR_TEST);
    for (OutlineDraw& d : outl_) {
        int x0 = w, y0 = h, x1 = 0, y1 = 0;
        // 02.11.2026 (4.2 rest, b2b fixes): the box's corners in front of the near plane and its edges cut there (a corner behind
        // the eye made it the whole view before; a room-sized piece next to the camera is common)
        float cc[8][4];
        for (int k = 0; k < 8; k++) {
            const float p[3] = {k & 1 ? d.hi[0] : d.lo[0], k & 2 ? d.hi[1] : d.lo[1], k & 4 ? d.hi[2] : d.lo[2]};
            for (int r = 0; r < 4; r++) cc[k][r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
        }
        auto front = [](const float* c) { return c[2] + c[3] >= 0 && c[3] > 1e-6f; };
        auto take = [&](const float* c) {
            const float sx = (c[0] / c[3] * 0.5f + 0.5f) * w, sy = (c[1] / c[3] * 0.5f + 0.5f) * h;
            x0 = std::min(x0, (int)floorf(std::max(-1e6f, sx))); x1 = std::max(x1, (int)ceilf(std::min(1e6f, sx)));
            y0 = std::min(y0, (int)floorf(std::max(-1e6f, sy))); y1 = std::max(y1, (int)ceilf(std::min(1e6f, sy)));
        };
        for (int k = 0; k < 8; k++) {
            if (front(cc[k])) take(cc[k]);
            for (int bit = 1; bit < 8; bit <<= 1) {   // each edge once: k to the corner one bit up
                const int j = k | bit;
                if (j == k || front(cc[k]) == front(cc[j])) continue;
                const float a = cc[k][2] + cc[k][3], b = cc[j][2] + cc[j][3], t = a / (a - b);
                float c[4];
                for (int r = 0; r < 4; r++) c[r] = cc[k][r] + (cc[j][r] - cc[k][r]) * t;
                if (c[3] > 1e-6f) take(c);
                else { x0 = 0; y0 = 0; x1 = w; y1 = h; }   // the near plane through the eye (no perspective): the whole view
            }
        }
        const int n = d.px + 1;   // the line and its rim
        auto box = [&](int g, int b[4]) {
            b[0] = std::clamp(x0 - g, 0, w); b[1] = std::clamp(y0 - g, 0, h); b[2] = std::clamp(x1 + g, 0, w); b[3] = std::clamp(y1 + g, 0, h);
            return b[2] > b[0] && b[3] > b[1];
        };
        int mb[4], eb[4];
        const bool on = box(2 * n + 1, mb) && box(n + 1, eb);   // the mask's pixels the line's pixels look at
        d.box[0] = eb[0]; d.box[1] = h - eb[3]; d.box[2] = eb[2]; d.box[3] = h - eb[1];
        if (!on) continue;   // off the view
        gl::BindFramebuffer(GL_FRAMEBUFFER, mfbo_);
        glScissor(mb[0], mb[1], mb[2] - mb[0], mb[3] - mb[1]);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_BLEND);
        gl::UseProgram(oprog_);
        gl::UniformMatrix4fv(gl::GetUniformLocation(oprog_, "uMVP"), 1, GL_FALSE, m);
        gl::Uniform3fv(gl::GetUniformLocation(oprog_, "uDEye"), 1, deye_);   // (S52) the depth step, as the picture
        gl::Uniform1f(gl::GetUniformLocation(oprog_, "uDP"), dp_);
        const GLint cl = gl::GetUniformLocation(oprog_, "uC");
        gl::BindVertexArray(ovao_);
        glDisable(GL_DEPTH_TEST);
        glColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_FALSE);
        gl::Uniform4f(cl, 1, 0, 0, 0);
        glDrawArrays(GL_TRIANGLES, d.first, d.count);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glEnable(GL_POLYGON_OFFSET_FILL);   // the same triangles the picture drew: a hair nearer passes its depth
        glPolygonOffset(-1, -4);
        glColorMask(GL_FALSE, GL_TRUE, GL_FALSE, GL_FALSE);
        gl::Uniform4f(cl, 0, 1, 0, 0);
        glDrawArrays(GL_TRIANGLES, d.first, d.count);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisable(GL_DEPTH_TEST);
        gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glScissor(eb[0], eb[1], eb[2] - eb[0], eb[3] - eb[1]);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gl::UseProgram(eprog_);
        gl::Uniform1i(gl::GetUniformLocation(eprog_, "uM"), 0);
        gl::Uniform1i(gl::GetUniformLocation(eprog_, "uW"), d.px);
        gl::Uniform4f(gl::GetUniformLocation(eprog_, "uC"), d.col[0], d.col[1], d.col[2], d.col[3]);
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, mtex_);
        gl::BindVertexArray(evao_);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    if (culls()) glEnable(GL_CULL_FACE);
    glBindTexture(GL_TEXTURE_2D, 0);
    gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_);
}

void View3D::fit() {
    if (verts_.empty()) return;
    float mn[3] = {1e9f, 1e9f, 1e9f}, mx[3] = {-1e9f, -1e9f, -1e9f};
    for (size_t i = 0; i < verts_.size(); i++) {
        if (i / 3 < tsrc_.size() && tsrc_[i / 3].ghost) continue;   // 06.11.2026: what is not drawn does not size the view
        const Vtx& v = verts_[i];
        for (int k = 0; k < 3; k++) { mn[k] = std::min(mn[k], v.p[k]); mx[k] = std::max(mx[k], v.p[k]); }
    }
    if (mn[0] > mx[0]) return;
    float r = 0;
    for (int k = 0; k < 3; k++) { center_[k] = (mn[k] + mx[k]) / 2; target_[k] = center_[k]; r = std::max(r, (mx[k] - mn[k]) / 2); }
    radius_ = std::max(r, 0.05f);
    dist_ = radius_ * 2.6f;
    build_grid();
}

void View3D::fit_box(const float a[3], const float b[3]) {
    float p[3], q[3];
    to_view(a[0], a[1], a[2], p);
    to_view(b[0], b[1], b[2], q);
    float r = 0;
    for (int k = 0; k < 3; k++) {
        center_[k] = (p[k] + q[k]) / 2;
        target_[k] = center_[k];
        r = std::max(r, fabsf(q[k] - p[k]) / 2);
    }
    radius_ = std::max(r, 0.5f);
    dist_ = radius_ * 2.4f;
    build_grid();
}

void View3D::build_grid() {
    grid_.clear();
    float step = radius_ > 6 ? 1.0f : radius_ > 1.5f ? 0.5f : 0.1f;
    int n = (int)(radius_ * 1.3f / step) + 1;
    float y = 0;   // пол игры — y = 0
    for (int i = -n; i <= n; i++) {
        float c = i == 0 ? 0.45f : 0.28f;
        grid_.insert(grid_.end(), {center_[0] + i * step, y, center_[2] - n * step, c, c, c, center_[0] + i * step, y, center_[2] + n * step, c, c, c});
        grid_.insert(grid_.end(), {center_[0] - n * step, y, center_[2] + i * step, c, c, c, center_[0] + n * step, y, center_[2] + i * step, c, c, c});
    }
}

// ---------------------------------------------------------------- точка ↔ экран (правка расстановки мышью)
static bool m4_inverse(const float m[16], float o[16]) {
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (fabsf(det) < 1e-12f) return false;
    det = 1.0f / det;
    for (int i = 0; i < 16; i++) o[i] = inv[i] * det;
    return true;
}

bool View3D::project(float gx, float gy, float gz, float& sx, float& sy) const {
    if (vw_ <= 0 || vh_ <= 0) return false;
    float p[3];
    to_view(gx, gy, gz, p);
    float c[4];
    for (int r = 0; r < 4; r++) c[r] = mvp_[r] * p[0] + mvp_[4 + r] * p[1] + mvp_[8 + r] * p[2] + mvp_[12 + r];
    if (c[3] <= 1e-6f) return false;
    sx = (c[0] / c[3] * 0.5f + 0.5f) * vw_;
    sy = (0.5f - c[1] / c[3] * 0.5f) * vh_;
    return true;
}

int View3D::project_poly(const float (*g)[3], int n, float* sx, float* sy) const {
    if (vw_ <= 0 || vh_ <= 0 || n < 3 || n > 4) return 0;
    float c[4][4];
    for (int i = 0; i < n; i++) {
        float p[3];
        to_view(g[i][0], g[i][1], g[i][2], p);
        for (int r = 0; r < 4; r++) c[i][r] = mvp_[r] * p[0] + mvp_[4 + r] * p[1] + mvp_[8 + r] * p[2] + mvp_[12 + r];
    }
    int m = 0;
    auto put = [&](const float* q) {
        sx[m] = (q[0] / q[3] * 0.5f + 0.5f) * vw_;
        sy[m] = (0.5f - q[1] / q[3] * 0.5f) * vh_;
        m++;
    };
    for (int i = 0; i < n; i++) {   // clip z + w >= 0 (the near plane, w > 0 there)
        const float* a = c[i];
        const float* b = c[(i + 1) % n];
        const float da = a[2] + a[3], db = b[2] + b[3];
        if (da >= 0) put(a);
        if ((da >= 0) != (db >= 0)) {
            const float t = da / (da - db);
            float q[4];
            for (int r = 0; r < 4; r++) q[r] = a[r] + (b[r] - a[r]) * t;
            if (q[3] > 1e-6f) put(q);
        }
    }
    return m;
}

bool View3D::unproject(float sx, float sy, float a[3], float b[3]) const {
    if (vw_ <= 0 || vh_ <= 0) return false;
    float inv[16];
    if (!m4_inverse(mvp_, inv)) return false;
    const float nx = sx / vw_ * 2 - 1, ny = 1 - sy / vh_ * 2;
    for (int k = 0; k < 2; k++) {
        const float nz = k == 0 ? -1.0f : 1.0f;
        float w[4];
        for (int r = 0; r < 4; r++) w[r] = inv[r] * nx + inv[4 + r] * ny + inv[8 + r] * nz + inv[12 + r];
        if (fabsf(w[3]) < 1e-9f) return false;
        float* o = k == 0 ? a : b;
        for (int r = 0; r < 3; r++) o[r] = w[r] / w[3];
    }
    return true;
}

bool View3D::ray(float sx, float sy, float o[3], float d[3]) const {
    float a[3], b[3];
    if (!unproject(sx, sy, a, b)) return false;
    const float v[3] = {b[0] - a[0], -(b[1] - a[1]), -(b[2] - a[2])};
    const float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l < 1e-9f) return false;
    o[0] = a[0] * 1000.0f; o[1] = -a[1] * 1000.0f; o[2] = -a[2] * 1000.0f;
    for (int k = 0; k < 3; k++) d[k] = v[k] / l;
    return true;
}

void View3D::focus(float gx, float gy, float gz, float size_mm) {
    to_view(gx, gy, gz, target_);
    if (size_mm > 0) dist_ = std::max(0.05f, size_mm * 0.0016f);
}

void View3D::look_from(const float eye[3], const float target[3]) {
    float e[3], t[3];
    to_view(eye[0], eye[1], eye[2], e);
    to_view(target[0], target[1], target[2], t);
    const float v[3] = {e[0] - t[0], e[1] - t[1], e[2] - t[2]};
    const float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l < 1e-4f) return;
    for (int k = 0; k < 3; k++) target_[k] = t[k];
    dist_ = l;
    pitch_ = std::clamp(asinf(v[1] / l), -1.55f, 1.55f);   // straight down: the look-at's up would fold
    yaw_ = atan2f(v[0], v[2]);
}

bool View3D::ground(float sx, float sy, float gy, float& gx, float& gz) const {
    float a[3], b[3];
    if (!unproject(sx, sy, a, b)) return false;
    const float py = -gy * 0.001f;                    // плоскость в виде (Y вверх, м)
    const float dy = b[1] - a[1];
    if (fabsf(dy) < 1e-9f) return false;
    const float t = (py - a[1]) / dy;
    if (t < 0) return false;
    const float vx = a[0] + (b[0] - a[0]) * t, vz = a[2] + (b[2] - a[2]) * t;
    gx = vx * 1000.0f;
    gz = -vz * 1000.0f;
    return true;
}

void View3D::pan(float dx, float dy) {
    float s = dist_ * 0.0015f;
    float cy = cosf(yaw_), sy = sinf(yaw_);
    target_[0] -= dx * s * cy;
    target_[2] += dx * s * sy;
    target_[1] += dy * s;
}

void View3D::fly(float fwd, float right, float up) {
    const float cp = cosf(pitch_), sp = sinf(pitch_), cy = cosf(yaw_), sy = sinf(yaw_);
    const float f[3] = {-cp * sy, -sp, -cp * cy}, r[3] = {cy, 0, -sy};   // from the eye to the point; to the right
    for (int k = 0; k < 3; k++) target_[k] += f[k] * fwd + r[k] * right;
    target_[1] += up;
}

void View3D::look(float dx, float dy) {
    float e[3] = {target_[0] + dist_ * cosf(pitch_) * sinf(yaw_), target_[1] + dist_ * sinf(pitch_), target_[2] + dist_ * cosf(pitch_) * cosf(yaw_)};
    yaw_ -= dx * 0.006f;
    pitch_ = std::clamp(pitch_ + dy * 0.006f, -1.5f, 1.5f);
    target_[0] = e[0] - dist_ * cosf(pitch_) * sinf(yaw_);
    target_[1] = e[1] - dist_ * sinf(pitch_);
    target_[2] = e[2] - dist_ * cosf(pitch_) * cosf(yaw_);
}

void View3D::pivot_ahead(float d) {
    const float e[3] = {target_[0] + dist_ * cosf(pitch_) * sinf(yaw_), target_[1] + dist_ * sinf(pitch_), target_[2] + dist_ * cosf(pitch_) * cosf(yaw_)};
    dist_ = std::max(0.05f, d);
    target_[0] = e[0] - dist_ * cosf(pitch_) * sinf(yaw_);
    target_[1] = e[1] - dist_ * sinf(pitch_);
    target_[2] = e[2] - dist_ * cosf(pitch_) * cosf(yaw_);
}

void View3D::eye_mm(float g[3]) const {
    const float e[3] = {target_[0] + dist_ * cosf(pitch_) * sinf(yaw_), target_[1] + dist_ * sinf(pitch_), target_[2] + dist_ * cosf(pitch_) * cosf(yaw_)};
    g[0] = e[0] * 1000.0f; g[1] = -e[1] * 1000.0f; g[2] = -e[2] * 1000.0f;
}

void View3D::upload() {
    gl::BindBuffer(GL_ARRAY_BUFFER, vbo_);
    gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts_.size() * sizeof(Vtx)), verts_.data(), GL_DYNAMIC_DRAW);
    dirty_ = false;
}

// 10.11.2026 (S37j): the game's light of the room - each triangle's polygon of the map and its flags into its vertices, the map,
// the table of polygons and the fixtures into textures, the moon into the view's space
void View3D::set_game_light(const GameLight& g) {
    if (!ok_) return;
    const bool have = g.W > 0 && g.H > 0 && g.TH > 0 && g.E.size() >= (size_t)g.W * g.H * 4 &&
                      g.T.size() >= (size_t)1024 * g.TH * 4;
    // 14.12.2026 (S139b): a live map - a smoothed triangle takes it as any other (the game, while the room's relight is live)
    game_map_ = have;
    game_th_ = have ? g.TH : 0;
    set_game_marks(g.poly, g.flag);
    for (int q = 0; q < 3; q++) gamb_[q] = have ? std::max(0.0f, g.amb[q]) : 0.0f;   // (S125c) the light of a back
    static const bool live_on = [] { const char* e = SDL_getenv("DCME_VIEW_LIVE"); return !(e && *e == '0'); }();   // (S182)
    live_row_ = have && live_on && g.live.size() == (size_t)1024 * 4 ? g.TH : -1;
    dirty_ = true;
    auto tex = [](unsigned& t, GLint filter) {
        if (!t) glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    };
    gl::ActiveTexture(GL_TEXTURE0);
    if (have) {
        tex(lm_tex_, GL_LINEAR);   // the game samples its map linearly (textureLod)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, g.W, g.H, 0, GL_RGBA, GL_HALF_FLOAT, g.E.data());
        tex(lm_tab_, GL_NEAREST);
        // (S182) and the room's lamps in a row under it (what the map has no place for is lit by them live)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1024, g.TH + (live_row_ >= 0 ? 1 : 0), 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1024, g.TH, GL_RGBA, GL_FLOAT, g.T.data());
        if (live_row_ >= 0) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, g.TH, 1024, 1, GL_RGBA, GL_FLOAT, g.live.data());
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    set_game_sky(g);
}

// (S195) each triangle's polygon of the map there and its flags
void View3D::set_game_marks(const std::vector<int>& poly, const std::vector<uint8_t>& flag) {
    game_relit_ = 0;
    for (auto& x : verts_) {
        const size_t i = (size_t)(x.id + 0.5f);
        int p = game_map_ && i < poly.size() ? poly[i] : 0;
        if (p < 0 || p >= 65536 || p >= 256 * game_th_) p = 0;
        const int f = i < flag.size() ? (flag[i] & 63) : 0;   // (S172) and RL_GLOW_ROOM (16), (S190) RL_SKY (32); exact in a float: < 2^22
        x.gp = (float)(p + 65536 * f);
    }
    if (game_map_)
        for (size_t i = 0; i < poly.size(); i++)
            if (poly[i] > 0 && !(i < flag.size() && (flag[i] & 15))) game_relit_++;
    dirty_ = true;
}

// (S129) the room look's emissive areas: drawn with the room's light, each batch takes those of its texture (nothing to make)
void View3D::set_emissive(const std::vector<EmArea>& e, const std::vector<uint8_t>* off) {
    bool same = e.size() == em_.size();
    for (size_t i = 0; same && i < e.size(); i++) {
        const EmArea &a = e[i], &b = em_[i];
        same = a.tpage == b.tpage && a.clut == b.clut && !memcmp(a.r, b.r, sizeof a.r) && a.round == b.round && a.soft == b.soft &&
               a.power == b.power;
    }
    if (!same) em_ = e;
    // 14.12.2026 (S137): each triangle's areas it does not glow with into its vertices (by its number) - when they or the mesh change
    static const std::vector<uint8_t> kNone;
    const std::vector<uint8_t>& O = off ? *off : kNone;
    if (em_gen_ == mesh_gen_ && O == em_off_) return;
    em_off_ = O;
    em_gen_ = mesh_gen_;
    for (auto& x : verts_) {
        const size_t i = (size_t)(x.id + 0.5f);
        const float v = i < em_off_.size() ? (float)em_off_[i] : 0.f;
        if (x.emoff != v) {
            x.emoff = v;
            dirty_ = true;
        }
    }
}

// the moon and the fixtures only (the map stays)
void View3D::set_game_sky(const GameLight& g) {
    if (!ok_) return;
    gl::ActiveTexture(GL_TEXTURE0);
    if (!glow_tex_) glGenTextures(1, &glow_tex_);
    glBindTexture(GL_TEXTURE_2D, glow_tex_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gn_ = std::clamp(g.nglow, 0, 64);
    std::vector<float> gd((size_t)std::max(gn_, 1) * 8, 0.0f);
    for (int i = 0; i < gn_; i++) {
        to_view(g.gpos[i][0], g.gpos[i][1], g.gpos[i][2], &gd[(size_t)i * 8]);
        gd[(size_t)i * 8 + 3] = std::max(1.0f, g.gpos[i][3]) * 0.001f;
        for (int q = 0; q < 3; q++) gd[(size_t)i * 8 + 4 + q] = g.gcol[i][q];
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, std::max(gn_, 1) * 2, 1, 0, GL_RGBA, GL_FLOAT, gd.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    gmoon_ = g.moon;
    gmdir_[0] = g.mdir[0]; gmdir_[1] = -g.mdir[1]; gmdir_[2] = -g.mdir[2];
    for (int q = 0; q < 3; q++) gmcol_[q] = g.mcol[q];
}

void View3D::render(int w, int h) {
    if (!ok_ || w < 8 || h < 8) return;
    if (w != fw_ || h != fh_) {
        drop_mask();   // 02.11.2026 (4.2 rest, F11): the outlines' mask shares the depth that goes now; made again at this size
        mask_bad_ = false;
        if (fbo_) { gl::DeleteFramebuffers(1, &fbo_); glDeleteTextures(1, &color_); gl::DeleteRenderbuffers(1, &depth_); }
        gl::GenFramebuffers(1, &fbo_);
        gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_);
        glGenTextures(1, &color_);
        glBindTexture(GL_TEXTURE_2D, color_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_, 0);
        gl::GenRenderbuffers(1, &depth_);
        gl::BindRenderbuffer(GL_RENDERBUFFER, depth_);
        gl::RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
        fw_ = w; fh_ = h;
    }
    if (dirty_) upload();
    if (mdirty_) {   // 01.11.2026 (item 20)
        gl::BindBuffer(GL_ARRAY_BUFFER, mvbo_);
        gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mverts_.size() * sizeof(Vtx)), mverts_.data(), GL_DYNAMIC_DRAW);
        mdirty_ = false;
    }
    if (fdirty_) {   // 11.11.2026 (S37p)
        gl::BindBuffer(GL_ARRAY_BUFFER, fvbo_);
        gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(fverts_.size() * sizeof(Vtx)), fverts_.data(), GL_DYNAMIC_DRAW);
        fdirty_ = false;
    }
    gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, w, h);
    glClearColor(0.11f, 0.12f, 0.14f, 1);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);   // (S22f) the clear writes the picture's alpha: 1 everywhere
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glFrontFace(front_cw ? GL_CW : GL_CCW);
    if (culls()) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);   // (S37k) the room's look: No backs culls, X-ray and Wireframe not
    float eye[3] = {target_[0] + dist_ * cosf(pitch_) * sinf(yaw_), target_[1] + dist_ * sinf(pitch_), target_[2] + dist_ * cosf(pitch_) * cosf(yaw_)};
    const float zn = near_mm > 0 ? near_mm * 0.001f : std::max(0.01f, dist_ * 0.01f);   // (S103) a camera of the game: its H/2
    const M4 proj = perspective(fovy, (float)w / h, zn, std::max(dist_ * 50 + radius_ * 10, zn * 4));
    M4 mvp = m4_mul(proj, look_at(eye, target_));
    memcpy(mvp_, mvp.m, sizeof mvp_);
    // 12.11.2026 (S45): a corner kZBack times farther along its ray has the clip z + -P[14] (1 - 1 / kZBack) at the same w (the
    // screen's x and y the same): TriFx::zback, as the game's o[12] x 1.002 of a twin that loses
    zbz_ = -proj.m[14] * (1.0f - 1.0f / kZBack);
    memcpy(deye_, eye, sizeof deye_);   // 13.11.2026 (S52): the depth step (dstep) - by the eye and -P[14]
    dp_ = -proj.m[14];
    vw_ = w; vh_ = h;
    // линии: сетка пола, накладка
    auto draw_lines = [&](const std::vector<float>& L, bool depth) {
        if (L.empty()) return;
        if (!depth) glDisable(GL_DEPTH_TEST);
        gl::UseProgram(lprog_);
        gl::UniformMatrix4fv(gl::GetUniformLocation(lprog_, "uMVP"), 1, GL_FALSE, mvp.m);
        gl::BindVertexArray(lvao_);
        gl::BindBuffer(GL_ARRAY_BUFFER, lvbo_);
        gl::BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(L.size() * 4), L.data(), GL_DYNAMIC_DRAW);
        glDrawArrays(GL_LINES, 0, (GLsizei)(L.size() / 6));
        if (!depth) glEnable(GL_DEPTH_TEST);
    };
    // 01.11.2026 (review): the grid writes no depth - a floor under it (a pit, a lower level) is not cut by its lines
    if (grid) { glDepthMask(GL_FALSE); draw_lines(grid_, true); glDepthMask(GL_TRUE); }
    gl::UseProgram(prog_);
    gl::UniformMatrix4fv(gl::GetUniformLocation(prog_, "uMVP"), 1, GL_FALSE, mvp.m);
    gl::Uniform1f(gl::GetUniformLocation(prog_, "uZb"), zbz_);   // (S45) behind by depth
    gl::Uniform3fv(gl::GetUniformLocation(prog_, "uDEye"), 1, deye_);   // (S52) the depth step
    gl::Uniform1f(gl::GetUniformLocation(prog_, "uDP"), dp_);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uIdOn"), 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uLit"), lit ? 1 : 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uTexOn"), textured ? 1 : 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uColOn"), vcolors && !lit ? 1 : 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uTex"), 0);
    GLint aloc = gl::GetUniformLocation(prog_, "uAlpha"), floc = gl::GetUniformLocation(prog_, "uFlat");
    const GLint mloc = gl::GetUniformLocation(prog_, "uMul"), cloc = gl::GetUniformLocation(prog_, "uColOn");
    const GLint sloc = gl::GetUniformLocation(prog_, "uStp");
    const GLint qloc = gl::GetUniformLocation(prog_, "uOpq");   // (S47) Opaque: the room's batches only
    gl::Uniform4f(floc, 0, 0, 0, 0);
    gl::Uniform4f(mloc, 1, 1, 1, 1);
    gl::Uniform1i(sloc, 0);
    gl::Uniform1i(qloc, 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uLitOn"), lit_on ? 1 : 0);
    if (lit_on) {   // (S36) the game's table in the view's space: (x, -y, -z), m
        float ld[6], lp[32 * 4], lc[32 * 4], ls[32 * 4], lu[32 * 4], la[32 * 4], lw[32 * 4];
        const int n = std::clamp(lt_.n, 0, 32);
        for (int d = 0; d < 2; d++) { ld[3 * d] = lt_.dir[d][0]; ld[3 * d + 1] = -lt_.dir[d][1]; ld[3 * d + 2] = -lt_.dir[d][2]; }
        for (int i = 0; i < n; i++) {
            to_view(lt_.pos[i][0], lt_.pos[i][1], lt_.pos[i][2], &lp[4 * i]);
            lp[4 * i + 3] = std::max(1.0f, lt_.pos[i][3]) * 0.001f;
            memcpy(&lc[4 * i], lt_.col[i], sizeof lt_.col[i]);
            // (S36) a spot's beam: its ways in the view's space (x, -y, -z), its face in m
            ls[4 * i] = lt_.spot[i][0]; ls[4 * i + 1] = -lt_.spot[i][1]; ls[4 * i + 2] = -lt_.spot[i][2]; ls[4 * i + 3] = lt_.spot[i][3];
            lu[4 * i] = lt_.span[i][0]; lu[4 * i + 1] = -lt_.span[i][1]; lu[4 * i + 2] = -lt_.span[i][2]; lu[4 * i + 3] = 0.0f;
            memcpy(&la[4 * i], lt_.tans[i], sizeof lt_.tans[i]);
            for (int k = 0; k < 4; k++) lw[4 * i + k] = lt_.half[i][k] * 0.001f;
        }
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uLAll"), lt_.all ? 1 : 0);
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uEye"), 1, eye);
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uLAmb"), 1, lt_.amb);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uLDOn"), lt_.dir_on);
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uLD"), 2, ld);
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uLDC"), 2, &lt_.dcol[0][0]);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uLN"), n);
        if (n) {
            gl::Uniform4fv(gl::GetUniformLocation(prog_, "uLP"), n, lp);
            gl::Uniform4fv(gl::GetUniformLocation(prog_, "uLC"), n, lc);
            gl::Uniform4fv(gl::GetUniformLocation(prog_, "uLS"), n, ls);
            gl::Uniform4fv(gl::GetUniformLocation(prog_, "uLU"), n, lu);
            gl::Uniform4fv(gl::GetUniformLocation(prog_, "uLA"), n, la);
            gl::Uniform4fv(gl::GetUniformLocation(prog_, "uLW"), n, lw);
        }
    }
    // (S37j) the room as the game draws it: the map, the table and the fixtures on units 1-3
    const bool game = game_on && !hide_game_;
    const GLint gloc = gl::GetUniformLocation(prog_, "uGame"), bloc = gl::GetUniformLocation(prog_, "uBl");
    gl::Uniform1i(gloc, game ? 1 : 0);
    gl::Uniform1i(bloc, 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uUnlit"), game && game_unlit ? 1 : 0);   // (S123) Unlit
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uPaint"), game && game_paint ? 1 : 0);   // (S130) My light + original
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uLmOnly"), game && game_lmonly ? 1 : 0);   // (S160) Light map
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uRelOn"), game && game_map_ ? 1 : 0);   // 14.12.2026 (S139b): the map is live
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uMvd"), mbase_gen_ == mesh_gen_ && mbase_gen_ ? 1 : 0);   // 25.12.2026 (S193): set_moves
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uRlR"), game && game_map_ ? live_row_ : -1);   // (S182) the lamps of what is lit live
    {   // 19.12.2026 (S171): the game's glowing textures glow by themselves where the map is live
        // 20.12.2026 (S175, the player took that rule back): off unless DCME_GLOWS_SELF=1; an emissive area on a glowing texture
        // of the game replaces its paint on the polygons it glows on (uEmG; DCME_EMIS_GLOWS=0 - it does not act on them)
        static int glows_self = -1, em_glows = -1;
        if (glows_self < 0) { const char* e = SDL_getenv("DCME_GLOWS_SELF"); glows_self = (e && *e == '1') ? 1 : 0; }
        if (em_glows < 0) { const char* e = SDL_getenv("DCME_EMIS_GLOWS"); em_glows = (e && *e == '0') ? 0 : 1; }
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uGlS"), glows_self);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uEmG"), em_glows);
    }
    if (game) {
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uEye"), 1, eye);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uLm"), 1);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uLmT"), 2);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uGlw"), 3);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uGN"), glow_tex_ ? gn_ : 0);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uMoon"), gmoon_ ? 1 : 0);
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uMDir"), 1, gmdir_);
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uMCol"), 1, gmcol_);
        gl::Uniform3fv(gl::GetUniformLocation(prog_, "uGAmb"), 1, gamb_);   // (S125c)
        const unsigned tx[3] = {lm_tex_, lm_tab_, glow_tex_};
        for (int k = 0; k < 3; k++) {
            gl::ActiveTexture(GL_TEXTURE0 + 1 + k);
            glBindTexture(GL_TEXTURE_2D, tx[k]);
        }
    }
    gl::ActiveTexture(GL_TEXTURE0);
    gl::BindVertexArray(vao_);
    // 10.11.2026 (S37k, the room's look): X-ray - the solid ones blended at 40 %, their depth not written (what is behind them
    // shows through), the picture's alpha left at 1; Wireframe - no fill at all (the edges after the passes)
    const bool xr = look_mode == LOOK_XRAY, wf = look_mode == LOOK_WIRE;
    auto solid_state = [&]() {
        if (xr) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            gl::BlendEquation(GL_FUNC_ADD);
            glDepthMask(GL_FALSE);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
            gl::Uniform1f(aloc, 0.4f);
        } else {
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            gl::Uniform1f(aloc, 1);
        }
    };
    // 01.11.2026 (item 20): the models of mods after the game's solid triangles - their pictures and colours, vertex colours
    // as the game's (COLOR_0 1.0 = the game's 0x80), lit like the model they replace
    auto draw_mods = [&](bool lines) {
        if (mbatches_.empty()) return;
        gl::BindVertexArray(mvao_);
        gl::Uniform1i(gloc, 0);   // (S37j) a model of mods - not of the room's map
        if (!lines) {
            solid_state();
            gl::Uniform1i(cloc, vcolors ? 1 : 0);
            gl::Uniform1i(sloc, 0);
        }
        for (auto& b : mbatches_) {
            if (!lines) {
                glBindTexture(GL_TEXTURE_2D, b.tex);
                gl::Uniform4f(mloc, b.col[0], b.col[1], b.col[2], b.col[3]);
            }
            glDrawArrays(GL_TRIANGLES, b.first, b.count);
        }
        gl::Uniform4f(mloc, 1, 1, 1, 1);
        if (!lines) gl::Uniform1i(cloc, vcolors && !lit ? 1 : 0);
        gl::Uniform1i(gloc, game ? 1 : 0);
        gl::BindVertexArray(vao_);
    };
    // 11.11.2026 (S37p, the player: "Regina's model instead of this marker"): the figure (set_figure) after the room's solid
    // ones - its pictures by the view's own light, no culling (a model's winding is mixed); first a faint light shape where the
    // room hides it (its depth behind the room's, nothing written), then solid where it is in front
    auto draw_figure = [&]() {
        if (fbatches_.empty()) return;
        gl::BindVertexArray(fvao_);
        const GLint lloc = gl::GetUniformLocation(prog_, "uLit"), oloc = gl::GetUniformLocation(prog_, "uLitOn");
        const GLint tloc = gl::GetUniformLocation(prog_, "uTexOn");
        gl::Uniform1i(gloc, 0);
        gl::Uniform1i(bloc, 0);
        gl::Uniform1i(sloc, 0);
        gl::Uniform1i(cloc, 0);
        gl::Uniform1i(lloc, 1);
        gl::Uniform1i(oloc, 0);
        gl::Uniform1i(tloc, 1);
        gl::Uniform4f(mloc, 1, 1, 1, 1);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        gl::BlendEquation(GL_FUNC_ADD);
        glDepthMask(GL_FALSE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        glDepthFunc(GL_GREATER);
        gl::Uniform4f(floc, 0.86f, 0.9f, 1.0f, 1);
        gl::Uniform1f(aloc, 0.22f);
        if (fig_ghost)   // (S38e) off through a camera of the game
            for (auto& b : fbatches_) {
                glBindTexture(GL_TEXTURE_2D, b.tex);
                glDrawArrays(GL_TRIANGLES, b.first, b.count);
            }
        glDepthFunc(GL_LEQUAL);
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        gl::Uniform4f(floc, 0, 0, 0, 0);
        gl::Uniform1f(aloc, 1);
        for (auto& b : fbatches_) {
            glBindTexture(GL_TEXTURE_2D, b.tex);
            glDrawArrays(GL_TRIANGLES, b.first, b.count);
        }
        gl::Uniform1i(lloc, lit ? 1 : 0);
        gl::Uniform1i(oloc, lit_on ? 1 : 0);
        gl::Uniform1i(tloc, textured ? 1 : 0);
        gl::Uniform1i(cloc, vcolors && !lit ? 1 : 0);
        gl::Uniform1i(gloc, game ? 1 : 0);
        if (culls()) glEnable(GL_CULL_FACE);
        gl::BindVertexArray(vao_);
    };
    // 08.11.2026 (S22f, the player: "the shadow's polygon looks like no polygons there"): pass 0 - the solid triangles; pass 1 -
    // the solid texels (STP not set) of the see-through ones, solid as the PS1 draws them (a picture of mods has no STP: all its
    // texels blend in pass 2); pass 2 - their texels with STP, blended by the triangle's mode. The blending leaves the picture's
    // alpha alone: a subtracting shadow (mode 2) made it 0 there and the panel behind the view showed through - a hole
    // (S129) the emissive areas of each batch's texture (the room's light only: the models of mods and the figure draw no uGame)
    const GLint enloc = gl::GetUniformLocation(prog_, "uEmN"), erloc = gl::GetUniformLocation(prog_, "uEmR");
    const GLint eploc = gl::GetUniformLocation(prog_, "uEmP"), emloc = gl::GetUniformLocation(prog_, "uEmM");
    auto em_put = [&](const Batch& b) {
        float R[32], P[32];
        int n = 0;
        if (game && b.tpage != 0xFFFF)
            for (const EmArea& a : em_) {
                if (n >= 8) break;
                if ((a.tpage & 0x19F) != (b.tpage & 0x19F) || (((b.tpage >> 7) & 3) != 2 && a.clut != b.clut)) continue;
                memcpy(&R[n * 4], a.r, sizeof a.r);
                P[n * 4] = a.round;
                P[n * 4 + 1] = a.soft;
                P[n * 4 + 2] = a.power;
                P[n * 4 + 3] = 0;
                n++;
            }
        gl::Uniform1i(enloc, n);
        if (!n) return;
        gl::Uniform4fv(erloc, n, R);
        gl::Uniform4fv(eploc, n, P);
        gl::Uniform4f(emloc, b.um[0], b.um[1], b.um[2], b.um[3]);
    };
    for (int pass = 0; pass < 3 && !wf; pass++) {
        if (pass == 1) {
            draw_mods(false);
            draw_figure();   // (S37p)
        }
        for (auto& b : batches_) {
            if (hide_game_) break;
            if (b.semi != (pass > 0) || (pass == 1 && b.mod)) continue;
            if (b.ghost || back_off(b)) continue;   // 06.11.2026: ghosts are not drawn; a two-sided one's back - while culling
            glBindTexture(GL_TEXTURE_2D, b.tex);
            em_put(b);   // (S129)
            if (pass == 2) {
                glEnable(GL_BLEND);
                glDepthMask(GL_FALSE);
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
                float a = 0.5f;
                if (b.mode == 1) { glBlendFunc(GL_ONE, GL_ONE); gl::BlendEquation(GL_FUNC_ADD); a = 1; }
                else if (b.mode == 2) { glBlendFunc(GL_ONE, GL_ONE); gl::BlendEquation(GL_FUNC_REVERSE_SUBTRACT); a = 1; }
                else if (b.mode == 3) { glBlendFunc(GL_SRC_ALPHA, GL_ONE); gl::BlendEquation(GL_FUNC_ADD); a = 0.25f; }
                else { glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); gl::BlendEquation(GL_FUNC_ADD); }
                gl::Uniform1f(aloc, a);
                gl::Uniform1i(sloc, b.mod ? 0 : 2);
                gl::Uniform1i(bloc, 1);
            } else {
                solid_state();
                gl::Uniform1i(sloc, pass);
                gl::Uniform1i(bloc, 0);
            }
            gl::Uniform1i(qloc, b.opq ? 1 : 0);   // (S47)
            glDrawArrays(GL_TRIANGLES, b.first, b.count);
        }
        gl::Uniform1i(qloc, 0);   // (S47) the models of mods and the figure (pass 1) - their own alpha
    }
    gl::Uniform1i(enloc, 0);   // (S129) none for what is drawn after
    gl::Uniform1i(sloc, 0);
    gl::Uniform1i(bloc, 0);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl::BlendEquation(GL_FUNC_ADD);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    if (wf) {   // (S37k) Wireframe: the edges of every face in one light colour, all of them (no depth written, no culling)
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uTexOn"), 0);
        gl::Uniform4f(floc, 0.70f, 0.76f, 0.86f, 1);
        gl::Uniform1f(aloc, 1);
        glDepthMask(GL_FALSE);
        if (!hide_game_)
            for (auto& b : batches_)
                if (!b.ghost && !back_off(b)) glDrawArrays(GL_TRIANGLES, b.first, b.count);
        draw_mods(true);
        glDepthMask(GL_TRUE);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        gl::Uniform4f(floc, 0, 0, 0, 0);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uTexOn"), textured ? 1 : 0);
        draw_figure();   // (S37p) solid over the edges
    }
    if (wire) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        gl::Uniform1i(gl::GetUniformLocation(prog_, "uTexOn"), 0);
        gl::Uniform4f(floc, 0.95f, 0.85f, 0.3f, 1);
        gl::Uniform1f(aloc, 1);
        glEnable(GL_POLYGON_OFFSET_LINE);
        glPolygonOffset(-1, -1);
        if (!hide_game_)
            for (auto& b : batches_)
                if (!b.ghost && !back_off(b)) glDrawArrays(GL_TRIANGLES, b.first, b.count);
        draw_mods(true);
        glDisable(GL_POLYGON_OFFSET_LINE);
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }
    draw_outlines(mvp.m, w, h);   // 02.11.2026 (4.2 rest, F11): under the marks' lines; none - nothing done
    draw_lines(lines_, false);
    draw_lines(lines2_, false);   // (S193)
    if (skeleton) draw_lines(bone_pts_, false);
    gl::BindVertexArray(0);
    gl::UseProgram(0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
}

// 06.11.2026 (player: "select with a box, everything under it"): the triangles of set_mesh again at the last frame's camera, each
// in its number + 1 (0 - nothing), into a picture of their own; the box read back - the solid ones and ghosts by depth, then the
// see-through ones in front of them (their depth not written: what is behind a glass is found too). Culling, the backs of
// two-sided ones and transparent texels as the picture has them
std::vector<int> View3D::ids_in_box(int x0, int y0, int x1, int y1) {
    std::vector<int> out;
    if (!ok_ || hide_game_ || vw_ < 8 || vh_ < 8 || verts_.empty()) return out;
    const int w = vw_, h = vh_;
    const int bx0 = std::clamp(std::min(x0, x1), 0, w), bx1 = std::clamp(std::max(x0, x1), 0, w);
    const int by0 = std::clamp(std::min(y0, y1), 0, h), by1 = std::clamp(std::max(y0, y1), 0, h);
    if (bx1 <= bx0 || by1 <= by0) return out;
    if (!ifbo_ || iw_ != w || ih_ != h) {
        drop_ids();
        glGenTextures(1, &itex_);
        glBindTexture(GL_TEXTURE_2D, itex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl::GenRenderbuffers(1, &idepth_);
        gl::BindRenderbuffer(GL_RENDERBUFFER, idepth_);
        gl::RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        gl::GenFramebuffers(1, &ifbo_);
        gl::BindFramebuffer(GL_FRAMEBUFFER, ifbo_);
        gl::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, itex_, 0);
        gl::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, idepth_);
        const bool done = gl::CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
        if (!done) { drop_ids(); SDL_Log("view3d: the numbers' picture could not be made"); return out; }
        iw_ = w;
        ih_ = h;
    }
    if (dirty_) upload();
    gl::BindFramebuffer(GL_FRAMEBUFFER, ifbo_);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glFrontFace(front_cw ? GL_CW : GL_CCW);
    if (culls()) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    gl::UseProgram(prog_);
    gl::UniformMatrix4fv(gl::GetUniformLocation(prog_, "uMVP"), 1, GL_FALSE, mvp_);
    gl::Uniform1f(gl::GetUniformLocation(prog_, "uZb"), zbz_);   // (S45) a twin that loses behind, as the picture
    gl::Uniform3fv(gl::GetUniformLocation(prog_, "uDEye"), 1, deye_);   // (S52) the depth step, as the picture
    gl::Uniform1f(gl::GetUniformLocation(prog_, "uDP"), dp_);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uIdOn"), 1);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uLit"), 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uTexOn"), 1);   // transparent texels let it through, as a click (mesh_pick)
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uColOn"), 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uTex"), 0);
    gl::Uniform1f(gl::GetUniformLocation(prog_, "uAlpha"), 1);
    gl::Uniform4f(gl::GetUniformLocation(prog_, "uFlat"), 0, 0, 0, 0);
    gl::Uniform4f(gl::GetUniformLocation(prog_, "uMul"), 1, 1, 1, 1);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uStp"), 0);   // (S22f) every texel that is not transparent
    gl::ActiveTexture(GL_TEXTURE0);
    gl::BindVertexArray(vao_);
    const int bw = bx1 - bx0, bh = by1 - by0;
    std::vector<uint8_t> px((size_t)bw * bh * 4);
    std::vector<char> seen(verts_.size() / 3 + 1, 0);
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) { glClear(GL_COLOR_BUFFER_BIT); glDepthMask(GL_FALSE); }
        for (const Batch& b : batches_) {
            if (b.semi != (pass == 1) || back_off(b)) continue;
            glBindTexture(GL_TEXTURE_2D, b.tex);
            gl::Uniform1i(gl::GetUniformLocation(prog_, "uOpq"), b.opq ? 1 : 0);   // (S47) Opaque: its 0000 texels taken, as drawn
            glDrawArrays(GL_TRIANGLES, b.first, b.count);
        }
        glReadPixels(bx0, h - by1, bw, bh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        for (size_t i = 0; i < px.size(); i += 4) {
            const uint32_t v = (uint32_t)px[i] | ((uint32_t)px[i + 1] << 8) | ((uint32_t)px[i + 2] << 16);
            if (v && v - 1 < seen.size() && !seen[v - 1]) { seen[v - 1] = 1; out.push_back((int)v - 1); }
        }
    }
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uIdOn"), 0);
    gl::Uniform1i(gl::GetUniformLocation(prog_, "uOpq"), 0);
    glDepthMask(GL_TRUE);
    glBindTexture(GL_TEXTURE_2D, 0);
    gl::BindVertexArray(0);
    gl::UseProgram(0);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<int8_t> View3D::back_states(size_t n) const {   // (S106, checks)
    std::vector<int8_t> r(n, -1);
    for (const Batch& b : batches_) {
        if (!b.back || b.ghost) continue;
        const int8_t on = (int8_t)(back_off(b) ? 0 : 1);
        for (int v = b.first; v < b.first + b.count && (size_t)v < verts_.size(); v += 3) {
            const long id = lroundf(verts_[(size_t)v].id);
            if (id >= 0 && (size_t)id < n) r[(size_t)id] = on;
        }
    }
    return r;
}

bool View3D::read_rgba(std::vector<uint32_t>& px, int& w, int& h) {
    if (!ok_ || !fbo_ || fw_ < 8 || fh_ < 8) return false;
    w = fw_;
    h = fh_;
    std::vector<uint32_t> up((size_t)w * h);
    gl::BindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, up.data());
    gl::BindFramebuffer(GL_FRAMEBUFFER, 0);
    px.resize(up.size());
    for (int y = 0; y < h; y++) memcpy(&px[(size_t)y * w], &up[(size_t)(h - 1 - y) * w], (size_t)w * 4);
    for (uint32_t& c : px) c |= 0xFF000000u;   // the picture's alpha is the semi passes' own
    return true;
}

}  // namespace dc
