// 細かい地形づくり（planet/refine.py）
#include <chrono>
#include <format>

#include "gold.h"
#include "npz.h"
#define Say WorldSay                  // gold.h にも Say があるので、world/say.h のほうの名前を変えて読む
#include "refine.h"
#undef Say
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

// ---- Python の答えとの比較（tools/golden_b.py refine） ----
// 流れの向きの小さな違いが、くり返しの間に広がるので、マスごとには一致しない。陸の割合、標高と堆積物の分布で比べる
static Test gold_("refine.gold", [](Check& c) {
    for (auto& file : files("refine_")) {
        Store g = load_npz(file);
        const int f = (int)g["f"].at(0);
        HERE = {};
        Store d;
        for (auto& [name, v] : g)
            if (name.starts_with("tect_")) d[name.substr(5)] = v;
        std::string heads;
        int64_t k = 0;
        double gap = 0;
        get_mesh(f), get_mesh(512);
        auto t = std::chrono::steady_clock::now();
        auto sec = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); };
        Store r = run_terrain(d, (uint32_t)g["seed"].at(0), f, g["land"].at(0), [&](const std::string& s) { printf("    [%5.1f秒] %s\n", sec(), s.c_str()); },
                              [&](Refiner& r, const std::string& head, double cool, double sea) {
            heads += (k ? "\n" : "") + head;
            c.number("寒さ", cool, g["frames"].at(k * 3), 1e-9), c.number("海面", sea, g["frames"].at(k * 3 + 1), 1e-9);
            gap = std::max(gap, std::abs(r.land_at(sea) - g["frames"].at(k * 3 + 2)));
            k++;
        });
        printf("    格子 %d: %.1f 秒（Python %.1f）。途中の陸の割合の違いは最大 %.2e\n", f, sec(), g["seconds"].at(0), gap);
        auto& want = g["heads"].bytes;
        c.number("見出し", heads == std::string(want.begin(), want.end()), 1), c.number("陸の割合", gap < 1e-3, 1);
        c.number("drop", r["drop"].at(0), g["drop"].at(0)), c.number("water_km3", r["water_km3"].at(0), g["water_km3"].at(0), 1e-3);
        const Mesh& m = get_mesh(f);
        for (const char* name : {"z", "sed", "hard", "up"}) {
            auto x = as_list<float>(r[name]), y = as_list<float>(g[name]);
            double a = 0, b = 0, e = 0, e2 = 0, all = 0, worst = 0;
            for (int64_t i = 0; i < m.n; i++) {
                const double w = m.area[i], v = std::abs((double)x[i] - y[i]);
                all += w, a += x[i] * w, b += y[i] * w, e += v * w, e2 += v * v * w, worst = std::max(worst, v);
            }
            printf("      %-4s 平均 %.7g（Python %.7g）、違いの平均 %.3g、二乗平均 %.3g、最大 %.3g\n        分布", name, a / all, b / all, e / all, std::sqrt(e2 / all), worst);
            std::sort(x.begin(), x.end()), std::sort(y.begin(), y.end());
            const double wide = y.back() - y.front();
            for (double q : {0.01, 0.1, 0.3, 0.5, 0.7, 0.8, 0.9, 0.99, 0.999}) {
                const float u = x[(size_t)(q * m.n)], v = y[(size_t)(q * m.n)];
                printf(" %.5g/%.5g", u, v);
                c.number(std::string(name) + " の分布", std::abs(u - v) / wide < 1e-3, 1);
            }
            printf("\n");
        }
    }
});
