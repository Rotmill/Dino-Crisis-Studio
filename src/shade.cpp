// 26.12.2026 (S199): shade.h - the contact shadows of a room by the game's own law (dc_aobake.h)
#include "shade.h"

#include <chrono>
#include <cstring>
#include <fstream>

#include "dc_aobake.h"
#include "workers.h"

namespace dc {

fs::path shade_file(const fs::path& lightmap) {
    if (lightmap.empty()) return fs::path();
    if (lightmap.filename() == "light.dclm") return lightmap.parent_path() / "shade.dcao";
    fs::path p = lightmap;
    return p.replace_extension(".dcao");
}

static dcao::Job job_of(const RelightJob& J) {
    dcao::Job j;
    j.room = J.room;
    j.tot = (int)J.meta.size();
    if (J.meta.empty() || J.v12.size() != J.meta.size() * 12u) {
        j.tot = 0;
        return j;
    }
    j.v12 = J.v12.data();
    j.meta = J.meta.data();
    j.sn = J.sn.size() == J.v12.size() ? J.sn.data() : nullptr;
    return j;
}

uint64_t shade_geo(const RelightJob& J) {
    const dcao::Job j = job_of(J);
    // the law's own test (dcao::bake): drawn, not see-through, not hidden, not moving, not coming or going
    for (int k = 0; k < j.tot; k++)
        if ((j.meta[k] & 1u) && !(j.meta[k] & (2u | 8u | 64u | 128u))) return dcao::geo(j);
    return 0;
}

uint64_t shade_key(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    uint8_t head[96];
    if (!f.read((char*)head, sizeof head)) return 0;
    return dcao::key(head);
}

bool shade_bake(const RelightJob& J, const std::vector<LightMapPoly>& id, Bytes& out, ShadeInfo& info, const std::atomic<int>* cancel) {
    const auto t0 = std::chrono::steady_clock::now();
    dcao::Job j = job_of(J);
    if (j.tot <= 0 || id.size() != (size_t)j.tot) return false;
    j.cancel = cancel;
    j.thread_begin = work_thread_low;
    dcao::Map M;
    if (!dcao::bake(j, M)) return false;
    dcao::smooth(j, M);
    if (cancel && cancel->load()) return false;
    std::vector<uint8_t> f;
    if (!dcao::pack(j, M, id.data(), f)) return false;
    out.assign(f.begin(), f.end());
    info.npatch = M.npatch;
    info.nconst = M.nconst;
    info.W = M.W;
    info.H = M.H;
    info.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}

}  // namespace dc
