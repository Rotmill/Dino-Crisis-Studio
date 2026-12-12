// relight_game.inc - made by relight_inc.py from the game's gpu_vk_raster.cpp (do not edit: run it again).
// The game's bake of a room's own light, as is; the cancel flag is the job's (9 places), the tone file is only read.
#if RELIGHT_PART == 1
enum { LM_FIXMAX = 64, LM_SAMP = 16, LM_TW = 1024, LM_PATCH_MAX = 512, LM_TEX_MAX = 1500000 };
struct LmFix { unsigned key; float c[3], b[6], N[3], R; int ns; float sp[LM_SAMP][3];
               int kind; float sd[3], su[3], sv[3], ang[2], soft, area[2]; int rect; };   /* 10.11.2026: kind.. - лампы relight */
#else
static uint16_t lm_half(float f) {                                     /* float -> половинный (неотрицательный свет) */
    if (!(f > 0.f)) return 0;
    if (f > 65000.f) f = 65000.f;
    uint32_t x; memcpy(&x, &f, 4);
    const int e = (int)((x >> 23) & 0xFF) - 127 + 15;
    if (e <= 0) return 0;
    const uint32_t m = x & 0x7FFFFFu;
    uint32_t h = ((uint32_t)e << 10) | (m >> 13);
    if (m & 0x1000u) h++;
    return (uint16_t)(h > 0x7BFFu ? 0x7BFFu : h);
}
/* ---- дерево треугольников, заслоняющих свет (стены, колонны, пол, мебель - всё непрозрачное и стоящее) ---- */
struct LmTri { float a[3], e1[3], e2[3]; int id; };
struct LmNode { float lo[3], hi[3]; int l, n; };                       /* n > 0 - лист: треугольники l..l+n-1; иначе дети l и l+1 */
struct LmBvh { std::vector<LmTri> t; std::vector<LmNode> nd; };
static void lm_bvh_build(LmBvh& B) {
    const int n = (int)B.t.size();
    B.nd.clear();
    if (!n) return;
    B.nd.reserve((size_t)n * 2 + 1);
    std::vector<float> cen((size_t)n * 3);
    for (int i = 0; i < n; i++) { const LmTri& T = B.t[(size_t)i]; for (int q = 0; q < 3; q++) cen[(size_t)i * 3 + q] = T.a[q] + (T.e1[q] + T.e2[q]) / 3.f; }
    std::vector<int> idx((size_t)n);
    for (int i = 0; i < n; i++) idx[(size_t)i] = i;
    struct It { int node, lo, hi; };
    std::vector<It> st;
    B.nd.push_back(LmNode{});
    st.push_back({ 0, 0, n });
    while (!st.empty()) {
        const It it = st.back(); st.pop_back();
        LmNode nd{};
        float clo[3] = { 1e30f, 1e30f, 1e30f }, chi[3] = { -1e30f, -1e30f, -1e30f };
        for (int q = 0; q < 3; q++) { nd.lo[q] = 1e30f; nd.hi[q] = -1e30f; }
        for (int k = it.lo; k < it.hi; k++) {
            const int ti = idx[(size_t)k];
            const LmTri& T = B.t[(size_t)ti];
            for (int q = 0; q < 3; q++) {
                const float a = T.a[q], b = T.a[q] + T.e1[q], c = T.a[q] + T.e2[q];
                const float mn = std::min(a, std::min(b, c)), mx = std::max(a, std::max(b, c));
                if (mn < nd.lo[q]) nd.lo[q] = mn;
                if (mx > nd.hi[q]) nd.hi[q] = mx;
                const float cc = cen[(size_t)ti * 3 + q];
                if (cc < clo[q]) clo[q] = cc;
                if (cc > chi[q]) chi[q] = cc;
            }
        }
        int ax = 0;
        for (int q = 1; q < 3; q++) if (chi[q] - clo[q] > chi[ax] - clo[ax]) ax = q;
        if (it.hi - it.lo <= 4 || chi[ax] - clo[ax] < 1e-3f) { nd.l = it.lo; nd.n = it.hi - it.lo; B.nd[(size_t)it.node] = nd; continue; }
        const int mid = (it.lo + it.hi) / 2;
        std::nth_element(idx.begin() + it.lo, idx.begin() + mid, idx.begin() + it.hi,
                         [&](int x, int y) { return cen[(size_t)x * 3 + ax] < cen[(size_t)y * 3 + ax]; });
        nd.l = (int)B.nd.size(); nd.n = 0;
        B.nd[(size_t)it.node] = nd;
        B.nd.push_back(LmNode{}); B.nd.push_back(LmNode{});
        st.push_back({ nd.l, it.lo, mid });
        st.push_back({ nd.l + 1, mid, it.hi });
    }
    std::vector<LmTri> t2((size_t)n);
    for (int i = 0; i < n; i++) t2[(size_t)i] = B.t[(size_t)idx[(size_t)i]];
    B.t.swap(t2);
}
/* отрезок o + t·d, t в (0, tmax): задевает ли его хоть один треугольник (кроме полигона skip) */
static bool lm_hit(const LmBvh& B, const float* o, const float* d, float tmax, int skip) {
    if (B.nd.empty()) return false;
    float inv[3];
    for (int q = 0; q < 3; q++) inv[q] = fabsf(d[q]) > 1e-12f ? 1.f / d[q] : (d[q] >= 0.f ? 1e30f : -1e30f);
    int stk[96], sp = 0;
    stk[sp++] = 0;
    while (sp) {
        const LmNode& N = B.nd[(size_t)stk[--sp]];
        float t0 = 0.f, t1 = tmax;
        bool miss = false;
        for (int q = 0; q < 3 && !miss; q++) {
            float ta = (N.lo[q] - o[q]) * inv[q], tb = (N.hi[q] - o[q]) * inv[q];
            if (ta > tb) { const float x = ta; ta = tb; tb = x; }
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            if (t0 > t1) miss = true;
        }
        if (miss) continue;
        if (N.n > 0) {
            for (int k = N.l; k < N.l + N.n; k++) {
                const LmTri& T = B.t[(size_t)k];
                if (T.id == skip) continue;
                const float p[3] = { d[1] * T.e2[2] - d[2] * T.e2[1], d[2] * T.e2[0] - d[0] * T.e2[2], d[0] * T.e2[1] - d[1] * T.e2[0] };
                const float det = T.e1[0] * p[0] + T.e1[1] * p[1] + T.e1[2] * p[2];
                if (fabsf(det) < 1e-12f) continue;
                const float id = 1.f / det;
                const float s[3] = { o[0] - T.a[0], o[1] - T.a[1], o[2] - T.a[2] };
                const float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * id;
                if (u < 0.f || u > 1.f) continue;
                const float qv[3] = { s[1] * T.e1[2] - s[2] * T.e1[1], s[2] * T.e1[0] - s[0] * T.e1[2], s[0] * T.e1[1] - s[1] * T.e1[0] };
                const float v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) * id;
                if (v < 0.f || u + v > 1.f) continue;
                const float t = (T.e2[0] * qv[0] + T.e2[1] * qv[1] + T.e2[2] * qv[2]) * id;
                if (t > 1e-4f && t < tmax) return true;
            }
        } else if (sp < 94) { stk[sp++] = N.l; stk[sp++] = N.l + 1; }
    }
    return false;
}
/* 10.11.2026 вечер (relight, отскок): ближайший треугольник на луче o + t·d, t в (0, tmax), кроме полигона skip; -1 - мимо */
static int lm_hit_near(const LmBvh& B, const float* o, const float* d, float tmax, int skip, float* tout) {
    if (B.nd.empty()) return -1;
    float inv[3];
    for (int q = 0; q < 3; q++) inv[q] = fabsf(d[q]) > 1e-12f ? 1.f / d[q] : (d[q] >= 0.f ? 1e30f : -1e30f);
    int stk[96], sp = 0, best = -1;
    float tb = tmax;
    stk[sp++] = 0;
    while (sp) {
        const LmNode& N = B.nd[(size_t)stk[--sp]];
        float t0 = 0.f, t1 = tb;
        bool miss = false;
        for (int q = 0; q < 3 && !miss; q++) {
            float ta = (N.lo[q] - o[q]) * inv[q], tc = (N.hi[q] - o[q]) * inv[q];
            if (ta > tc) { const float x = ta; ta = tc; tc = x; }
            if (ta > t0) t0 = ta;
            if (tc < t1) t1 = tc;
            if (t0 > t1) miss = true;
        }
        if (miss) continue;
        if (N.n > 0) {
            for (int k = N.l; k < N.l + N.n; k++) {
                const LmTri& T = B.t[(size_t)k];
                if (T.id == skip) continue;
                const float p[3] = { d[1] * T.e2[2] - d[2] * T.e2[1], d[2] * T.e2[0] - d[0] * T.e2[2], d[0] * T.e2[1] - d[1] * T.e2[0] };
                const float det = T.e1[0] * p[0] + T.e1[1] * p[1] + T.e1[2] * p[2];
                if (fabsf(det) < 1e-12f) continue;
                const float id = 1.f / det;
                const float s[3] = { o[0] - T.a[0], o[1] - T.a[1], o[2] - T.a[2] };
                const float u = (s[0] * p[0] + s[1] * p[1] + s[2] * p[2]) * id;
                if (u < 0.f || u > 1.f) continue;
                const float qv[3] = { s[1] * T.e1[2] - s[2] * T.e1[1], s[2] * T.e1[0] - s[0] * T.e1[2], s[0] * T.e1[1] - s[1] * T.e1[0] };
                const float v = (d[0] * qv[0] + d[1] * qv[1] + d[2] * qv[2]) * id;
                if (v < 0.f || u + v > 1.f) continue;
                const float t = (T.e2[0] * qv[0] + T.e2[1] * qv[1] + T.e2[2] * qv[2]) * id;
                if (t > 1e-3f && t < tb) { tb = t; best = k; }
            }
        } else if (sp < 94) {                                            /* ближний ребёнок - первым */
            const LmNode& A = B.nd[(size_t)N.l];
            const LmNode& C2 = B.nd[(size_t)N.l + 1];
            float da = 0.f, dc = 0.f;
            for (int q = 0; q < 3; q++) { da += ((A.lo[q] + A.hi[q]) * 0.5f - o[q]) * d[q]; dc += ((C2.lo[q] + C2.hi[q]) * 0.5f - o[q]) * d[q]; }
            if (da <= dc) { stk[sp++] = N.l + 1; stk[sp++] = N.l; } else { stk[sp++] = N.l; stk[sp++] = N.l + 1; }
        }
    }
    if (tout) *tout = tb;
    return best;
}
/* ближайшая к p точка треугольника abc (Ericson) */
/* 10.11 ночь (слот 22, ST50C: «кровь из красной почему-то стала серой»). У четырёхугольника комнаты с двумя вершинами в одной точке
 * (лужи крови ST50C и др.) первый треугольник вырожден: ближайшая точка ребра a-b считалась как 0/0 - не число. Свет такого текселя
 * не число: на карте он чёрный (лужа перед Региной - чёрная клякса, чёрные куски стен), отскок разносил его на соседние полигоны, а
 * сумма тона материала становилась не числом во всей комнате (тон 1: лужи без красного - серые). Теперь при 0/0 - вершина ребра
 * (второй треугольник четырёхугольника и так даёт верную точку), тон считает только числа. DC_LM_NAN_FIX=0 - как было (и подписи
 * карт прежние) */
static int lm_nan_fix_env(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("DC_LM_NAN_FIX");
        const int on = (e && *e == '0') ? 0 : 1;
        std::fprintf(stderr, on ? "lightbake: polygons with two corners in one place - their light points take the nearest corner instead of not-a-number (it was black on the map and made a grey material tone), the material tone counts numbers only (DC_LM_NAN_FIX=0 - as before 10.11 night)%c"
                                : "lightbake: light points of polygons with two corners in one place as before 10.11 night - not-a-number (DC_LM_NAN_FIX=0)%c", 10);
        v = on;
    }
    return v;
}
static void lm_closest_tri(const float* p, const float* a, const float* b, const float* c, float* out) {
    float ab[3], ac[3], ap[3], bp[3], cp[3];
    for (int q = 0; q < 3; q++) { ab[q] = b[q] - a[q]; ac[q] = c[q] - a[q]; ap[q] = p[q] - a[q]; bp[q] = p[q] - b[q]; cp[q] = p[q] - c[q]; }
    auto dt = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    const float d1 = dt(ab, ap), d2 = dt(ac, ap);
    if (d1 <= 0.f && d2 <= 0.f) { memcpy(out, a, 12); return; }
    const float d3 = dt(ab, bp), d4 = dt(ac, bp);
    if (d3 >= 0.f && d4 <= d3) { memcpy(out, b, 12); return; }
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.f && d1 >= 0.f && d3 <= 0.f) {
        const float dd = d1 - d3;                                        /* 0 - ребро a-b точкой (a = b) */
        const float v = (dd > 0.f || !lm_nan_fix_env()) ? d1 / dd : 0.f;
        for (int q = 0; q < 3; q++) out[q] = a[q] + v * ab[q];
        return;
    }
    const float d5 = dt(ab, cp), d6 = dt(ac, cp);
    if (d6 >= 0.f && d5 <= d6) { memcpy(out, c, 12); return; }
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.f && d2 >= 0.f && d6 <= 0.f) {
        const float dd = d2 - d6;                                        /* 0 - ребро a-c точкой */
        const float w = (dd > 0.f || !lm_nan_fix_env()) ? d2 / dd : 0.f;
        for (int q = 0; q < 3; q++) out[q] = a[q] + w * ac[q];
        return;
    }
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.f && (d4 - d3) >= 0.f && (d5 - d6) >= 0.f) {
        const float dd = (d4 - d3) + (d5 - d6);                          /* 0 - ребро b-c точкой */
        const float w = (dd > 0.f || !lm_nan_fix_env()) ? (d4 - d3) / dd : 0.f;
        for (int q = 0; q < 3; q++) out[q] = b[q] + w * (c[q] - b[q]);
        return;
    }
    const float den = va + vb + vc;
    const float v = den != 0.f ? vb / den : 0.f, w = den != 0.f ? vc / den : 0.f;
    for (int q = 0; q < 3; q++) out[q] = a[q] + ab[q] * v + ac[q] * w;
}
static void lm_closest_poly(const float* s, const float* v, int nv, float* q) {
    lm_closest_tri(s, v, v + 3, v + 6, q);
    if (nv != 4) return;
    float q2[3];
    lm_closest_tri(s, v + 3, v + 9, v + 6, q2);
    float a = 0.f, b = 0.f;
    for (int c = 0; c < 3; c++) { a += (q[c] - s[c]) * (q[c] - s[c]); b += (q2[c] - s[c]) * (q2[c] - s[c]); }
    if (b < a) memcpy(q, q2, 12);
}
/* доля точек лампы, видных из ro: сначала 4, разошлись - все 16 (полутень). Отрезок проверяется до входа в рамку светильника
 * (+24 ед.): своя арматура лампу не заслоняет */
static float lm_vis(const LmBvh& B, const LmFix& F, const float* ro, int skip, long long& nr) {
    float lo[3], hi[3];
    for (int q = 0; q < 3; q++) { lo[q] = F.b[q] - 24.f; hi[q] = F.b[3 + q] + 24.f; }
    if (ro[0] >= lo[0] && ro[0] <= hi[0] && ro[1] >= lo[1] && ro[1] <= hi[1] && ro[2] >= lo[2] && ro[2] <= hi[2]) return 1.f;
    auto one = [&](int s) -> int {
        const float* sp = F.sp[s];
        const float d[3] = { sp[0] - ro[0], sp[1] - ro[1], sp[2] - ro[2] };
        float te = 0.f;
        for (int q = 0; q < 3; q++) {
            if (fabsf(d[q]) < 1e-6f) continue;
            const float ta = (lo[q] - ro[q]) / d[q], tb = (hi[q] - ro[q]) / d[q];
            const float tn = ta < tb ? ta : tb;
            if (tn > te) te = tn;
        }
        if (te > 1.f) te = 1.f;
        if (te <= 1e-4f) return 1;
        nr++;
        return lm_hit(B, ro, d, te, skip) ? 0 : 1;
    };
    const int n = F.ns > 0 ? (F.ns < LM_SAMP ? F.ns : LM_SAMP) : 1;
    int c = 0;
    if (n <= 4) { for (int s = 0; s < n; s++) c += one(s); return (float)c / (float)n; }
    for (int s = 0; s < 4; s++) c += one(s);
    if (c == 0 || c == 4) return (float)c * 0.25f;
    for (int s = 4; s < n; s++) c += one(s);
    return (float)c / (float)n;
}
/* 10.11.2026 RELIGHT: свет текселя по формуле вида Lit студии (view3d.cpp litAt, lights.cpp light_spot_at) + тени от стен:
 * ambient + направленные (цвет × max(n · вектор, 0), без теней) + лампы (свет × (1 - d / радиус) × max(n · l, 0) × пучок × видно).
 * Двусторонний полигон светится с той стороны, где лампа */
static float rl_edge(float a, float in, float out) {
    if (a <= in) return 1.f;
    if (a >= out) return 0.f;
    const float t = (out - a) / (out - in);
    return t * t * (3.f - 2.f * t);
}
static float rl_spot_at(const LmFix& F, const float* q) {
    const float r[3] = { q[0] - F.c[0], q[1] - F.c[1], q[2] - F.c[2] };
    const float z = r[0] * F.sd[0] + r[1] * F.sd[1] + r[2] * F.sd[2];
    if (z <= 0.f) return 0.f;
    const float x = r[0] * F.su[0] + r[1] * F.su[1] + r[2] * F.su[2], y = r[0] * F.sv[0] + r[1] * F.sv[1] + r[2] * F.sv[2];
    float in[2], out[2];
    for (int i = 0; i < 2; i++) {
        const int j = F.rect ? i : 0;
        const float a = std::min(89.f, std::max(1.f, F.ang[j])), s = std::min(a, std::max(0.f, F.soft)), h = std::max(0.f, F.area[j]) * 0.5f;
        out[i] = h + z * tanf(a * 0.017453293f);
        in[i] = h + z * tanf((a - s) * 0.017453293f);
    }
    if (!F.rect) return rl_edge(sqrtf(x * x + y * y), in[0], out[0]);
    return rl_edge(fabsf(x), in[0], out[0]) * rl_edge(fabsf(y), in[1], out[1]);
}
struct LmBvh;
static float lm_vis(const LmBvh& B, const LmFix& F, const float* ro, int skip, long long& nr);
/* 12.11.2026 (S38h): bk - сюда свет ламп, что заслонён (сила теней, rl_finish); ns - нормаль для света (сглаживание стыков: нормаль
 * вершин в текселе; луч тени уходит от плоской n) */
static void rl_texel(const LmMap& L, const LmBvh& B, const float* n, int two, int id, const float* q, float* E, uint32_t* mk, long long& nr,
                     float* bk = nullptr, const float* ns = nullptr) {
    const float* sn = ns ? ns : n;
    for (int c = 0; c < 3; c++) E[c] = L.amb[c];
    if (bk) bk[0] = bk[1] = bk[2] = 0.f;
    for (int d = 0; d < L.ndir && d < 2; d++) {
        const float* D = L.dir[d];
        float nd = sn[0] * D[3] + sn[1] * D[4] + sn[2] * D[5];
        if (two) nd = fabsf(nd);
        if (nd > 0.f) for (int c = 0; c < 3; c++) E[c] += D[c] * nd;
    }
    for (int b = 0; b < L.nb; b++) {
        const LmFix& F = L.fx[b];
        const float tc[3] = { F.c[0] - q[0], F.c[1] - q[1], F.c[2] - q[2] };
        const float d2 = tc[0] * tc[0] + tc[1] * tc[1] + tc[2] * tc[2];
        if (d2 >= F.R * F.R) continue;
        const float d = sqrtf(d2);
        float ndl = d > 1e-6f ? (sn[0] * tc[0] + sn[1] * tc[1] + sn[2] * tc[2]) / d : 1.f, side = 1.f;
        if (two && ndl < 0.f) { ndl = -ndl; side = -1.f; }
        if (ndl <= 0.f) continue;
        float w = (1.f - d / F.R) * ndl;
        if (F.kind == 2) w *= rl_spot_at(F, q);
        if (w <= 0.f) continue;
        const float ro[3] = { q[0] + n[0] * 4.f * side, q[1] + n[1] * 4.f * side, q[2] + n[2] * 4.f * side };
        const float vis = (w * gl_max3(F.N) >= 0.002f) ? lm_vis(B, F, ro, id, nr) : 1.f;
        for (int c = 0; c < 3; c++) E[c] += F.N[c] * w * vis;
        if (bk && vis < 1.f) for (int c = 0; c < 3; c++) bk[c] += F.N[c] * w * (1.f - vis);
        if (vis >= 0.5f) mk[b >> 5] |= 1u << (b & 31);
    }
}
/* ---- 10.11.2026 вечер: RELIGHT - отражённый свет и тон материалов ----
 * Игрок: «Почему освещение дает такой сильный контраст между полигонами? ...должно быть более-менее равномерное распределение
 * светотени. И такого резкого перехода быть не должно»; «вертикальные полигоны... не освещаются так, как пол. Нету нормального
 * сочленения между ними светотени»; «В слоте 22 кровь из красной почему-то стала серой. И так вот со многими текстурами».
 * 1) Отскок: прямой свет лампы под потолком ложится на пол в лоб, на стену - по касательной; в жизни стык заливает свет, отражённый
 *    от пола. Один отскок: из точек сетки на каждом полигоне (шаг ~400 ед.) лучи по косинусу в полусферу; что луч встретил - его
 *    прямой свет × альбедо (DC_ROOM_RELIGHT_BOUNCE, по умолчанию 0.5; 0 - без отскока); сетка сглажена и растянута на тексели.
 * 2) Тон: у DC цвет вершины - и нарисованный свет, и тон материала (кровь ST50C - серая текстура под красными вершинами). Для
 *    материала (tpage + clut) и стороны (пол, потолок, стена) K = Σ нарисованного / Σ света карты (по площади) - тон и средняя
 *    яркость материала как в игре, а распределение света по нему - от ламп. Эталон - auto-light (подбор под нарисованный): с ним
 *    K считается и пишется в RoomBake\tint\STxxx.dctint; свет студии или мода берёт K из этого файла (его правки ламп видны).
 *    DC_ROOM_RELIGHT_TINT=0 - без тона (как было). */
struct LmPt { int id, cols, rows, x0, y0, two; float o[3], U[3], V[3], n[3], w, h; };
/* строка файла тона: DCTINT1 - готовый K материала и стороны; DCTINT2 (10.11 ночь) - суммы группы окраски: нарисованное, свет, площадь,
 * окраска (K из них считает тот, кто читает) */
struct RlTint { unsigned mat; int cls; unsigned code; float k[3]; double sp[3], se[3], sa; double f[3]; };
static float rl_bounce_env(void) {
    static float v = -1.f;
    if (v < 0.f) { const char* e = getenv("DC_ROOM_RELIGHT_BOUNCE"); v = e ? (float)atof(e) : 0.5f; if (!(v >= 0.f)) v = 0.f; if (v > 0.95f) v = 0.95f; }
    return v;
}
static int rl_bounce_rays_env(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("DC_ROOM_RELIGHT_BOUNCE_RAYS"); v = e ? atoi(e) : 64; if (v < 8) v = 8; if (v > 512) v = 512; }
    return v;
}
/* 10.11 ночь (relight): число отскоков света, по умолчанию 2; 1 - один, как было (и подпись карты прежняя); 0 - без отскока */
static int rl_bounces_env(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("DC_ROOM_RELIGHT_BOUNCES"); v = e ? atoi(e) : 2; if (v < 0) v = 0; if (v > 8) v = 8;
        std::fprintf(stderr, "relight: %d light bounce(s) (DC_ROOM_RELIGHT_BOUNCES; 1 - one bounce as before 10.11 night, 0 - none)%c", v, 10);
    }
    return v;
}
/* попадания лучей первого отскока - для следующих отскоков (0 - трассировать заново, для проверки: итог тот же) */
static int rl_bounce_cache_env(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("DC_ROOM_RELIGHT_BOUNCE_CACHE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int rl_tint_env(void) {
    static int v = -1;
    if (v < 0) { const char* e = getenv("DC_ROOM_RELIGHT_TINT"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
/* 10.11 ночь (слот 18, ST506): «часть предметов стала подозрительно зеленой... окрасились в зеленый цвет. Поверх». У материала
 * 7EFB0007 и большой зелёный экран слева (вершины (0,64,0), ~58 млн ед.² площади), и бумаги, папка, кружка, коробки (вершины белые,
 * серые, красная папка, ~1.5 млн): один K на материал и сторону - зелёный экрана - красил и предметы. Теперь внутри материала и
 * стороны - группы по окраске полигона (нарисованный цвет / его ярчайший канал; почти чёрный - ближе к нулю), K группы - от
 * полигонов, окрашенных как она: вклад другой группы exp(-d² / w²), d - разница окрасок. Плавный переход окраски по стене остаётся
 * плавным, зелёный (0,1,0) и белый (1,1,1) не смешиваются. DC_ROOM_RELIGHT_TINT_SPLIT - ширина w (0.3); 0 - один K на материал и
 * сторону, как было (и подпись карты прежняя). */
static float rl_tint_split_env(void) {
    static float v = -1.f;
    if (v < 0.f) {
        const char* e = getenv("DC_ROOM_RELIGHT_TINT_SPLIT");
        float s = e ? (float)atof(e) : 0.3f;
        if (!(s >= 0.f)) s = 0.f;
        if (s > 4.f) s = 4.f;
        if (s > 0.f)
            std::fprintf(stderr, "relight: material tone per painted colour - the polygons of a material and side take the tone of the ones painted like them (width %.2f; DC_ROOM_RELIGHT_TINT_SPLIT=0 - one tone a material and side as before 10.11 night)%c", s, 10);
        else
            std::fprintf(stderr, "relight: one material tone a material and side as before 10.11 night (DC_ROOM_RELIGHT_TINT_SPLIT=0)%c", 10);
        v = s;
    }
    return v;
}
/* окраска полигона: нарисованный цвет (/ 128) / его ярчайший канал, в [0, 1]; почти чёрный (ярчайший < 0.03) - пропорционально ближе
 * к нулю. Код группы - по 8 ступеней на канал */
static void rl_tint_feat(const double* pc, double* f) {
    double mx = pc[0] > pc[1] ? pc[0] : pc[1];
    if (pc[2] > mx) mx = pc[2];
    const double d = mx > 0.03 ? mx : 0.03;
    for (int c = 0; c < 3; c++) { const double x = pc[c] / d; f[c] = x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x); }
}
static unsigned rl_tint_code(const double* f) {
    unsigned q[3];
    for (int c = 0; c < 3; c++) { const int v = (int)(f[c] * 8.0); q[c] = (unsigned)(v < 0 ? 0 : (v > 7 ? 7 : v)); }
    return q[0] | (q[1] << 3) | (q[2] << 6);
}
/* 10.11 ночь (relight, стыки стен и пола). Игрок: «нижние углы стен... уходят в черное... к полу... хотелось бы, чтобы более-менее
 * геометрия была единой». Точки сбора отскока стояли на рёбрах полигона: низ стены - на полу, край пола - у стены, ребро угла - на
 * соседней стене. Луч из такой точки в сторону соседней поверхности встречал её на расстоянии 0 и не засчитывался: половина
 * полусферы терялась, низ стены получал вдвое меньше отражённого света, а сетка (шаг ~400) растягивала эту темноту на ~350 ед.
 * вверх. Теперь точка сбора - внутри полигона, не ближе m к любому его ребру (у узкого - не больше 0.3 его ширины); точка, чьи лучи
 * часто (от 30 %) упираются в изнанку - она внутри чужой геометрии (низ стены под полом), - берёт свет соседних точек.
 * DC_ROOM_RELIGHT_EDGE=0 - как было (и подпись карты прежняя); DC_ROOM_RELIGHT_EDGE_IN - отступ, по умолчанию 24 */
static float rl_edge_in_env(void) {
    static float v = -1.f;
    if (v < 0.f) {
        const char* e = getenv("DC_ROOM_RELIGHT_EDGE");
        const int on = !(e && *e == '0');
        float m = 24.f;
        e = getenv("DC_ROOM_RELIGHT_EDGE_IN");
        if (e) m = (float)atof(e);
        if (!(m >= 0.f)) m = 0.f;
        if (m > 200.f) m = 200.f;
        v = on ? m : 0.f;
        if (v > 0.f)
            std::fprintf(stderr, "relight: wall and floor junctions - the bounce gather points stay %.0f inside the polygon edges, points inside other geometry take their neighbours' light (DC_ROOM_RELIGHT_EDGE=0 - on the edges as before 10.11 night)%c", v, 10);
        else
            std::fprintf(stderr, "relight: the bounce gather points on the polygon edges as before 10.11 night (DC_ROOM_RELIGHT_EDGE=0)%c", 10);
    }
    return v;
}
/* 12.11.2026 (S38j, ST400, игрок: «границы полигонов очерчиваются сильнее. А нужно, чтобы это все было мягко покрывалось
 * светотенью. Ведь текстура одна и та же, но при этом, как видишь, все в клеточку становится когда включаю наш свет»): плитки одного
 * пола бывают разных палитр (материал - tpage + clut), у каждого материала свой тон K, и ровный пол - в клетку: ступени до 40 % (ST400,
 * полигоны 481 и 482) и без отражённого света, и без силы теней. Плоские соседи (сходятся под углом до DC_ROOM_RELIGHT_FLAT градусов,
 * по умолчанию 10; сглаживание стыков комнаты - если больше): тон в их общей вершине - общий (rl_tone_verts), в текселе - по долям
 * вершин, и их стыки сшиваются всегда (rl_stitch). Соседи другой окраски (rl_tint_feat) тон не смешивают: сшивка берёт их свет в
 * своём тоне (красная рамка у серого пульта ST506 - красная, пульт - серый). 0 - как было (и подпись карты прежняя) */
static float rl_flat_env(void) {
    static float v = -1.f;
    if (v < 0.f) {
        const char* e = getenv("DC_ROOM_RELIGHT_FLAT");
        float a = e ? (float)atof(e) : 10.f;
        if (!(a >= 0.f)) a = 0.f;
        if (a > 45.f) a = 45.f;
        v = a;
        if (v > 0.f)
            std::fprintf(stderr, "relight: flat neighbours (polygons meeting at up to %.0f deg) - the material tone runs smoothly across their shared corners, their seams stitched (DC_ROOM_RELIGHT_FLAT=0 - as before 12.11)%c", v, 10);
        else
            std::fprintf(stderr, "relight: each polygon its own material tone, flat seams stitched only by the room's smooth edges as before 12.11 (DC_ROOM_RELIGHT_FLAT=0)%c", 10);
    }
    return v;
}
/* точка сбора: место (fu, fv) в прямоугольнике полигона (o, U, V) -> внутрь полигона, не ближе m к рёбрам (полуплоскости рёбер,
 * сдвинутые на m, по очереди; у выпуклого - сходится за пару кругов) */
static void rl_inset_at(const LmPt& p, const float* v, int nv, float m, float fu, float fv, float* q) {
    const int ring4[4] = { 0, 1, 3, 2 }, ring3[3] = { 0, 1, 2 };
    const int* rg = nv == 4 ? ring4 : ring3;
    float X[4], Y[4];
    for (int i = 0; i < nv; i++) {
        const float* a = v + rg[i] * 3;
        const float r[3] = { a[0] - p.o[0], a[1] - p.o[1], a[2] - p.o[2] };
        X[i] = r[0] * p.U[0] + r[1] * p.U[1] + r[2] * p.U[2];
        Y[i] = r[0] * p.V[0] + r[1] * p.V[1] + r[2] * p.V[2];
    }
    float a2 = 0.f;
    for (int i = 0; i < nv; i++) { const int j = (i + 1) % nv; a2 += X[i] * Y[j] - X[j] * Y[i]; }
    float x = fu, y = fv;
    if (fabsf(a2) > 1e-3f) {
        const float sgn = a2 > 0.f ? 1.f : -1.f;
        float nx[4] = { 0.f, 0.f, 0.f, 0.f }, ny[4] = { 0.f, 0.f, 0.f, 0.f }, w = 1e30f;
        for (int i = 0; i < nv; i++) {
            const int j = (i + 1) % nv;
            const float dx = X[j] - X[i], dy = Y[j] - Y[i], l = sqrtf(dx * dx + dy * dy);
            if (l < 1e-4f) continue;
            nx[i] = -dy / l * sgn; ny[i] = dx / l * sgn;                 /* внутрь полигона */
            float dmx = 0.f;                                         /* «far» - макрос windows.h */
            for (int k = 0; k < nv; k++) { const float d = (X[k] - X[i]) * nx[i] + (Y[k] - Y[i]) * ny[i]; if (d > dmx) dmx = d; }
            if (dmx < w) w = dmx;
        }
        const float mm = m < 0.3f * w ? m : 0.3f * w;
        for (int it = 0; it < 8; it++) {
            int moved = 0;
            for (int i = 0; i < nv; i++) {
                if (nx[i] == 0.f && ny[i] == 0.f) continue;
                const float d = (x - X[i]) * nx[i] + (y - Y[i]) * ny[i] - mm;
                if (d < 0.f) { x -= d * nx[i]; y -= d * ny[i]; moved = 1; }
            }
            if (!moved) break;
        }
    }
    for (int c = 0; c < 3; c++) q[c] = p.o[c] + p.U[c] * x + p.V[c] * y;
}
static void rl_tint_path(int room, char* out, size_t n, int dirOnly) {
    const char* d = dc_room_bake_dir();
    if (dirOnly) snprintf(out, n, "%s\\..\\tint", d ? d : ".");
    else snprintf(out, n, "%s\\..\\tint\\ST%03X.dctint", d ? d : ".", (unsigned)room);
}
/* файл тона комнаты: 0 - нет, 1 - DCTINT1 (K материала и стороны), 2 - DCTINT2 (суммы групп окраски; lsig - подпись света эталона,
 * area - площадь его модели) */
static int rl_tint_load(int room, std::vector<RlTint>& v, unsigned* lsig, double* area) {
    v.clear();
    if (lsig) *lsig = 0u;
    if (area) *area = 0.0;
    char path[700]; rl_tint_path(room, path, sizeof path, 0);
    FILE* f = fopen(path, "rb");
    if (!f) return 0;
    char ln[1024];
    int ver = 0;
    if (fgets(ln, sizeof ln, f)) {
        if (!strncmp(ln, "DCTINT1", 7)) ver = 1;
        else if (!strncmp(ln, "DCTINT2", 7)) {
            unsigned r = 0u, ms = 0u, ls = 0u; double a = 0.0;
            if (sscanf(ln, "DCTINT2 ST%x model %x lsig %x area %lf", &r, &ms, &ls, &a) == 4 && (int)r == room) {
                ver = 2;
                if (lsig) *lsig = ls;
                if (area) *area = a;
            }
        }
    }
    while (ver && fgets(ln, sizeof ln, f)) {
        RlTint t{};
        if (ver == 1) {
            unsigned m = 0; int c = 0; float r = 0.f, g = 0.f, b = 0.f, a = 0.f;
            if (sscanf(ln, "%x %d %f %f %f %f", &m, &c, &r, &g, &b, &a) != 6) continue;
            t.mat = m; t.cls = c; t.k[0] = r; t.k[1] = g; t.k[2] = b; t.sa = a;
        } else {
            unsigned m = 0, cd = 0; int c = 0;
            if (sscanf(ln, "%x %d %x %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &m, &c, &cd, &t.sp[0], &t.sp[1], &t.sp[2],
                       &t.se[0], &t.se[1], &t.se[2], &t.sa, &t.f[0], &t.f[1], &t.f[2]) != 13) continue;
            t.mat = m; t.cls = c; t.code = cd;
        }
        v.push_back(t);
    }
    fclose(f);
    return ver && !v.empty() ? ver : 0;
}
/* подпись файла тона (время записи и размер; главный поток, раз в 60 кадров) - для подписи карты света студии или мода */
static unsigned rl_tint_sig(int room) {
    static int lastRoom = -1, age = 0;
    static unsigned lastSig = 0u;
    if (room == lastRoom && ++age < 60) return lastSig;
    age = 0; lastRoom = room;
    char path[700]; rl_tint_path(room, path, sizeof path, 0);
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fa)) { lastSig = 0u; return 0u; }
    lastSig = (fa.ftLastWriteTime.dwLowDateTime * 2654435761u) ^ fa.ftLastWriteTime.dwHighDateTime ^ (fa.nFileSizeLow * 40503u) ^ 0x54494E54u;
    if (!lastSig) lastSig = 1u;
    return lastSig;
}
static void rl_bary(const float* v, int nv, const float* q, float* w);
/* 12.11.2026 (S38j): игра красит полигон id у точки x в чёрное - у нарисованного там (цвета вершин по долям, rl_bary) все каналы под
 * 0.1 (13 из 128); красная или голубая краска - не чёрная */
static int rl_black_at(const LmMap& L, int id, const float* x) {
    if (id < 1 || id > L.tot || L.col.size() < (size_t)L.tot * 12u) return 0;
    const float* v = &L.v12[(size_t)(id - 1) * 12];
    const int nv = (L.meta[(size_t)(id - 1)] & 4u) ? 4 : 3;
    float q[3], w[4] = { 0.f, 0.f, 0.f, 0.f };
    lm_closest_poly(x, v, nv, q);
    rl_bary(v, nv, q, w);
    const unsigned char* c = &L.col[(size_t)(id - 1) * 12u];
    for (int k = 0; k < 3; k++) {
        float z = 0.f;
        for (int j = 0; j < nv; j++) z += w[j] * (float)c[j * 3 + k];
        if (z >= 12.8f) return 0;
    }
    return 1;
}
/* 12.11.2026 (S38h, игрок: «края полигонов, они не сглаживаются светом, а наоборот становятся более выделенными... Можно как-то между
 * полигонами все-таки сглаживать свет? Это комната ST10E»): у полигона карты своя сетка текселей (начало, шаг, поворот), свои точки
 * отскока и свой тон K - на общем ребре соседей свет ступенькой, даже у ровного пола из двух полигонов. Сшивка (L.smooth > 0): точки
 * по рёбрам одностороннего полигона (шаг - его тексель); у точки - соседи, чей край через неё проходит (до 4 ед.), что сходятся с ним
 * под углом не больше L.smooth и меж кем над ребром нет стены (отрезок в 20 ед. над обоими); общий свет в точке - сумма света всех
 * поровну (при нарисованной светотени - в долях нарисованного там: ступень краски остаётся); поправка «общий - свой» к середине
 * полигона сходит на нет (полоса до 800 ед., не больше половины полигона от ребра). Поправки - по свету до сшивки. Итог - сколько
 * рёбер сшито. 12.11.2026 (S38j): Tt - тон материала в текселе, Tf - окраска полигона P (rl_tint_feat; пусто - как было): свет
 * соседа другой окраски - в тоне этого полигона (вес окраски exp(-d² / w²), как у групп тона), и красная рамка у серого пульта не
 * сереет, а пульт не краснеет; соседи одной окраски - как было (тон плиток пола сшивается). Свет соседа, у кого нет канала, нужного
 * этому полигону (красная рамка у голубой), не узнать - он в сшивке не участвует. Сосед с тоном 0 во всех каналах (чёрная плитка у
 * игры): если игра и этот полигон здесь красит в чёрное (rl_black_at), свет к краю сходит в черноту, как у игры (ST506: светлые
 * плитки пола у чёрных), иначе у игры тут ступень - она остаётся */
static int rl_stitch(const LmMap& L, const LmBvh& B, const std::vector<LmPt>& P, std::vector<float>& Et, const std::vector<float>& Pl,
                     const std::vector<float>& Tt, const std::vector<float>& Tf, float deg) {
    const int W = L.W;
    const float cth = cosf(std::min(90.f, std::max(0.f, deg)) * 0.017453293f) - 1e-4f;    /* 12.11.2026 (S38j): угол - L.smooth или плоских */
    const float hw = rl_tint_split_env() > 0.f ? rl_tint_split_env() : 0.3f;              /* (S38j) ширина окраски */
    const float pp = Pl.empty() ? 0.f : std::min(1.f, std::max(0.f, L.painted));
    const float kCs = 1024.f, kTol = 4.f, kLift = 20.f, kIn = 12.f;
    const int ring4[4] = { 0, 1, 3, 2 }, ring3[3] = { 0, 1, 2 };
    struct Edg { float a[3], b[3]; int pi; };
    std::vector<Edg> G;
    std::vector<float> cen(P.size() * 3u, 0.f);                          /* середина полигона */
    G.reserve(P.size() * 4u);
    for (size_t i = 0; i < P.size(); i++) {
        const LmPt& p = P[i];
        if (p.two || p.id < 1 || p.id > L.tot) continue;
        const float* v = &L.v12[(size_t)(p.id - 1) * 12];
        const int nv = (L.meta[(size_t)(p.id - 1)] & 4u) ? 4 : 3;
        const int* rg = nv == 4 ? ring4 : ring3;
        for (int j = 0; j < nv; j++) for (int c = 0; c < 3; c++) cen[i * 3u + (size_t)c] += v[j * 3 + c] / (float)nv;
        for (int e = 0; e < nv; e++) {
            const float* a = v + rg[e] * 3;
            const float* b = v + rg[(e + 1) % nv] * 3;
            const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
            if (dx * dx + dy * dy + dz * dz < 1.f) continue;
            Edg g;
            for (int c = 0; c < 3; c++) { g.a[c] = a[c]; g.b[c] = b[c]; }
            g.pi = (int)i;
            G.push_back(g);
        }
    }
    if (G.empty()) return 0;
    auto cell = [&](float x) -> long long { return (long long)floorf(x / kCs); };
    auto ckey = [](long long x, long long y, long long z) -> unsigned long long {
        return (((unsigned long long)(x + 1048576) & 0x1FFFFFull) << 42) | (((unsigned long long)(y + 1048576) & 0x1FFFFFull) << 21) |
               ((unsigned long long)(z + 1048576) & 0x1FFFFFull);
    };
    std::vector<std::pair<unsigned long long, int>> C;                   /* ячейки 1024 ед.: ребро - в каждой ячейке своей рамки */
    for (size_t k = 0; k < G.size(); k++) {
        long long lo[3], hi[3];
        for (int c = 0; c < 3; c++) { lo[c] = cell(std::min(G[k].a[c], G[k].b[c]) - kTol); hi[c] = cell(std::max(G[k].a[c], G[k].b[c]) + kTol); }
        if ((hi[0] - lo[0] + 1) * (hi[1] - lo[1] + 1) * (hi[2] - lo[2] + 1) > 4096) continue;
        for (long long x = lo[0]; x <= hi[0]; x++)
            for (long long y = lo[1]; y <= hi[1]; y++)
                for (long long z = lo[2]; z <= hi[2]; z++) C.push_back(std::make_pair(ckey(x, y, z), (int)k));
    }
    std::sort(C.begin(), C.end());
    /* свет полигона p в точке x (по его текселям, как у отскока) и доля его нарисованного там (pl: нарисованное^pp) */
    auto at = [&](const LmPt& p, const float* x, float* out, float* pl, float* tk) {   /* (S38j) tk - тон там (Tt) */
        const float r[3] = { x[0] - p.o[0], x[1] - p.o[1], x[2] - p.o[2] };
        float s = p.w > 1e-3f ? (r[0] * p.U[0] + r[1] * p.U[1] + r[2] * p.U[2]) * (float)(p.cols - 1) / p.w : 0.f;
        float t = p.h > 1e-3f ? (r[0] * p.V[0] + r[1] * p.V[1] + r[2] * p.V[2]) * (float)(p.rows - 1) / p.h : 0.f;
        s = s < 0.f ? 0.f : (s > (float)(p.cols - 1) ? (float)(p.cols - 1) : s);
        t = t < 0.f ? 0.f : (t > (float)(p.rows - 1) ? (float)(p.rows - 1) : t);
        const int s0 = (int)s, t0 = (int)t, s1 = s0 + 1 < p.cols ? s0 + 1 : s0, t1 = t0 + 1 < p.rows ? t0 + 1 : t0;
        const float fs = s - (float)s0, ft = t - (float)t0;
        const size_t ia = (size_t)(p.y0 + t0) * (size_t)W + (size_t)(p.x0 + s0), ib = (size_t)(p.y0 + t0) * (size_t)W + (size_t)(p.x0 + s1);
        const size_t ic = (size_t)(p.y0 + t1) * (size_t)W + (size_t)(p.x0 + s0), id = (size_t)(p.y0 + t1) * (size_t)W + (size_t)(p.x0 + s1);
        const float wa = (1.f - fs) * (1.f - ft), wb = fs * (1.f - ft), wc = (1.f - fs) * ft, wd = fs * ft;
        for (int q = 0; q < 3; q++) out[q] = Et[ia * 3 + q] * wa + Et[ib * 3 + q] * wb + Et[ic * 3 + q] * wc + Et[id * 3 + q] * wd;
        if (tk) for (int q = 0; q < 3; q++) tk[q] = Tt[ia * 3 + q] * wa + Tt[ib * 3 + q] * wb + Tt[ic * 3 + q] * wc + Tt[id * 3 + q] * wd;
        if (pl) { const float z = Pl[ia] * wa + Pl[ib] * wb + Pl[ic] * wc + Pl[id] * wd; *pl = powf(z > 1e-3f ? z : 1e-3f, pp); }
    };
    /* сторона полигона i от ребра (a, b) у точки x: в его плоскости, к его середине */
    auto inward = [&](size_t i, const float* a, const float* b, const float* x, float* in) {
        const float* n = P[i].n;
        const float e[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
        in[0] = n[1] * e[2] - n[2] * e[1]; in[1] = n[2] * e[0] - n[0] * e[2]; in[2] = n[0] * e[1] - n[1] * e[0];
        const float l = sqrtf(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]);
        if (!(l > 1e-6f)) { in[0] = in[1] = in[2] = 0.f; return; }
        const float* m = &cen[i * 3u];
        const float sg = (m[0] - x[0]) * in[0] + (m[1] - x[1]) * in[1] + (m[2] - x[2]) * in[2] < 0.f ? -1.f : 1.f;
        for (int c = 0; c < 3; c++) in[c] *= sg / l;
    };
    struct Rec { float a[3], b[3], D; int ns; size_t c0; };              /* сшитое ребро: концы, полоса, точки, их поправки с c0 */
    std::vector<std::vector<Rec>> R(P.size());
    std::vector<float> CV;                                               /* поправки: 3 на точку ребра */
    std::vector<int> nb;
    int nst = 0;
    for (size_t k = 0; k < G.size(); k++) {
        if (L.cancel->load()) return nst;
        const Edg& g = G[k];
        const LmPt& p = P[(size_t)g.pi];
        const float ex = g.b[0] - g.a[0], ey = g.b[1] - g.a[1], ez = g.b[2] - g.a[2];
        const float le = sqrtf(ex * ex + ey * ey + ez * ez);
        const float su = p.cols > 1 ? p.w / (float)(p.cols - 1) : 0.f, sv = p.rows > 1 ? p.h / (float)(p.rows - 1) : 0.f;
        float sp = su > 1.f && sv > 1.f ? std::min(su, sv) : std::max(su, sv);
        if (!(sp > 1.f)) sp = 48.f;
        const int ns = std::max(2, std::min(1024, (int)ceilf(le / sp) + 1));
        const float* v = &L.v12[(size_t)(p.id - 1) * 12];
        const int nv = (L.meta[(size_t)(p.id - 1)] & 4u) ? 4 : 3;
        float hm = 0.f;                                                  /* полигон от ребра */
        for (int j = 0; j < nv; j++) {
            const float r[3] = { v[j * 3] - g.a[0], v[j * 3 + 1] - g.a[1], v[j * 3 + 2] - g.a[2] };
            const float c3[3] = { r[1] * ez - r[2] * ey, r[2] * ex - r[0] * ez, r[0] * ey - r[1] * ex };
            hm = std::max(hm, sqrtf(c3[0] * c3[0] + c3[1] * c3[1] + c3[2] * c3[2]) / le);
        }
        float ia[3];
        inward((size_t)g.pi, g.a, g.b, g.a, ia);
        const size_t c0 = CV.size();
        int any = 0;
        for (int s = 0; s < ns; s++) {
            const float u = (float)s / (float)(ns - 1);
            const float x[3] = { g.a[0] + ex * u, g.a[1] + ey * u, g.a[2] + ez * u };
            nb.clear();
            const unsigned long long key = ckey(cell(x[0]), cell(x[1]), cell(x[2]));
            for (auto it = std::lower_bound(C.begin(), C.end(), std::make_pair(key, -1)); it != C.end() && it->first == key; ++it) {
                const Edg& h = G[(size_t)it->second];
                if (h.pi == g.pi || std::find(nb.begin(), nb.end(), h.pi) != nb.end()) continue;
                const LmPt& o = P[(size_t)h.pi];
                if (p.n[0] * o.n[0] + p.n[1] * o.n[1] + p.n[2] * o.n[2] < cth) continue;
                const float hx = h.b[0] - h.a[0], hy = h.b[1] - h.a[1], hz = h.b[2] - h.a[2], hl = hx * hx + hy * hy + hz * hz;
                float w = ((x[0] - h.a[0]) * hx + (x[1] - h.a[1]) * hy + (x[2] - h.a[2]) * hz) / hl;
                w = w < 0.f ? 0.f : (w > 1.f ? 1.f : w);
                const float dx = h.a[0] + hx * w - x[0], dy = h.a[1] + hy * w - x[1], dz = h.a[2] + hz * w - x[2];
                if (dx * dx + dy * dy + dz * dz > kTol * kTol) continue;
                float ib[3], pa[3], pb[3], d[3];                         /* стена на ребре: отрезок над обоими, от одного к другому */
                inward((size_t)h.pi, h.a, h.b, x, ib);
                for (int c = 0; c < 3; c++) {
                    pa[c] = x[c] + ia[c] * kIn + p.n[c] * kLift;
                    pb[c] = x[c] + ib[c] * kIn + o.n[c] * kLift;
                    d[c] = pb[c] - pa[c];
                }
                if (lm_hit(B, pa, d, 1.f, p.id)) continue;
                nb.push_back(h.pi);
            }
            float c3[3] = { 0.f, 0.f, 0.f };
            if (!nb.empty()) {
                float own[3], sum[3], ro = 1.f, rs, ta[3] = { 1.f, 1.f, 1.f };
                int dark = -1;                                           /* (S38j) край у чёрной плитки: 1 - у игры тут чернота, -1 - не узнано */
                const bool hue = !Tt.empty() && Tf.size() >= P.size() * 3u;   /* (S38j) свет соседа другой окраски - в своём тоне */
                at(p, x, own, pp > 0.f ? &ro : nullptr, hue ? ta : nullptr);
                for (int q = 0; q < 3; q++) sum[q] = own[q];
                rs = ro;
                for (int j : nb) {
                    float o3[3], rj = 1.f, tb[3] = { 1.f, 1.f, 1.f };
                    at(P[(size_t)j], x, o3, pp > 0.f ? &rj : nullptr, hue ? tb : nullptr);
                    if (hue) {
                        const float* fa = &Tf[(size_t)g.pi * 3u];
                        const float* fb = &Tf[(size_t)j * 3u];
                        float d2 = 0.f;
                        for (int q = 0; q < 3; q++) { const float d = fa[q] - fb[q]; d2 += d * d; }
                        const float wh = expf(-d2 / (hw * hw));
                        if (wh < 0.999f) {
                            if (std::max(tb[0], std::max(tb[1], tb[2])) < 1e-3f) {   /* у соседа тон 0 во всех каналах (чёрный у игры) */
                                if (dark < 0) dark = rl_black_at(L, p.id, x);   /* и этот полигон игра здесь красит в чёрное */
                                continue;
                            }
                            int lack = 0;                                /* у соседа нет канала, нужного этому (красная рамка у голубой) */
                            for (int q = 0; q < 3; q++) lack |= ta[q] >= 1e-3f && tb[q] < 1e-3f;
                            if (lack) continue;
                        }
                        for (int q = 0; q < 3; q++) o3[q] *= wh + (1.f - wh) * ta[q] / std::max(tb[q], 1e-3f);
                    }
                    for (int q = 0; q < 3; q++) sum[q] += o3[q];
                    rs += rj;
                }
                for (int q = 0; q < 3; q++) c3[q] = dark > 0 ? -own[q] : sum[q] * ro / rs - own[q];   /* (S38j) */
                any = 1;
            }
            CV.push_back(c3[0]); CV.push_back(c3[1]); CV.push_back(c3[2]);
        }
        if (!any) { CV.resize(c0); continue; }
        Rec r;
        for (int c = 0; c < 3; c++) { r.a[c] = g.a[c]; r.b[c] = g.b[c]; }
        r.D = std::max(sp, std::min(800.f, 0.5f * hm));
        r.ns = ns; r.c0 = c0;
        R[(size_t)g.pi].push_back(r);
        nst++;
    }
    for (size_t i = 0; i < P.size(); i++) {                              /* поправки - в тексели полигона, к середине на нет */
        if (R[i].empty()) continue;
        const LmPt& p = P[i];
        const float fu = p.cols > 1 ? p.w / (float)(p.cols - 1) : 0.f, fv = p.rows > 1 ? p.h / (float)(p.rows - 1) : 0.f;
        for (int jy = 0; jy < p.rows; jy++)
            for (int ix = 0; ix < p.cols; ix++) {
                float q[3], acc[3] = { 0.f, 0.f, 0.f }, sw = 0.f;
                for (int c = 0; c < 3; c++) q[c] = p.o[c] + p.U[c] * (fu * (float)ix) + p.V[c] * (fv * (float)jy);
                for (const Rec& r : R[i]) {
                    const float ex = r.b[0] - r.a[0], ey = r.b[1] - r.a[1], ez = r.b[2] - r.a[2], l2 = ex * ex + ey * ey + ez * ez;
                    float u = ((q[0] - r.a[0]) * ex + (q[1] - r.a[1]) * ey + (q[2] - r.a[2]) * ez) / l2;
                    u = u < 0.f ? 0.f : (u > 1.f ? 1.f : u);
                    const float dx = r.a[0] + ex * u - q[0], dy = r.a[1] + ey * u - q[1], dz = r.a[2] + ez * u - q[2];
                    const float d = sqrtf(dx * dx + dy * dy + dz * dz);
                    if (d >= r.D) continue;
                    const float w = 1.f - d / r.D, fk = u * (float)(r.ns - 1);
                    const int k0 = std::min(r.ns - 2, (int)fk);
                    const float t = fk - (float)k0;
                    const float* cv = &CV[r.c0 + (size_t)k0 * 3u];
                    for (int c = 0; c < 3; c++) acc[c] += w * (cv[c] * (1.f - t) + cv[3 + c] * t);
                    sw += w;
                }
                if (!(sw > 0.f)) continue;
                const float nm = sw > 1.f ? 1.f / sw : 1.f;
                float* e = &Et[((size_t)(p.y0 + jy) * (size_t)W + (size_t)(p.x0 + ix)) * 3u];
                for (int c = 0; c < 3; c++) { const float z = e[c] + acc[c] * nm; e[c] = z > 0.f ? z : 0.f; }
            }
    }
    return nst;
}
/* 12.11.2026 (S38j): тон плоских соседей по вершинам (rl_flat_env). K и среднее нарисованное группы - на полигон; в вершине
 * одностороннего полигона с тоном - их среднее по полигонам с той же вершиной (до 2 ед.), что сходятся с ним под углом не больше deg,
 * окрашены как он (вес exp(-d² / w²), d - разница окрасок Tf, w - ширина тона по окраске или 0.3: красная рамка у серого пульта,
 * кровь на сером полу - свои; яркость окраски не в счёт) или кому игра красит эту вершину тем же цветом (не чёрным; каналы - до 4 + 6 %
 * ярчайшего: вершина общая, как у цельной сетки, и при разной окраске полигонов в целом - ST10E, полигоны 99 и 100) и меж кем у
 * вершины нет стены (отрезок в 20 ед. над обоими, по 12 ед. внутрь к их серединам); вес полигона - его угол при вершине × больший из
 * весов окраски и цвета вершины. В текселе - по долям вершин (rl_bary). TV - 16 на полигон P (4 вершины: K r g b,
 * среднее нарисованное); у полигона без таких соседей TV[i * 16 + 3] < 0 - тон как был. Итог - сколько полигонов с тоном по вершинам */
static int rl_tone_verts(const LmMap& L, const LmBvh& B, const std::vector<LmPt>& P, const std::vector<int>& pkey,
                         const std::vector<float>& Kv, const std::vector<double>& gmv, const std::vector<float>& Tf, float deg,
                         std::vector<float>& TV) {
    TV.assign(P.size() * 16u, -1.f);
    const int ring4[4] = { 0, 1, 3, 2 }, ring3[3] = { 0, 1, 2 };
    const float kCs = 8.f, kTol = 2.f, kLift = 20.f, kIn = 12.f;
    const float cth = cosf(std::min(90.f, std::max(0.f, deg)) * 0.017453293f) - 1e-4f;
    const double hw = rl_tint_split_env() > 0.f ? (double)rl_tint_split_env() : 0.3;
    struct Vr { unsigned long long k; float x[3]; int pi, vi; float a; };
    std::vector<Vr> R;
    std::vector<float> cen(P.size() * 3u, 0.f);                          /* середина полигона */
    auto cell = [&](float x) -> long long { return (long long)floorf(x / kCs); };
    auto ckey = [](long long x, long long y, long long z) -> unsigned long long {
        return (((unsigned long long)(x + 1048576) & 0x1FFFFFull) << 42) | (((unsigned long long)(y + 1048576) & 0x1FFFFFull) << 21) |
               ((unsigned long long)(z + 1048576) & 0x1FFFFFull);
    };
    R.reserve(P.size() * 4u);
    for (size_t i = 0; i < P.size(); i++) {
        const LmPt& p = P[i];
        if (p.two || pkey[i] < 0 || p.id < 1 || p.id > L.tot) continue;
        const float* v = &L.v12[(size_t)(p.id - 1) * 12];
        const int nv = (L.meta[(size_t)(p.id - 1)] & 4u) ? 4 : 3;
        const int* rg = nv == 4 ? ring4 : ring3;
        for (int j = 0; j < nv; j++) for (int c = 0; c < 3; c++) cen[i * 3u + (size_t)c] += v[j * 3 + c] / (float)nv;
        for (int e = 0; e < nv; e++) {
            const int j = rg[e], jp = rg[(e + nv - 1) % nv], jn = rg[(e + 1) % nv];
            float da[3], db[3];
            for (int c = 0; c < 3; c++) { da[c] = v[jp * 3 + c] - v[j * 3 + c]; db[c] = v[jn * 3 + c] - v[j * 3 + c]; }
            const float la = sqrtf(da[0] * da[0] + da[1] * da[1] + da[2] * da[2]), lb = sqrtf(db[0] * db[0] + db[1] * db[1] + db[2] * db[2]);
            float ang = 0.f;
            if (la > 1e-3f && lb > 1e-3f) {
                float d = (da[0] * db[0] + da[1] * db[1] + da[2] * db[2]) / (la * lb);
                d = d < -1.f ? -1.f : (d > 1.f ? 1.f : d);
                ang = acosf(d);
            }
            Vr r;
            for (int c = 0; c < 3; c++) r.x[c] = v[j * 3 + c];
            r.k = ckey(cell(r.x[0]), cell(r.x[1]), cell(r.x[2]));
            r.pi = (int)i; r.vi = j; r.a = ang > 1e-4f ? ang : 1e-4f;
            R.push_back(r);
        }
    }
    if (R.empty()) return 0;
    std::vector<int> ord(R.size());
    for (size_t m = 0; m < R.size(); m++) ord[m] = (int)m;
    std::sort(ord.begin(), ord.end(), [&](int a, int b) { return R[(size_t)a].k < R[(size_t)b].k; });
    std::vector<unsigned char> mix(P.size(), 0);
    for (size_t m = 0; m < R.size(); m++) {
        if ((m & 255u) == 0u && L.cancel->load()) return 0;
        const Vr& r = R[m];
        const LmPt& p = P[(size_t)r.pi];
        const int ga = pkey[(size_t)r.pi];
        const float* fa = &Tf[(size_t)r.pi * 3u];
        double sw = (double)r.a, s4[4];
        for (int c = 0; c < 3; c++) s4[c] = sw * (double)Kv[(size_t)ga * 3u + (size_t)c];
        s4[3] = sw * gmv[(size_t)ga];
        float ia[3];                                                     /* от вершины внутрь полигона */
        {
            const float* mc = &cen[(size_t)r.pi * 3u];
            for (int c = 0; c < 3; c++) ia[c] = mc[c] - r.x[c];
            const float l = sqrtf(ia[0] * ia[0] + ia[1] * ia[1] + ia[2] * ia[2]);
            for (int c = 0; c < 3; c++) ia[c] = l > 1e-3f ? ia[c] / l : 0.f;
        }
        const long long cx = cell(r.x[0]), cy = cell(r.x[1]), cz = cell(r.x[2]);
        for (int dz = -1; dz <= 1; dz++)
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    const unsigned long long key = ckey(cx + dx, cy + dy, cz + dz);
                    auto it = std::lower_bound(ord.begin(), ord.end(), key, [&](int a, unsigned long long k) { return R[(size_t)a].k < k; });
                    for (; it != ord.end() && R[(size_t)*it].k == key; ++it) {
                        const Vr& o = R[(size_t)*it];
                        if (o.pi == r.pi) continue;
                        const float ex = o.x[0] - r.x[0], ey = o.x[1] - r.x[1], ez = o.x[2] - r.x[2];
                        if (ex * ex + ey * ey + ez * ez > kTol * kTol) continue;
                        const LmPt& q = P[(size_t)o.pi];
                        if (p.n[0] * q.n[0] + p.n[1] * q.n[1] + p.n[2] * q.n[2] < cth) continue;
                        const float* fb = &Tf[(size_t)o.pi * 3u];
                        double d2 = 0.0;                                 /* окраска обоих */
                        for (int c = 0; c < 3; c++) { const double d = (double)fa[c] - (double)fb[c]; d2 += d * d; }
                        double wf = exp(-d2 / (hw * hw));
                        {                                                /* игра красит эту вершину у обоих одним цветом (не чёрным) - она общая */
                            const unsigned char* ca = &L.col[(size_t)(p.id - 1) * 12u + (size_t)r.vi * 3u];
                            const unsigned char* cb = &L.col[(size_t)(q.id - 1) * 12u + (size_t)o.vi * 3u];
                            int dm = 0, mx = 0;
                            for (int c = 0; c < 3; c++) {
                                const int d = (int)ca[c] - (int)cb[c];
                                dm = std::max(dm, d < 0 ? -d : d);
                                mx = std::max(mx, (int)std::max(ca[c], cb[c]));
                            }
                            const double u = (double)dm / (4.0 + 0.06 * (double)mx);
                            if (mx >= 13 && u < 1.0) wf = std::max(wf, (1.0 - u * u) * (1.0 - u * u));
                        }
                        if (wf < 1e-3) continue;                         /* другая окраска - тон свой */
                        float ib[3], pa[3], dd[3];                       /* стена у вершины: отрезок над обоими, от одного к другому */
                        const float* mc = &cen[(size_t)o.pi * 3u];
                        for (int c = 0; c < 3; c++) ib[c] = mc[c] - o.x[c];
                        const float l = sqrtf(ib[0] * ib[0] + ib[1] * ib[1] + ib[2] * ib[2]);
                        for (int c = 0; c < 3; c++) {
                            ib[c] = l > 1e-3f ? ib[c] / l : 0.f;
                            pa[c] = r.x[c] + ia[c] * kIn + p.n[c] * kLift;
                            dd[c] = o.x[c] + ib[c] * kIn + q.n[c] * kLift - pa[c];
                        }
                        if (lm_hit(B, pa, dd, 1.f, p.id)) continue;
                        const int gb = pkey[(size_t)o.pi];
                        const double w = (double)o.a * wf;
                        for (int c = 0; c < 3; c++) s4[c] += w * (double)Kv[(size_t)gb * 3u + (size_t)c];
                        s4[3] += w * gmv[(size_t)gb];
                        sw += w;
                        mix[(size_t)r.pi] = 1;
                    }
                }
        float* tv = &TV[(size_t)r.pi * 16u + (size_t)r.vi * 4u];
        for (int c = 0; c < 4; c++) tv[c] = (float)(s4[c] / sw);
    }
    int n = 0;
    for (size_t i = 0; i < P.size(); i++) {
        if (mix[i]) n++;
        else TV[i * 16u + 3u] = -1.f;
    }
    return n;
}
/* после прямого света (Ed: W*H*3, на месте становится итогом): отскок, тон, половинные float в L.E. 0 - отменено */
/* 12.11.2026 (S38h): Bk - заслонённый свет ламп в текселях (пусто - сила теней 1), Pl - яркость нарисованного в текселях (пусто - без
 * нарисованной светотени) */
static int rl_finish(LmMap& L, const LmBvh& B, const std::vector<LmPt>& P, std::vector<float>& Ed, std::vector<float>& Bk,
                     const std::vector<float>& Pl) {
    const int W = L.W, tot = L.tot;
    LARGE_INTEGER qf, q0, q1; QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&q0);
    std::vector<float>& Et = Ed;                                         /* свет итог: прямой + отражённый (после сбора), × тон */
    if (L.bounce > 0.f && L.brays > 0 && L.nbounce > 0 && !P.empty()) {
        std::vector<int> pidx((size_t)tot + 2, -1);
        for (size_t i = 0; i < P.size(); i++) if (P[i].id >= 0 && P[i].id <= tot) pidx[(size_t)P[i].id] = (int)i;
        /* место точки x на полигоне p в его текселях (s, t - в пределах полигона) и свет S там (S - W*H*3 на тексель): для первого
         * отскока S - прямой свет, для следующих (10.11 ночь) - свет прошлого отскока на текселях */
        auto stAt = [&](const LmPt& p, const float* x, float* st) {
            const float r[3] = { x[0] - p.o[0], x[1] - p.o[1], x[2] - p.o[2] };
            float s = p.w > 1e-3f ? (r[0] * p.U[0] + r[1] * p.U[1] + r[2] * p.U[2]) * (float)(p.cols - 1) / p.w : 0.f;
            float t = p.h > 1e-3f ? (r[0] * p.V[0] + r[1] * p.V[1] + r[2] * p.V[2]) * (float)(p.rows - 1) / p.h : 0.f;
            s = s < 0.f ? 0.f : (s > (float)(p.cols - 1) ? (float)(p.cols - 1) : s);
            t = t < 0.f ? 0.f : (t > (float)(p.rows - 1) ? (float)(p.rows - 1) : t);
            st[0] = s; st[1] = t;
        };
        auto lightAt = [&](const float* S, const LmPt& p, float s, float t, float* out) {
            const int s0 = (int)s, t0 = (int)t, s1 = s0 + 1 < p.cols ? s0 + 1 : s0, t1 = t0 + 1 < p.rows ? t0 + 1 : t0;
            const float fs = s - (float)s0, ft = t - (float)t0;
            const size_t a = ((size_t)(p.y0 + t0) * (size_t)W + (size_t)(p.x0 + s0)) * 3u, b = ((size_t)(p.y0 + t0) * (size_t)W + (size_t)(p.x0 + s1)) * 3u;
            const size_t c = ((size_t)(p.y0 + t1) * (size_t)W + (size_t)(p.x0 + s0)) * 3u, d = ((size_t)(p.y0 + t1) * (size_t)W + (size_t)(p.x0 + s1)) * 3u;
            for (int q = 0; q < 3; q++)
                out[q] = (S[a + q] * (1.f - fs) + S[b + q] * fs) * (1.f - ft) + (S[c + q] * (1.f - fs) + S[d + q] * fs) * ft;
        };
        std::vector<int> gc(P.size()), gr(P.size());
        std::vector<long long> goff(P.size() + 1, 0);
        long long ng = 0;
        for (size_t i = 0; i < P.size(); i++) {
            gc[i] = std::max(2, std::min(24, (int)ceilf(P[i].w / 400.f) + 1));
            gr[i] = std::max(2, std::min(24, (int)ceilf(P[i].h / 400.f) + 1));
            goff[i] = ng; ng += (long long)gc[i] * gr[i] * (P[i].two ? 2 : 1);
        }
        int nr = L.brays;
        while (nr > 16 && ng * nr > 6000000LL) nr -= 8;                 /* до ~6 млн лучей на комнату */
        L.brays = nr; L.ngath = (int)ng;
        std::vector<float> hs((size_t)nr * 2);                           /* точки Хаммерсли: радиус и угол */
        for (int r = 0; r < nr; r++) {
            unsigned b = (unsigned)r;
            b = (b << 16) | (b >> 16); b = ((b & 0x55555555u) << 1) | ((b & 0xAAAAAAAAu) >> 1); b = ((b & 0x33333333u) << 2) | ((b & 0xCCCCCCCCu) >> 2);
            b = ((b & 0x0F0F0F0Fu) << 4) | ((b & 0xF0F0F0F0u) >> 4); b = ((b & 0x00FF00FFu) << 8) | ((b & 0xFF00FF00u) >> 8);
            hs[(size_t)r * 2] = ((float)r + 0.5f) / (float)nr; hs[(size_t)r * 2 + 1] = (float)b * 2.3283064e-10f;
        }
        /* 10.11 ночь (relight): N отскоков (DC_ROOM_RELIGHT_BOUNCES). Отскок b - те же точки сбора и те же лучи, тот же альбедо,
         * свет в месте попадания - свет отскока b-1 на текселях (до тона); итог = прямой + все отскоки. Попадания лучей первого
         * отскока (полигон и место в его текселях) запоминаются, следующие берут их без трассировки; памяти не хватило или
         * DC_ROOM_RELIGHT_BOUNCE_CACHE=0 - те же лучи трассируются заново (итог тот же, байт в байт) */
        const int NB = L.nbounce;
        struct RlHit { int pj; float s, t; };
        std::vector<RlHit> hit;
        if (NB > 1 && rl_bounce_cache_env()) { try { hit.resize((size_t)ng * (size_t)nr); } catch (...) { std::vector<RlHit>().swap(hit); } }
        L.bcache = hit.empty() ? 0 : 1;
        const float gin = L.gin;                                         /* 10.11 ночь: стыки (rl_edge_in_env) */
        std::vector<unsigned char> gbad;                                 /* точка сбора внутри чужой геометрии */
        if (gin > 0.f) gbad.assign((size_t)ng, 0);
        std::vector<float> G((size_t)ng * 3u, 0.f), Bprev, Bcur;
        long long traced = 0;
        const unsigned hc = std::thread::hardware_concurrency();
        int K = (int)(hc / 2u);
        if (K < 1) K = 1;
        if (K > 8) K = 8;
        for (int bi = 1; bi <= NB; bi++) {
            const float* S = bi == 1 ? Ed.data() : Bprev.data();
            const int trace = bi == 1 || hit.empty(), store = bi == 1 && !hit.empty();
            std::atomic<int> next{ 0 };
            std::atomic<long long> rays{ 0 };
            auto work = [&]() {
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
                long long cnt = 0;
                for (;;) {
                    if (L.cancel->load()) break;
                    const int i = next.fetch_add(1);
                    if (i >= (int)P.size()) break;
                    const LmPt& p = P[(size_t)i];
                    const float* v = &L.v12[(size_t)(p.id - 1) * 12];
                    const int nv = (L.meta[(size_t)(p.id - 1)] & 4u) ? 4 : 3;
                    const int sides = p.two ? 2 : 1;
                    for (int sd = 0; sd < sides; sd++) {
                        const float sg = sd ? -1.f : 1.f;
                        for (int gy = 0; gy < gr[(size_t)i]; gy++)
                            for (int gx = 0; gx < gc[(size_t)i]; gx++) {
                                const size_t gi = (size_t)goff[(size_t)i] + ((size_t)sd * (size_t)gr[(size_t)i] + (size_t)gy) * (size_t)gc[(size_t)i] + (size_t)gx;
                                float sum[3] = { 0.f, 0.f, 0.f };
                                if (!trace) {                            /* отскок 2+ по запомненным попаданиям */
                                    const RlHit* hr = &hit[gi * (size_t)nr];
                                    for (int r = 0; r < nr; r++) {
                                        if (hr[r].pj < 0) continue;
                                        float e[3]; lightAt(S, P[(size_t)hr[r].pj], hr[r].s, hr[r].t, e);
                                        for (int c = 0; c < 3; c++) sum[c] += e[c];
                                    }
                                } else {
                                    float s[3], q[3];
                                    const float fu = (float)gx / (float)(gc[(size_t)i] - 1) * p.w, fv = (float)gy / (float)(gr[(size_t)i] - 1) * p.h;
                                    if (gin > 0.f) rl_inset_at(p, v, nv, gin, fu, fv, q);   /* внутрь от рёбер */
                                    else {
                                        for (int c = 0; c < 3; c++) s[c] = p.o[c] + p.U[c] * fu + p.V[c] * fv;
                                        lm_closest_poly(s, v, nv, q);
                                    }
                                    int nback = 0;
                                    unsigned hsd = (unsigned)p.id * 2654435761u ^ (unsigned)gx * 73856093u ^ (unsigned)gy * 19349663u ^ (unsigned)sd * 83492791u;
                                    hsd ^= hsd >> 15; hsd *= 2246822519u; hsd ^= hsd >> 13; hsd *= 3266489917u; hsd ^= hsd >> 16;
                                    const float rot = (float)(hsd & 0xFFFFu) / 65536.f, rot2 = (float)(hsd >> 16) / 65536.f;
                                    const float ro[3] = { q[0] + p.n[0] * 4.f * sg, q[1] + p.n[1] * 4.f * sg, q[2] + p.n[2] * 4.f * sg };
                                    for (int r = 0; r < nr; r++) {
                                        RlHit* hw = store ? &hit[gi * (size_t)nr + (size_t)r] : nullptr;
                                        if (hw) hw->pj = -1;
                                        float u1 = hs[(size_t)r * 2] + rot2; if (u1 >= 1.f) u1 -= 1.f;
                                        const float ph = 6.2831853f * (hs[(size_t)r * 2 + 1] + rot);
                                        const float rr = sqrtf(u1), lx = rr * cosf(ph), ly = rr * sinf(ph), lz = sqrtf(std::max(0.f, 1.f - u1)) * sg;
                                        const float d[3] = { p.U[0] * lx + p.V[0] * ly + p.n[0] * lz, p.U[1] * lx + p.V[1] * ly + p.n[1] * lz,
                                                             p.U[2] * lx + p.V[2] * ly + p.n[2] * lz };
                                        float th = 0.f;
                                        cnt++;
                                        const int hi = lm_hit_near(B, ro, d, 40000.f, p.id, &th);
                                        if (hi < 0) continue;            /* в пустоту (небо ночи) - ничего */
                                        const int pid = B.t[(size_t)hi].id;
                                        const int pj = (pid >= 0 && pid <= tot) ? pidx[(size_t)pid] : -1;
                                        if (pj < 0) continue;
                                        const LmPt& hp = P[(size_t)pj];
                                        if (!hp.two && hp.n[0] * d[0] + hp.n[1] * d[1] + hp.n[2] * d[2] > 0.f) { nback++; continue; }   /* изнанка - тёмная */
                                        const float x[3] = { ro[0] + d[0] * th, ro[1] + d[1] * th, ro[2] + d[2] * th };
                                        float st[2]; stAt(hp, x, st);
                                        if (hw) { hw->pj = pj; hw->s = st[0]; hw->t = st[1]; }
                                        float e[3]; lightAt(S, hp, st[0], st[1], e);
                                        for (int c = 0; c < 3; c++) sum[c] += e[c];
                                    }
                                    if (!gbad.empty()) gbad[gi] = (nback * 10 >= nr * 3) ? 1 : 0;
                                }
                                float* g = &G[gi * 3u];
                                for (int c = 0; c < 3; c++) g[c] = sum[c] / (float)nr * L.bounce;
                            }
                    }
                }
                rays += cnt;
            };
            std::vector<std::thread> th;
            for (int i = 1; i < K; i++) { try { th.emplace_back(work); } catch (...) { break; } }
            work();
            for (auto& t : th) t.join();
            traced += rays.load();
            L.nbray = traced;
            if (L.cancel->load()) return 0;
            /* 10.11 ночь (стыки): точка внутри чужой геометрии - свет соседних точек своей сетки (волной от годных); вся сетка
             * такая - как есть */
            if (!gbad.empty()) {
                int nbad = 0;
                for (size_t i = 0; i < P.size(); i++) {
                    const int cw = gc[i], ch = gr[i], sides = P[i].two ? 2 : 1, nc = cw * ch;
                    for (int sd = 0; sd < sides; sd++) {
                        const size_t g0 = (size_t)goff[i] + (size_t)sd * (size_t)nc;
                        int bad = 0;
                        for (int z = 0; z < nc; z++) bad += gbad[g0 + (size_t)z];
                        if (!bad) continue;
                        nbad += bad;
                        if (bad == nc) continue;
                        std::vector<unsigned char> ok((size_t)nc), ok2;
                        for (int z = 0; z < nc; z++) ok[(size_t)z] = gbad[g0 + (size_t)z] ? 0 : 1;
                        for (int pass = 0; pass < cw + ch; pass++) {
                            ok2 = ok;
                            int left = 0;
                            for (int y = 0; y < ch; y++)
                                for (int x = 0; x < cw; x++) {
                                    const int z = y * cw + x;
                                    if (ok[(size_t)z]) continue;
                                    const int nbx[4] = { x - 1, x + 1, x, x }, nby[4] = { y, y, y - 1, y + 1 };
                                    float s3[3] = { 0.f, 0.f, 0.f };
                                    int n = 0;
                                    for (int k = 0; k < 4; k++) {
                                        if (nbx[k] < 0 || nbx[k] >= cw || nby[k] < 0 || nby[k] >= ch) continue;
                                        const int zz = nby[k] * cw + nbx[k];
                                        if (!ok[(size_t)zz]) continue;
                                        for (int c = 0; c < 3; c++) s3[c] += G[(g0 + (size_t)zz) * 3u + (size_t)c];
                                        n++;
                                    }
                                    if (n) { for (int c = 0; c < 3; c++) G[(g0 + (size_t)z) * 3u + (size_t)c] = s3[c] / (float)n; ok2[(size_t)z] = 1; }
                                    else left++;
                                }
                            ok.swap(ok2);
                            if (!left) break;
                        }
                    }
                }
                if (bi == 1) L.nbad = nbad;
            }
            /* сетка: сгладить [1 2 1] по строкам и столбцам, растянуть на тексели полигона (у двустороннего - среднее двух сторон);
             * в итог, а если будет следующий отскок - и в свет этого отскока на текселях */
            float* dst = nullptr;
            if (bi < NB) { Bcur.assign(Ed.size(), 0.f); dst = Bcur.data(); }
            for (size_t i = 0; i < P.size(); i++) {
                const LmPt& p = P[i];
                const int cw = gc[i], ch = gr[i], sides = p.two ? 2 : 1;
                std::vector<float> g((size_t)cw * ch * 3u, 0.f), tmp((size_t)cw * ch * 3u);
                for (int sd = 0; sd < sides; sd++)
                    for (size_t z = 0; z < (size_t)cw * ch * 3u; z++) g[z] += G[(size_t)goff[i] * 3u + (size_t)sd * cw * ch * 3u + z] / (float)sides;
                if (cw >= 3) {
                    for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) for (int c = 0; c < 3; c++) {
                        const int xl = x > 0 ? x - 1 : x, xr = x + 1 < cw ? x + 1 : x;
                        tmp[((size_t)y * cw + x) * 3 + c] = 0.25f * g[((size_t)y * cw + xl) * 3 + c] + 0.5f * g[((size_t)y * cw + x) * 3 + c] + 0.25f * g[((size_t)y * cw + xr) * 3 + c];
                    }
                    g.swap(tmp);
                }
                if (ch >= 3) {
                    for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) for (int c = 0; c < 3; c++) {
                        const int yu = y > 0 ? y - 1 : y, yd = y + 1 < ch ? y + 1 : y;
                        tmp[((size_t)y * cw + x) * 3 + c] = 0.25f * g[((size_t)yu * cw + x) * 3 + c] + 0.5f * g[((size_t)y * cw + x) * 3 + c] + 0.25f * g[((size_t)yd * cw + x) * 3 + c];
                    }
                    g.swap(tmp);
                }
                for (int jy = 0; jy < p.rows; jy++)
                    for (int ix = 0; ix < p.cols; ix++) {
                        const float fx = p.cols > 1 ? (float)ix * (float)(cw - 1) / (float)(p.cols - 1) : 0.f;
                        const float fy = p.rows > 1 ? (float)jy * (float)(ch - 1) / (float)(p.rows - 1) : 0.f;
                        const int x0 = std::min((int)fx, cw - 1), y0 = std::min((int)fy, ch - 1), x1 = std::min(x0 + 1, cw - 1), y1 = std::min(y0 + 1, ch - 1);
                        const float ax = fx - (float)x0, ay = fy - (float)y0;
                        const size_t o = ((size_t)(p.y0 + jy) * (size_t)W + (size_t)(p.x0 + ix)) * 3u;
                        for (int c = 0; c < 3; c++) {
                            const float val = (g[((size_t)y0 * cw + x0) * 3 + c] * (1.f - ax) + g[((size_t)y0 * cw + x1) * 3 + c] * ax) * (1.f - ay)
                                            + (g[((size_t)y1 * cw + x0) * 3 + c] * (1.f - ax) + g[((size_t)y1 * cw + x1) * 3 + c] * ax) * ay;
                            Et[o + c] += val;
                            if (dst) dst[o + c] += val;
                        }
                    }
            }
            if (dst) Bprev.swap(Bcur);
            if (bi == 1) { LARGE_INTEGER qb; QueryPerformanceCounter(&qb); L.msB1 = (double)(qb.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart; }
        }
    }
    std::vector<float> Tt, Tf;                                           /* 12.11.2026 (S38j): тон в текселе, окраска полигона - для сшивки */
    if (L.tint && L.mat.size() >= (size_t)tot && L.col.size() >= (size_t)tot * 12u) {
        /* 10.11 ночь: группа - материал, сторона и окраска полигона (rl_tint_split_env); K группы - от групп той же стороны того же
         * материала с весом окраски (ширина 0 - все с весом 1: один K на материал и сторону, как было) */
        const double tsw = (double)rl_tint_split_env();
        const int nanOk = lm_nan_fix_env();                              /* 10.11 ночь: в суммах тона только числа */
        long long nanT = 0;
        struct Acc { unsigned mat; int cls; unsigned code; double sp[3], se[3], sa, sf[3]; };
        std::vector<Acc> acc;
        std::vector<int> pkey(P.size(), -1);
        if (rl_flat_env() > 0.f) Tf.assign(P.size() * 3u, 1.f);         /* 12.11.2026 (S38j): окраска полигона (rl_tint_feat) */
        for (size_t i = 0; i < P.size(); i++) {
            const LmPt& p = P[i];
            const int k = p.id - 1;
            const unsigned m = L.mat[(size_t)k];
            if (m == 0xFFFFFFFFu) continue;
            /* сторона: 0 пол (лицом вверх, -Y), 1 потолок, 2 стена; у двустороннего 3 - лежит, 2 - стоит */
            const int cls = p.two ? (fabsf(p.n[1]) > 0.7f ? 3 : 2) : (p.n[1] < -0.7f ? 0 : (p.n[1] > 0.7f ? 1 : 2));
            double pc[3] = { 0.0, 0.0, 0.0 };
            const int nv = (L.meta[(size_t)k] & 4u) ? 4 : 3;
            for (int q = 0; q < nv; q++) for (int c = 0; c < 3; c++) pc[c] += (double)L.col[(size_t)k * 12u + (size_t)q * 3u + (size_t)c] / 128.0 / (double)nv;
            double fe[3];
            rl_tint_feat(pc, fe);
            if (!Tf.empty()) for (int c = 0; c < 3; c++) Tf[i * 3u + (size_t)c] = (float)fe[c];
            const unsigned code = rl_tint_code(fe);
            int a = -1;
            for (size_t j = 0; j < acc.size(); j++) if (acc[j].mat == m && acc[j].cls == cls && acc[j].code == code) { a = (int)j; break; }
            if (a < 0) { Acc z{}; z.mat = m; z.cls = cls; z.code = code; acc.push_back(z); a = (int)acc.size() - 1; }
            pkey[i] = a;
            const float* v = &L.v12[(size_t)k * 12];
            auto triA = [&](int i0, int i1, int i2) -> double {
                const double e1[3] = { v[i1 * 3] - v[i0 * 3], v[i1 * 3 + 1] - v[i0 * 3 + 1], v[i1 * 3 + 2] - v[i0 * 3 + 2] };
                const double e2[3] = { v[i2 * 3] - v[i0 * 3], v[i2 * 3 + 1] - v[i0 * 3 + 1], v[i2 * 3 + 2] - v[i0 * 3 + 2] };
                const double cx = e1[1] * e2[2] - e1[2] * e2[1], cy = e1[2] * e2[0] - e1[0] * e2[2], cz = e1[0] * e2[1] - e1[1] * e2[0];
                return 0.5 * sqrt(cx * cx + cy * cy + cz * cz);
            };
            const double area = triA(0, 1, 2) + (nv == 4 ? triA(1, 3, 2) : 0.0);
            double ec[3] = { 0.0, 0.0, 0.0 }, nt = 0.0;
            for (int jy = 0; jy < p.rows; jy++)
                for (int ix = 0; ix < p.cols; ix++) {
                    const size_t o = ((size_t)(p.y0 + jy) * (size_t)W + (size_t)(p.x0 + ix)) * 3u;
                    if (!(Et[o] == Et[o] && Et[o + 1] == Et[o + 1] && Et[o + 2] == Et[o + 2])) { nanT++; if (nanOk) continue; }
                    for (int c = 0; c < 3; c++) ec[c] += Et[o + c];
                    nt += 1.0;
                }
            if (!nanOk) nt = (double)p.cols * (double)p.rows;
            for (int c = 0; c < 3; c++) {
                if (nt > 0.0) { acc[(size_t)a].sp[c] += area * pc[c]; acc[(size_t)a].se[c] += area * ec[c] / nt; }
                acc[(size_t)a].sf[c] += area * fe[c];
            }
            acc[(size_t)a].sa += area;
        }
        if (nanT > 0)
            std::fprintf(stderr, "relight: ST%03X - %lld points of the light are not a number before the material tone (black on the map; %s)%c",
                         (unsigned)L.room, nanT, nanOk ? "the tone counts the others" : "the tone of their materials is lost", 10);
        auto wOf = [&](const double* fa, const double* fb) -> double {     /* вес окраски fb для окраски fa */
            if (!(tsw > 0.0)) return 1.0;
            double d2 = 0.0;
            for (int c = 0; c < 3; c++) { const double d = fa[c] - fb[c]; d2 += d * d; }
            return exp(-d2 / (tsw * tsw));
        };
        std::vector<RlTint> file;
        const int fver = L.src != 1 ? rl_tint_load(L.room, file, nullptr, nullptr) : 0;
        const int fromFile = fver != 0;
        std::vector<float> Kv(acc.size() * 3u, 1.f);
        for (size_t j = 0; j < acc.size(); j++) {
            double fj[3];
            for (int c = 0; c < 3; c++) fj[c] = acc[j].sa > 0.0 ? acc[j].sf[c] / acc[j].sa : 1.0;
            int got = 0;
            if (fver == 2) {                                             /* эталон по группам: K из его сумм, с весом окраски */
                double sp[3] = { 0.0, 0.0, 0.0 }, se[3] = { 0.0, 0.0, 0.0 }, sa = 0.0, wmx = 0.0;
                for (const RlTint& t : file) {
                    if (t.mat != acc[j].mat || t.cls != acc[j].cls) continue;
                    const double w = wOf(fj, t.f);
                    if (w < 1e-6) continue;
                    if (w > wmx) wmx = w;
                    for (int c = 0; c < 3; c++) { sp[c] += w * t.sp[c]; se[c] += w * t.se[c]; }
                    sa += w * t.sa;
                }
                if (wmx >= 0.1) {                                        /* в эталоне есть полигоны, окрашенные как эти */
                    for (int c = 0; c < 3; c++) Kv[j * 3 + c] = se[c] > 1e-6 * sa ? (float)(sp[c] / se[c]) : 1.f;
                    got = 1;
                }
            } else if (fver == 1) {                                      /* старый файл: один K на материал и сторону */
                int groups = 0;
                for (size_t q = 0; q < acc.size(); q++) if (acc[q].mat == acc[j].mat && acc[q].cls == acc[j].cls) groups++;
                if (groups == 1 || !(tsw > 0.0))                         /* годится, если окраска у них одна (или тон и так один) */
                    for (const RlTint& t : file)
                        if (t.mat == acc[j].mat && t.cls == acc[j].cls) { for (int c = 0; c < 3; c++) Kv[j * 3 + c] = t.k[c]; got = 1; break; }
            }
            if (got) { L.ntintFile++; continue; }
            double sp[3] = { 0.0, 0.0, 0.0 }, se[3] = { 0.0, 0.0, 0.0 }, sa = 0.0;
            for (size_t q = 0; q < acc.size(); q++) {
                if (acc[q].mat != acc[j].mat || acc[q].cls != acc[j].cls) continue;
                double fq[3];
                for (int c = 0; c < 3; c++) fq[c] = acc[q].sa > 0.0 ? acc[q].sf[c] / acc[q].sa : 1.0;
                const double w = q == j ? 1.0 : wOf(fj, fq);
                if (w < 1e-6) continue;
                for (int c = 0; c < 3; c++) { sp[c] += w * acc[q].sp[c]; se[c] += w * acc[q].se[c]; }
                sa += w * acc[q].sa;
            }
            for (int c = 0; c < 3; c++) Kv[j * 3 + c] = se[c] > 1e-6 * sa ? (float)(sp[c] / se[c]) : 1.f;
            L.ntintHere++;
        }
        L.ntint = (int)acc.size();
        if (L.src != 1 && !fromFile && !acc.empty()) {
            /* свет студии или мода, а эталона auto-light нет: тон считается от этого света, но общая яркость остаётся его (иначе
             * правки ламп игрока гасились бы целиком) - K × s, где s возвращает среднюю яркость комнаты */
            double se = 0.0, sk = 0.0;
            for (size_t j = 0; j < acc.size(); j++) {
                const double le = 0.299 * acc[j].se[0] + 0.587 * acc[j].se[1] + 0.114 * acc[j].se[2];
                const double lk = 0.299 * acc[j].se[0] * Kv[j * 3] + 0.587 * acc[j].se[1] * Kv[j * 3 + 1] + 0.114 * acc[j].se[2] * Kv[j * 3 + 2];
                se += le; sk += lk;
            }
            const float s = sk > 1e-9 ? (float)(se / sk) : 1.f;
            for (float& k : Kv) k *= s;
            L.tintNorm = s;
        }
        /* studio: RoomBake\tint is the auto-light bake's (the game writes it) - only read here */
        /* 12.11.2026 (S38h, игрок: «ножки у сидений, и вход в вентиляцию они из таких металлических, превратились просто в серый
         * монотонный цвет. Как будто без текстур стали»; «Без нового освещения окружение реально выглядит лучше... глубина испорчена,
         * светотень испорчена»): K группы - одна средняя яркость нарисованного на всю группу, а блики и тени, нарисованные в вершинах
         * (металл, рёбра, глубина), пропадали. Нарисованная светотень p (lights.json "look" "painted", 0..1): тексель × (нарисованное
         * в нём / среднее нарисованное группы)^p - поверх света ламп; 0 - как было */
        const float pp = Pl.empty() ? 0.f : std::min(1.f, std::max(0.f, L.painted));
        std::vector<double> gmv(acc.size(), 0.0);                        /* среднее нарисованное группы */
        for (size_t j = 0; j < acc.size(); j++)
            gmv[j] = acc[j].sa > 0.0 ? (0.299 * acc[j].sp[0] + 0.587 * acc[j].sp[1] + 0.114 * acc[j].sp[2]) / acc[j].sa : 0.0;
        std::vector<float> TV;                                           /* 12.11.2026 (S38j): тон плоских соседей по вершинам */
        const float fdeg = rl_flat_env() > 0.f ? std::max(rl_flat_env(), L.smooth) : 0.f;
        L.ntonev = fdeg > 0.f && !Tf.empty() ? rl_tone_verts(L, B, P, pkey, Kv, gmv, Tf, fdeg, TV) : 0;
        if (rl_flat_env() > 0.f) Tt.assign(Et.size(), 1.f);
        for (size_t i = 0; i < P.size(); i++) {
            if (pkey[i] < 0) continue;
            const float* k3 = &Kv[(size_t)pkey[i] * 3u];
            const LmPt& p = P[i];
            const double gm = gmv[(size_t)pkey[i]];
            const float* tv = (!TV.empty() && TV[i * 16u + 3u] >= 0.f) ? &TV[i * 16u] : nullptr;
            const float* v = &L.v12[(size_t)(p.id - 1) * 12];
            const int nv = (L.meta[(size_t)(p.id - 1)] & 4u) ? 4 : 3;
            const float tu = p.cols > 1 ? p.w / (float)(p.cols - 1) : 0.f, tw = p.rows > 1 ? p.h / (float)(p.rows - 1) : 0.f;
            for (int jy = 0; jy < p.rows; jy++)
                for (int ix = 0; ix < p.cols; ix++) {
                    const size_t t = (size_t)(p.y0 + jy) * (size_t)W + (size_t)(p.x0 + ix), o = t * 3u;
                    float k[3] = { k3[0], k3[1], k3[2] };
                    double gt = gm;
                    if (tv) {                                            /* тон в текселе - по долям вершин (как нарисованное, Pl) */
                        float s[3], q[3], bw[4];
                        for (int c = 0; c < 3; c++) s[c] = p.o[c] + p.U[c] * ((float)ix * tu) + p.V[c] * ((float)jy * tw);
                        lm_closest_poly(s, v, nv, q);
                        rl_bary(v, nv, q, bw);
                        for (int c = 0; c < 3; c++) k[c] = tv[c] * bw[0] + tv[4 + c] * bw[1] + tv[8 + c] * bw[2] + tv[12 + c] * bw[3];
                        gt = (double)(tv[3] * bw[0] + tv[7] * bw[1] + tv[11] * bw[2] + tv[15] * bw[3]);
                    }
                    float d = 1.f;
                    if (pp > 0.f && gt > 1e-4 && Pl[t] >= 0.f) {
                        d = (float)((double)Pl[t] / gt);
                        d = d < 0.0625f ? 0.0625f : (d > 8.f ? 8.f : d);   /* у почти чёрной вершины или почти пустого среднего - до 16 раз */
                        d = powf(d, pp);
                    }
                    for (int c = 0; c < 3; c++) Et[o + c] *= k[c] * d;
                    if (!Bk.empty()) for (int c = 0; c < 3; c++) Bk[o + c] *= k[c] * d;
                    if (!Tt.empty()) for (int c = 0; c < 3; c++) Tt[o + c] = k[c];
                }
        }
    }
    if (!Bk.empty()) {
        /* 12.11.2026 (S38h, игрок: «И тени у света можешь дать мне опцию, чтобы их усиливать, эти тени? ...ползунком... насколько тень
         * сильна. Потому что сейчас, видишь, они супер бледные тени в сравнении с тем, как выглядят предмет внизу»): в тени лампы
         * остаются ambient и отражённый свет. Сила теней s (lights.json "look" "shadow", 0..10): s > 1 - тексель × (свет / (свет +
         * заслонённый))^(s - 1): освещённое как было, тень темнее тем больше, чем больше света лампы она заслоняет; s < 1 -
         * заслонённого возвращается (1 - s), 0 - теней нет */
        const float s = std::min(10.f, std::max(0.f, L.shadow));
        for (const LmPt& p : P)
            for (int jy = 0; jy < p.rows; jy++)
                for (int ix = 0; ix < p.cols; ix++) {
                    const size_t o = ((size_t)(p.y0 + jy) * (size_t)W + (size_t)(p.x0 + ix)) * 3u;
                    float* e = &Et[o];
                    const float* b = &Bk[o];
                    if (s < 1.f) { for (int c = 0; c < 3; c++) e[c] += (1.f - s) * b[c]; continue; }
                    const float le = 0.299f * e[0] + 0.587f * e[1] + 0.114f * e[2], lb = 0.299f * b[0] + 0.587f * b[1] + 0.114f * b[2];
                    if (!(lb > 1e-6f) || !(le >= 0.f)) continue;
                    const float f = powf(le / (le + lb), s - 1.f);
                    for (int c = 0; c < 3; c++) e[c] *= f;
                }
    }
    {   /* 12.11.2026 (S38h): свет через общие рёбра соседей - гладко; (S38j) у плоских соседей (rl_flat_env) - всегда */
        const float sdeg = std::max(L.smooth, rl_flat_env());
        if (sdeg > 0.f) L.nstitch = rl_stitch(L, B, P, Et, Pl, Tt, Tf, sdeg);
    }
    for (const LmPt& p : P)                                              /* только тексели полигонов (щели между ними - как были) */
        for (int jy = 0; jy < p.rows; jy++)
            for (int ix = 0; ix < p.cols; ix++) {
                const size_t o = (size_t)(p.y0 + jy) * (size_t)W + (size_t)(p.x0 + ix);
                L.E[o * 4] = lm_half(Et[o * 3]); L.E[o * 4 + 1] = lm_half(Et[o * 3 + 1]); L.E[o * 4 + 2] = lm_half(Et[o * 3 + 2]); L.E[o * 4 + 3] = 0x3C00u;
            }
    QueryPerformanceCounter(&q1);
    L.msBounce = (double)(q1.QuadPart - q0.QuadPart) * 1000.0 / (double)qf.QuadPart;
    return L.cancel->load() ? 0 : 1;
}
/* 12.11.2026 (S38h): доли вершин полигона (3 или 4) в точке q на нём - у четырёхугольника в его треугольнике 0 1 2 или 1 3 2, где q
 * глубже (у точки за краем - доли ближайшей точки края) */
static void rl_bary(const float* v, int nv, const float* q, float* w) {
    auto tri = [&](int ia, int ib, int ic, float* o) -> float {
        const float* A = v + ia * 3;
        const float e0[3] = { v[ib * 3] - A[0], v[ib * 3 + 1] - A[1], v[ib * 3 + 2] - A[2] };
        const float e1[3] = { v[ic * 3] - A[0], v[ic * 3 + 1] - A[1], v[ic * 3 + 2] - A[2] };
        const float r[3] = { q[0] - A[0], q[1] - A[1], q[2] - A[2] };
        const float d00 = e0[0] * e0[0] + e0[1] * e0[1] + e0[2] * e0[2], d01 = e0[0] * e1[0] + e0[1] * e1[1] + e0[2] * e1[2];
        const float d11 = e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2];
        const float d20 = r[0] * e0[0] + r[1] * e0[1] + r[2] * e0[2], d21 = r[0] * e1[0] + r[1] * e1[1] + r[2] * e1[2];
        const float den = d00 * d11 - d01 * d01;
        if (!(fabsf(den) > 1e-12f)) { o[0] = 1.f; o[1] = 0.f; o[2] = 0.f; return -1e30f; }
        const float y = (d11 * d20 - d01 * d21) / den, z = (d00 * d21 - d01 * d20) / den;
        o[0] = 1.f - y - z; o[1] = y; o[2] = z;
        return std::min(o[0], std::min(o[1], o[2]));
    };
    float a[3], b[3];
    const float ma = tri(0, 1, 2, a), mb = nv == 4 ? tri(1, 3, 2, b) : -1e30f;
    w[0] = w[1] = w[2] = w[3] = 0.f;
    if (nv == 4 && mb > ma) { w[1] = b[0]; w[3] = b[1]; w[2] = b[2]; }
    else { w[0] = a[0]; w[1] = a[1]; w[2] = a[2]; }
    float s = 0.f;
    for (int i = 0; i < 4; i++) { if (!(w[i] > 0.f)) w[i] = 0.f; s += w[i]; }
    if (s > 1e-6f) for (int i = 0; i < 4; i++) w[i] /= s;
    else { w[0] = 1.f; w[1] = w[2] = w[3] = 0.f; }
}
/* 12.11.2026 (S38h, игрок: «края полигонов, они не сглаживаются светом, а наоборот становятся более выделенными... Можно как-то между
 * полигонами все-таки сглаживать свет? Это комната ST10E»): у полигона карты один плоский n - соседние грани под небольшим углом
 * (земля, камни, трубы) получали свет ступенями по рёбрам. Нормаль вершины - среднее (с весом угла при вершине) нормалей полигонов
 * карты с той же вершиной (место с точностью до 1 ед.), что сходятся с этим под углом не больше L.smooth; в текселе - по долям вершин
 * (rl_bary). Двусторонние - плоские. VN - 4 нормали на полигон P */
static void rl_smooth_normals(const LmMap& L, const std::vector<LmPt>& P, std::vector<float>& VN) {
    VN.assign(P.size() * 12u, 0.f);
    struct Vk { long long x, y, z; int pi, vi; float a; };
    std::vector<Vk> K;
    K.reserve(P.size() * 4u);
    const int ring4[4] = { 0, 1, 3, 2 }, ring3[3] = { 0, 1, 2 };
    for (size_t i = 0; i < P.size(); i++) {
        const LmPt& p = P[i];
        for (int j = 0; j < 4; j++) for (int c = 0; c < 3; c++) VN[i * 12u + (size_t)j * 3u + (size_t)c] = p.n[c];
        if (p.two) continue;
        const float* v = &L.v12[(size_t)(p.id - 1) * 12];
        const int nv = (L.meta[(size_t)(p.id - 1)] & 4u) ? 4 : 3;
        const int* rg = nv == 4 ? ring4 : ring3;
        for (int e = 0; e < nv; e++) {
            const int j = rg[e], jp = rg[(e + nv - 1) % nv], jn = rg[(e + 1) % nv];
            float da[3], db[3];
            for (int c = 0; c < 3; c++) { da[c] = v[jp * 3 + c] - v[j * 3 + c]; db[c] = v[jn * 3 + c] - v[j * 3 + c]; }
            const float la = sqrtf(da[0] * da[0] + da[1] * da[1] + da[2] * da[2]), lb = sqrtf(db[0] * db[0] + db[1] * db[1] + db[2] * db[2]);
            float ang = 0.f;
            if (la > 1e-3f && lb > 1e-3f) {
                float d = (da[0] * db[0] + da[1] * db[1] + da[2] * db[2]) / (la * lb);
                d = d < -1.f ? -1.f : (d > 1.f ? 1.f : d);
                ang = acosf(d);
            }
            Vk k;
            k.x = (long long)floorf(v[j * 3] + 0.5f); k.y = (long long)floorf(v[j * 3 + 1] + 0.5f); k.z = (long long)floorf(v[j * 3 + 2] + 0.5f);
            k.pi = (int)i; k.vi = j; k.a = ang > 1e-4f ? ang : 1e-4f;
            K.push_back(k);
        }
    }
    std::sort(K.begin(), K.end(), [](const Vk& a, const Vk& b) { return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z < b.z; });
    const float cth = cosf(std::min(90.f, std::max(0.f, L.smooth)) * 0.017453293f);
    for (size_t s = 0; s < K.size();) {
        size_t e = s + 1;
        while (e < K.size() && K[e].x == K[s].x && K[e].y == K[s].y && K[e].z == K[s].z) e++;
        if (e - s > 1)
            for (size_t m = s; m < e; m++) {
                const float* nm = P[(size_t)K[m].pi].n;
                float sum[3] = { 0.f, 0.f, 0.f };
                for (size_t r = s; r < e; r++) {
                    const float* nr = P[(size_t)K[r].pi].n;
                    if (K[r].pi != K[m].pi && nm[0] * nr[0] + nm[1] * nr[1] + nm[2] * nr[2] < cth) continue;
                    for (int c = 0; c < 3; c++) sum[c] += nr[c] * K[r].a;
                }
                const float l = sqrtf(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
                if (l > 1e-6f) for (int c = 0; c < 3; c++) VN[(size_t)K[m].pi * 12u + (size_t)K[m].vi * 3u + (size_t)c] = sum[c] / l;
            }
        s = e;
    }
}
/* запекание: заслоняющие, полигоны под карту, их место в карте, свет и маска каждого текселя (несколько потоков) */
static int lm_bake(LmMap& L) {
    const int tot = L.tot;
    if (tot <= 0 || (int)L.meta.size() < tot || L.v12.size() < (size_t)tot * 12u) return 0;
    LmBvh B;
    B.t.reserve((size_t)tot * 2);
    for (int k = 0; k < tot; k++) {
        const unsigned m = L.meta[(size_t)k];
        if (!(m & 1u) || (m & (2u | 8u | 16u | 64u))) continue;         /* рисовалось, стоит, непрозрачное, без дыр, не спрятано */
        const float* v = &L.v12[(size_t)k * 12];
        const int nv = (m & 4u) ? 4 : 3;
        for (int h = 0; h < (nv == 4 ? 2 : 1); h++) {
            const int i0 = h ? 1 : 0, i1 = h ? 3 : 1, i2 = 2;
            LmTri T;
            for (int q = 0; q < 3; q++) { T.a[q] = v[i0 * 3 + q]; T.e1[q] = v[i1 * 3 + q] - T.a[q]; T.e2[q] = v[i2 * 3 + q] - T.a[q]; }
            const float cx = T.e1[1] * T.e2[2] - T.e1[2] * T.e2[1], cy = T.e1[2] * T.e2[0] - T.e1[0] * T.e2[2], cz = T.e1[0] * T.e2[1] - T.e1[1] * T.e2[0];
            if (cx * cx + cy * cy + cz * cz < 1e-2f) continue;
            T.id = k + 1;
            B.t.push_back(T);
        }
    }
    L.nocc = (int)B.t.size();
    lm_bvh_build(B);
    if (L.cancel->load()) return 0;
    using Pt = LmPt;                                                     /* 10.11 вечер: тот же полигон карты - и для отскока (rl_finish) */
    std::vector<Pt> P;
    P.reserve((size_t)tot);
    const unsigned pex = L.relight ? (2u | 8u | 64u) : (2u | 8u | 32u | 64u);   /* relight: и двусторонние - свет с обеих сторон */
    for (int k = 0; k < tot; k++) {
        const unsigned m = L.meta[(size_t)k];
        if (!(m & 1u) || (m & pex)) continue;                            /* рисовалось, стоит, непрозрачное, одностороннее, не спрятано */
        const float* v = &L.v12[(size_t)k * 12];
        const int nv = (m & 4u) ? 4 : 3;
        float n[3] = { 0.f, 0.f, 0.f };
        for (int h = 0; h < (nv == 4 ? 2 : 1); h++) {
            const int i0 = h ? 1 : 0, i1 = h ? 3 : 1, i2 = 2;
            const float e1[3] = { v[i1 * 3] - v[i0 * 3], v[i1 * 3 + 1] - v[i0 * 3 + 1], v[i1 * 3 + 2] - v[i0 * 3 + 2] };
            const float e2[3] = { v[i2 * 3] - v[i0 * 3], v[i2 * 3 + 1] - v[i0 * 3 + 1], v[i2 * 3 + 2] - v[i0 * 3 + 2] };
            n[0] += e1[1] * e2[2] - e1[2] * e2[1]; n[1] += e1[2] * e2[0] - e1[0] * e2[2]; n[2] += e1[0] * e2[1] - e1[1] * e2[0];
        }
        const float nl = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (nl < 1e-2f) continue;
        Pt p{};
        p.id = k + 1;
        p.two = (L.relight && (m & 32u)) ? 1 : 0;
        for (int q = 0; q < 3; q++) p.n[q] = -L.sg * n[q] / nl;            /* лицо - как отсечение изнанки в обходе (gl_room_out) */
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        for (int i = 0; i < nv; i++) for (int q = 0; q < 3; q++) { lo[q] = std::min(lo[q], v[i * 3 + q]); hi[q] = std::max(hi[q], v[i * 3 + q]); }
        int reach = L.relight;                                           /* relight: в карте весь полигон комнаты (свет - весь его) */
        for (int b = 0; b < L.nb && !reach; b++) {
            float d2 = 0.f;
            for (int q = 0; q < 3; q++) { const float c = L.fx[b].c[q], o = c < lo[q] ? lo[q] - c : c > hi[q] ? c - hi[q] : 0.f; d2 += o * o; }
            if (d2 < L.fx[b].R * L.fx[b].R) reach = 1;
        }
        if (!reach) continue;                                            /* свет ни одной лампы не достаёт - без карты, как было */
        const int ring4[4] = { 0, 1, 3, 2 }, ring3[3] = { 0, 1, 2 };
        const int* rg = nv == 4 ? ring4 : ring3;
        float el = -1.f;
        for (int e = 0; e < nv; e++) {                                   /* U - вдоль самого длинного ребра, в плоскости */
            const int a = rg[e], b2 = rg[(e + 1) % nv];
            float d[3] = { v[b2 * 3] - v[a * 3], v[b2 * 3 + 1] - v[a * 3 + 1], v[b2 * 3 + 2] - v[a * 3 + 2] };
            const float dn = d[0] * p.n[0] + d[1] * p.n[1] + d[2] * p.n[2];
            for (int q = 0; q < 3; q++) d[q] -= p.n[q] * dn;
            const float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (l > el) { el = l; for (int q = 0; q < 3; q++) p.U[q] = l > 1e-6f ? d[q] / l : 0.f; }
        }
        if (el < 1e-3f) continue;
        p.V[0] = p.n[1] * p.U[2] - p.n[2] * p.U[1]; p.V[1] = p.n[2] * p.U[0] - p.n[0] * p.U[2]; p.V[2] = p.n[0] * p.U[1] - p.n[1] * p.U[0];
        float umin = 1e30f, umax = -1e30f, vmin = 1e30f, vmax = -1e30f;
        for (int i = 0; i < nv; i++) {
            const float r[3] = { v[i * 3] - v[0], v[i * 3 + 1] - v[1], v[i * 3 + 2] - v[2] };
            const float u = r[0] * p.U[0] + r[1] * p.U[1] + r[2] * p.U[2], w = r[0] * p.V[0] + r[1] * p.V[1] + r[2] * p.V[2];
            umin = std::min(umin, u); umax = std::max(umax, u); vmin = std::min(vmin, w); vmax = std::max(vmax, w);
        }
        for (int q = 0; q < 3; q++) p.o[q] = v[q] + p.U[q] * umin + p.V[q] * vmin;
        p.w = umax - umin; p.h = vmax - vmin;
        P.push_back(p);
    }
    float tau = L.tau;
    long long total = 0;
    for (int at = 0; at < 16; at++) {                                    /* больше LM_TEX_MAX текселей - шаг крупнее */
        total = 0;
        for (Pt& p : P) {
            p.cols = std::max(2, std::min((int)LM_PATCH_MAX, (int)ceilf(p.w / tau) + 1));
            p.rows = std::max(2, std::min((int)LM_PATCH_MAX, (int)ceilf(p.h / tau) + 1));
            total += (long long)p.cols * p.rows;
        }
        if (total <= LM_TEX_MAX) break;
        tau *= 1.25f;
    }
    if (total > LM_TEX_MAX || P.empty()) return 0;
    L.tau = tau; L.npatch = (int)P.size(); L.ntex = total;
    const int W = total <= 1024LL * 900 ? 1024 : 2048;                 /* полки: выше - раньше */
    std::vector<int> ord(P.size());
    for (size_t i = 0; i < ord.size(); i++) ord[i] = (int)i;
    std::sort(ord.begin(), ord.end(), [&](int a, int b) { return P[(size_t)a].rows != P[(size_t)b].rows ? P[(size_t)a].rows > P[(size_t)b].rows
                                                                                                    : P[(size_t)a].cols > P[(size_t)b].cols; });
    int x = 0, y = 0, shh = 0;
    for (int i : ord) {
        Pt& p = P[(size_t)i];
        if (x + p.cols > W) { y += shh; x = 0; shh = 0; }
        p.x0 = x; p.y0 = y; x += p.cols;
        if (p.rows > shh) shh = p.rows;
    }
    const int H = std::max(1, y + shh);
    if (H > 4096) return 0;
    L.W = W; L.H = H;
    L.E.assign((size_t)W * (size_t)H * 4u, 0);
    L.M.assign((size_t)W * (size_t)H * 2u, 0u);
    L.TH = (tot + 1 + 255) / 256;
    L.T.assign((size_t)LM_TW * (size_t)L.TH * 4u, 0.f);
    for (const Pt& p : P) {                                              /* таблица: где полигон в карте */
        const float su = p.w > 1e-3f ? (float)(p.cols - 1) / p.w : 0.f, sv = p.h > 1e-3f ? (float)(p.rows - 1) / p.h : 0.f;
        float* t = &L.T[((size_t)(p.id / 256) * LM_TW + (size_t)(p.id % 256) * 4u) * 4u];
        for (int q = 0; q < 3; q++) { t[q] = p.o[q]; t[4 + q] = p.U[q] * su; t[8 + q] = p.V[q] * sv; t[12 + q] = p.n[q]; }
        t[3] = (float)(p.cols - 1); t[7] = (float)p.x0 + 0.5f; t[11] = (float)p.y0 + 0.5f; t[15] = (float)(p.rows - 1);
        if (p.two) t[15] = -t[15];                                       /* 10.11 (relight): двусторонний - шейдер берёт обе стороны */
    }
    std::vector<float> Ed;                                               /* 10.11 вечер (relight): прямой свет float - для отскока и тона */
    const int fin = L.relight && (L.bounce > 0.f || L.tint || L.shadow != 1.f || L.smooth > 0.f);
    if (fin) Ed.assign((size_t)W * (size_t)H * 3u, 0.f);
    /* 12.11.2026 (S38h, lights.json "look"): Bk - заслонённый свет ламп (сила теней), Pl - яркость нарисованного в текселе
     * (нарисованная светотень, нужен тон), VN - нормали вершин полигонов карты (сглаживание стыков) */
    std::vector<float> Bk, Pl, VN;
    if (fin && L.shadow != 1.f) Bk.assign((size_t)W * (size_t)H * 3u, 0.f);
    if (fin && L.painted > 0.f && L.tint && L.col.size() >= (size_t)tot * 12u) Pl.assign((size_t)W * (size_t)H, -1.f);
    if (L.relight && L.smooth > 0.f) rl_smooth_normals(L, P, VN);
    std::atomic<int> next{ 0 };
    std::atomic<long long> rays{ 0 }, nanN{ 0 };                        /* 10.11 ночь: точек прямого света - не чисел (в журнал) */
    std::atomic<int> nanP{ 0 };
    auto work = [&]() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        long long nr = 0, nn = 0;
        int np = 0;
        for (;;) {
            if (L.cancel->load()) break;
            const int i = next.fetch_add(1);
            if (i >= (int)P.size()) break;
            const Pt& p = P[(size_t)i];
            const float* v = &L.v12[(size_t)(p.id - 1) * 12];
            const int nv = (L.meta[(size_t)(p.id - 1)] & 4u) ? 4 : 3;
            const float tu = p.cols > 1 ? p.w / (float)(p.cols - 1) : 0.f, tv = p.rows > 1 ? p.h / (float)(p.rows - 1) : 0.f;
            for (int jy = 0; jy < p.rows; jy++)
                for (int ix = 0; ix < p.cols; ix++) {
                    float s[3], q[3], ro[3];
                    for (int c = 0; c < 3; c++) s[c] = p.o[c] + p.U[c] * ((float)ix * tu) + p.V[c] * ((float)jy * tv);
                    lm_closest_poly(s, v, nv, q);                        /* тексель за краем полигона - его ближайшая точка */
                    for (int c = 0; c < 3; c++) ro[c] = q[c] + p.n[c] * 4.f;
                    float E[3] = { 0.f, 0.f, 0.f }, bk[3] = { 0.f, 0.f, 0.f }, bw[4] = { 1.f, 0.f, 0.f, 0.f }, sn[3];
                    uint32_t mk[2] = { 0u, 0u };
                    const float* nsh = nullptr;                          /* 12.11.2026 (S38h): нормаль вершин в текселе */
                    if ((!VN.empty() && !p.two) || !Pl.empty()) rl_bary(v, nv, q, bw);
                    if (!VN.empty() && !p.two) {
                        const float* vn = &VN[(size_t)i * 12u];
                        for (int c = 0; c < 3; c++) sn[c] = vn[c] * bw[0] + vn[3 + c] * bw[1] + vn[6 + c] * bw[2] + vn[9 + c] * bw[3];
                        const float ln = sqrtf(sn[0] * sn[0] + sn[1] * sn[1] + sn[2] * sn[2]);
                        if (ln > 1e-6f) { for (int c = 0; c < 3; c++) sn[c] /= ln; nsh = sn; }
                    }
                    if (L.relight) rl_texel(L, B, p.n, p.two, p.id, q, E, mk, nr, Bk.empty() ? nullptr : bk, nsh);
                    else
                    for (int b = 0; b < L.nb; b++) {
                        const LmFix& F = L.fx[b];
                        const float tc[3] = { F.c[0] - q[0], F.c[1] - q[1], F.c[2] - q[2] };
                        const float d2 = tc[0] * tc[0] + tc[1] * tc[1] + tc[2] * tc[2];
                        if (d2 >= F.R * F.R) continue;
                        const float d = sqrtf(d2);
                        float fa = 1.f - d / F.R;
                        fa *= fa;
                        const float ndl = d > 1e-3f ? (p.n[0] * tc[0] + p.n[1] * tc[1] + p.n[2] * tc[2]) / d : 1.f;
                        float lam = (ndl + 0.25f) / 1.25f;                /* обтекание 0.25 - как у живого света статики */
                        lam = lam < 0.f ? 0.f : (lam > 1.f ? 1.f : lam);
                        const float w = fa * lam;
                        if (w <= 0.f) continue;
                        const float vis = (w * gl_max3(F.N) >= 0.002f) ? lm_vis(B, F, ro, p.id, nr) : 1.f;   /* меньше полутона - без лучей */
                        for (int c = 0; c < 3; c++) E[c] += F.N[c] * w * vis;
                        if (vis >= 0.5f) mk[b >> 5] |= 1u << (b & 31);
                    }
                    const size_t o = (size_t)(p.y0 + jy) * (size_t)W + (size_t)(p.x0 + ix);
                    if (!(E[0] == E[0] && E[1] == E[1] && E[2] == E[2])) { nn++; if (!np) np = p.id; }
                    L.E[o * 4] = lm_half(E[0]); L.E[o * 4 + 1] = lm_half(E[1]); L.E[o * 4 + 2] = lm_half(E[2]); L.E[o * 4 + 3] = 0x3C00u;
                    L.M[o * 2] = mk[0]; L.M[o * 2 + 1] = mk[1];
                    if (fin) { Ed[o * 3] = E[0]; Ed[o * 3 + 1] = E[1]; Ed[o * 3 + 2] = E[2]; }
                    if (!Bk.empty()) { Bk[o * 3] = bk[0]; Bk[o * 3 + 1] = bk[1]; Bk[o * 3 + 2] = bk[2]; }
                    if (!Pl.empty()) {                                   /* нарисованное в текселе - по долям вершин */
                        const unsigned char* cl = &L.col[(size_t)(p.id - 1) * 12u];
                        float lum = 0.f;
                        for (int j = 0; j < nv; j++)
                            lum += bw[j] * (0.299f * (float)cl[j * 3] + 0.587f * (float)cl[j * 3 + 1] + 0.114f * (float)cl[j * 3 + 2]) / 128.f;
                        Pl[o] = lum;
                    }
                }
        }
        rays += nr;
        nanN += nn;
        if (np) { int z = 0; nanP.compare_exchange_strong(z, np); }
    };
    const unsigned hc = std::thread::hardware_concurrency();
    int K = (int)(hc / 2u);
    if (K < 1) K = 1;
    if (K > 8) K = 8;
    std::vector<std::thread> th;
    for (int i = 1; i < K; i++) { try { th.emplace_back(work); } catch (...) { break; } }
    L.thr = (int)th.size() + 1;
    work();
    for (auto& t : th) t.join();
    L.nray = rays.load();
    if (L.cancel->load()) return 0;
    if (nanN.load() > 0 && nanP.load() > 0) {
        const float* v = &L.v12[(size_t)(nanP.load() - 1) * 12];
        std::fprintf(stderr, "lightbake: ST%03X - %lld points of the direct light are not a number (black on the map), the first on polygon %d: %.0f %.0f %.0f | %.0f %.0f %.0f | %.0f %.0f %.0f | %.0f %.0f %.0f%c",
                     (unsigned)L.room, nanN.load(), nanP.load(), v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], 10);
    }
    if (fin && !rl_finish(L, B, P, Ed, Bk, Pl)) return 0;              /* отскок, тон материалов, сила теней, нарисованная светотень - в L.E */
    return L.cancel->load() ? 0 : 1;
}

static void rl_fix_from(LmFix& F, const float* o) {
    memset(&F, 0, sizeof F);
    unsigned k = 2166136261u;
    for (int q = 0; q < 28; q++) { unsigned b; memcpy(&b, &o[q], 4); k = (k ^ b) * 16777619u; }
    F.key = k ? k : 1u;
    for (int q = 0; q < 3; q++) { F.c[q] = o[q]; F.N[q] = o[3 + q]; }
    F.R = o[6] < 1.f ? 1.f : o[6];
    const int kind = (int)(o[7] + 0.5f);
    F.kind = kind == 2 ? 2 : 0;
    const float size = o[8] > 0.f ? o[8] : 0.f;
    float lo[3], hi[3];
    for (int q = 0; q < 3; q++) lo[q] = hi[q] = o[q];
    auto br4 = [](int s) { return ((s & 1) << 3) | ((s & 2) << 1) | ((s & 4) >> 1) | ((s & 8) >> 3); };   /* 0, 8, 4, 12, ... */
    if (kind == 2) {
        for (int q = 0; q < 3; q++) { F.sd[q] = o[13 + q]; F.su[q] = o[16 + q]; F.sv[q] = o[19 + q]; }
        F.ang[0] = o[22]; F.ang[1] = o[23]; F.soft = o[24]; F.area[0] = o[25]; F.area[1] = o[26]; F.rect = o[27] > 0.5f ? 1 : 0;
        const float hx = std::max(0.f, F.area[0]) * 0.5f, hy = F.rect ? std::max(0.f, F.area[1]) * 0.5f : hx;
        if (hx >= 1.f || hy >= 1.f) {
            for (int s = 0; s < LM_SAMP; s++) {
                const int b = br4(s);
                float x, y;
                if (F.rect) { x = (((float)(b & 3) + 0.5f) / 2.f - 1.f) * hx; y = (((float)(b >> 2) + 0.5f) / 2.f - 1.f) * hy; }
                else { const float r = sqrtf(((float)b + 0.5f) / (float)LM_SAMP), a = (float)b * 2.3999632f; x = r * cosf(a) * hx; y = r * sinf(a) * hx; }
                for (int q = 0; q < 3; q++) F.sp[s][q] = o[q] + F.su[q] * x + F.sv[q] * y;
            }
            F.ns = LM_SAMP;
            const float e = std::max(hx, hy);
            for (int q = 0; q < 3; q++) { lo[q] -= e; hi[q] += e; }
        }
    } else if (kind == 1 && o[9] > 0.5f) {
        const float hl = o[9];
        for (int s = 0; s < LM_SAMP; s++) {
            const float t = (((float)br4(s) + 0.5f) / (float)LM_SAMP) * 2.f - 1.f;
            for (int q = 0; q < 3; q++) F.sp[s][q] = o[q] + o[10 + q] * hl * t;
        }
        F.ns = LM_SAMP;
        for (int q = 0; q < 3; q++) {
            const float a = o[q] - o[10 + q] * hl, b = o[q] + o[10 + q] * hl;
            lo[q] = std::min(a, b) - size; hi[q] = std::max(a, b) + size;
        }
    } else if (size >= 1.f) {
        const float r = size * 0.75f;
        for (int s = 0; s < LM_SAMP; s++) {
            const int i = br4(s);
            const float z = 1.f - (2.f * (float)i + 1.f) / (float)LM_SAMP, rr = sqrtf(std::max(0.f, 1.f - z * z)), a = (float)i * 2.3999632f;
            F.sp[s][0] = o[0] + r * rr * cosf(a); F.sp[s][1] = o[1] + r * z; F.sp[s][2] = o[2] + r * rr * sinf(a);
        }
        F.ns = LM_SAMP;
        for (int q = 0; q < 3; q++) { lo[q] -= size; hi[q] += size; }
    }
    if (!F.ns) { for (int q = 0; q < 3; q++) F.sp[0][q] = o[q]; F.ns = 1; }
    for (int q = 0; q < 3; q++) { F.b[q] = lo[q]; F.b[3 + q] = hi[q]; }
}
#endif
