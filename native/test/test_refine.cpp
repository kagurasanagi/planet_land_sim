// 細かい地形づくり（planet/refine.py）
#include "gold.h"
#include "npz.h"
#include "refine.h"
#include "setting.h"
#include "terrain.h"

static std::vector<float> get(const Gpu::Buf& b) { return gpu().list<float>(b); }

static Test small("refine", [](Check& c) {                              // 格子64の作りものの大地で、1回ずつの働きを確かめる
    const Mesh& m = get_mesh(64);
    auto z = terrain(m, 5);
    std::vector<int32_t> kind(m.n);
    std::vector<float> f3(m.n * 3), one(m.n, 1.0f), age(m.n, 60.0f);
    for (int64_t i = 0; i < m.n; i++) {
        kind[i] = z[i] > 0, z[i] = kind[i] ? z[i] - 150 : z[i] * 3 - 1500;
        f3[i * 3] = (float)-m.pos[i * 3 + 1], f3[i * 3 + 1] = (float)m.pos[i * 3];
    }
    Store d{{"f", make_scalar<int64_t>(64)}, {"sea", make_scalar(25.0)}, {"c_kind", make_array(kind)}, {"c_z", make_array(z)}, {"c_hard", make_array(one)}, {"c_sed", make_array(one)},
            {"c_orog", make_array(one)}, {"orogt", make_array(age)}, {"c_age", make_array(age)}, {"fdir", make_array(f3, {m.n, 3})}};
    Refiner r(d, 7, 0.36, {});
    const double before = r.land_frac();
    r.grow(256);
    const Mesh& g = get_mesh(256);
    auto sed0 = get(r.sed), z0 = get(r.z);
    const double grown = r.land_frac();
    r.set_sea();
    c.number("海面を下げる前は、陸が足りない", before < 0.36 && grown < 0.36, 1), c.number("陸の割合", r.land_frac(), 0.36, 5e-3);
    auto z1 = get(r.z), sed1 = get(r.sed);
    std::vector<float> lift(g.n);
    for (int64_t i = 0; i < g.n; i++) lift[i] = (z1[i] - z0[i]) - (sed1[i] - sed0[i]);      // 穴を埋めた分は、堆積物の厚さにも入る
    for (float v : lift) c.number("海面を下げた分", v, lift[0], 1e-2);
    r.climate(64, 0);
    auto rain = get(r.p), t = get(r.t);
    for (int64_t i = 0; i < g.n; i++) c.seen++, c.bad += !(rain[i] >= 0.0099f && t[i] > -80 && t[i] < 60);
    r.evolve(2e5, 3, 5, -60, 20);
    auto z2 = get(r.z), sed2 = get(r.sed);
    double moved = 0;
    for (int64_t i = 0; i < g.n; i++) c.seen++, c.bad += !(std::isfinite(z2[i]) && sed2[i] >= 0), moved = std::max(moved, std::abs((double)z2[i] - z1[i]));
    c.number("地形が変わる", moved > 1 && moved < 3000, 1);
});
