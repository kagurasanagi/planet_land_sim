// 侵食と堆積（planet/surface.py）。土砂の量の保存と、格子の細かさによらないこと
#include <chrono>

#include "gold.h"
#include "npz.h"
#include "surface.h"
#include "terrain.h"

static std::vector<float> get(const Gpu::Buf& b) { return gpu().list<float>(b); }
static std::vector<double> from_pole(const Mesh& m) {                   // 北極からの距離 km
    std::vector<double> d(m.n);
    for (int64_t c = 0; c < m.n; c++) d[c] = std::acos(clip(m.pos[c * 3 + 2], -1, 1)) * R_KM;
    return d;
}
static Surface::In flat(const Mesh& m, const std::vector<float>& z, double dt, float rain, float temp) {
    auto full = [&](float v) { return gpu().array(std::vector<float>(m.n, v)); };
    return {.z = gpu().array(z), .sea = 0, .dt = dt, .precip = full(rain), .tmean = full(temp), .tz = gpu().array(z), .wind = m.zeros<F3>(), .hard = full(1), .sed = full(0)};
}
constexpr double OOZE = 2.0e-6;                                         // 深海にゆっくり積もる軟泥 m/年

static Test budget("surface.budget", [](Check& c) {                     // 溶けて消える分と石灰岩を除けば、陸で減った土砂はすべて海か低地に積もる
    const Mesh& m = get_mesh(64);
    auto z = terrain(m, 5);
    for (float& v : z) v = v > 0 ? v : v * 4 - 50;
    for (float temp : {20.0f, -12.0f}) {                                // 暖かい世界と、氷河のある世界
        SurfaceParams p;
        p.chem = p.carbonate = 0;
        Surface s(m, p);
        auto in = flat(m, z, 2e5, temp > 0 ? 0.1f : 0.8f, temp);
        in.tz = m.zeros();
        std::vector<F3> wind(m.n);
        for (int64_t i = 0; i < m.n; i++) wind[i] = {(float)(-6 * m.pos[i * 3 + 1]), (float)(6 * m.pos[i * 3]), 0};
        in.wind = gpu().array(wind);
        auto [dz_, dep_] = s.step(in);
        auto dz = get(dz_), dep = get(dep_), a = get(s.area), qi = get(s.qi);
        auto sea = gpu().list<int32_t>(s.base);
        double lost = 0, got = 0, most = 0, on_land = 0, ice = 0;
        bool finite = true;
        for (int64_t i = 0; i < m.n; i++) {
            finite &= std::isfinite(dz[i]) && std::isfinite(dep[i]);
            most = std::max(most, (double)dep[i]), ice += qi[i] > 0;
            if (sea[i]) got += (dep[i] - OOZE * 2e5 + dz[i]) * a[i]; else lost -= (double)dz[i] * a[i], on_land = std::max(on_land, std::abs((double)dep[i]));
        }
        c.number("値がある", finite && lost > 0, 1), c.number("海にたまった量", got / lost, 1, 0.03);
        c.number("厚すぎない", most < 2500 && on_land < 1e-3, 1);
        if (temp < 0) c.number("氷河がある", ice / m.n > 0.2, 1);
        auto [rate, v] = s.denudation(2e5);
        c.number("denudation", v, lost / 1000 / 2e5, 1e-9), c.number("denudation の速さ", rate > 0, 1);
    }
});

static Test closed("surface.closed", [](Check& c) {
    // 外洋から切り離された海に入った土砂は、その海を埋める。外へ出るのは、海面より上へあふれた分だけ
    const Mesh& m = get_mesh(64);
    auto d = from_pole(m);
    for (double deep : {-250.0, -5.0}) {                                // 土砂でほぼ埋まる海と、あふれる海
        std::vector<float> z(m.n);
        for (int64_t i = 0; i < m.n; i++) z[i] = (float)(d[i] < 500 ? deep : d[i] < 1800 ? 100 + d[i] - 500 : d[i] < 2200 ? 1400 - 3 * (d[i] - 1800) : -4000);
        SurfaceParams p;
        p.chem = p.carbonate = p.wind = p.wave = 0, p.min_sea_km2 = 0;
        Surface s(m, p);
        auto in = flat(m, z, 5e5, 1, 15);
        in.ice_iters = 2, in.marine_iters = 40, in.wind_iters = 2;
        auto [dz_, dep_] = s.step(in);
        auto dz = get(dz_), dep = get(dep_), a = get(s.area);
        auto rec = gpu().list<int32_t>(s.flow.rec);
        double into = 0, kept = 0, lost = 0, all = 0, top = -1e9;
        for (int64_t i = 0; i < m.n; i++) {
            const double down = -(double)dz[i] * a[i], up = (dep[i] - OOZE * 5e5 + dz[i]) * a[i];
            const bool sea = d[i] < 500;
            int32_t r = (int32_t)i;
            while (rec[r] != r) r = rec[r];                             // 川の行き着く先
            if (!sea && d[i] < 2200) lost += down, into += d[r] < 500 ? down : 0;
            if (sea) kept += up, top = std::max(top, z[i] + dep[i] - OOZE * 5e5);
            if (sea || d[i] >= 2200) all += up;
        }
        c.number("土砂が入る", into > 0, 1), c.number("海の全部にたまった量", all / lost, 1, 0.03), c.number("海面の上に山を作らない", top < 10, 1);
        if (deep < -100) c.number("閉じた海にたまった量", kept / into, 1, 0.03); else c.number("あふれる", kept < 0.7 * into, 1);
    }
});

// 一様に隆起する丸い大陸。落ち着いたあとの平均の高さと、最後の1回の陸の変化
static std::pair<double, std::vector<float>> island(int f, double depth, int steps, double valley) {
    const Mesh& m = get_mesh(f);
    auto d = from_pole(m);
    Rng r({2});
    std::vector<float> z(m.n), out;
    for (int64_t i = 0; i < m.n; i++) {
        const double rough = r.uniform(0, 200);
        z[i] = (float)(d[i] < 2200 ? 200 + rough : depth);
    }
    SurfaceParams p;
    p.k_river = 1e-6f, p.wave = p.g_dep = p.chem = p.wind = 0, p.s_crit = 1e9f, p.valley = (float)valley;
    Surface s(m, p);
    auto in = flat(m, z, 2e6, 1, 15);
    in.ice_iters = in.marine_iters = in.wind_iters = 2;
    for (int k = 0; k <= steps; k++) {
        gpu().write(in.z, z.data()), gpu().write(in.tz, z.data());
        out = get(s.step(in).first);
        for (int64_t i = 0; i < m.n; i++)
            if (d[i] < 2200) z[i] = (float)std::max(z[i] + out[i] + 3e-5 * 2e6, 1.0);
    }
    double h = 0, a = 0;
    std::vector<float> land;
    for (int64_t i = 0; i < m.n; i++)
        if (d[i] < 2200) h += (double)z[i] * m.area[i], a += m.area[i], land.push_back(out[i]);
    return {h / a, land};
}
static Test grid("surface.grid", [](Check& c) {
    // 同じ隆起と侵食の強さなら、格子を変えても陸の平均の高さは変わらない。マスより細かい谷を入れないと、粗いほど低くなる
    c.number("高さ", island(64, -4000, 45, 0.7).first / island(128, -4000, 45, 0.7).first, 1, 0.06);
    c.number("谷を入れない", island(64, -4000, 45, 0).first < 0.92 * island(128, -4000, 45, 0).first, 1);
});
static Test shore("surface.shore", [](Check& c) {                       // 陸の削れ方は、岸の先の海の深さによらない
    auto a = island(64, -4000, 0, 0.7).second, b = island(64, -100, 0, 0.7).second;
    for (size_t i = 0; i < a.size(); i++) c.number("陸の変化", std::abs(a[i] - b[i]) < 1e-2, 1);
});
static Test waves_("surface.waves", [](Check& c) {
    // 波が崩す土砂の量は、岸の長さで決まり、マスの大きさにはほとんどよらない。
    // 沖への開け方の数え方が違うので、4倍違う格子で1.5倍の差が残る（川の土砂の1%未満なので、高さには効かない）
    double lo = 1e9, hi = 0;
    for (int f : {64, 128, 256}) {
        const Mesh& m = get_mesh(f);
        SurfaceParams p;
        p.k_river = 1e-15f, p.wind = p.chem = p.diff = p.carbonate = 0;
        Surface s(m, p);
        std::vector<float> z(m.n);
        for (int64_t i = 0; i < m.n; i++) z[i] = m.lat[i] > 0.6f ? 200.0f : -3000.0f;
        auto in = flat(m, z, 1e4, 1, 15);
        in.tz = m.zeros();
        s.step(in);
        const double v = s.denudation(1e4).second;
        lo = std::min(lo, v), hi = std::max(hi, v);
    }
    c.number("崩す量", lo > 0 && hi / lo < 1.7, 1);
});

// ---- Python の答えとの比較（tools/golden_b.py surface） ----
// 丸めの違いで、となりの同じくらい低いマスへ流れの向きが変わることがある。そこから下流の流量と土砂は別の道を通るので、
// マスごとの一致ではなく、向きの一致の割合と、分布と、合計で比べる
static Test gold_("surface.gold", [](Check& c) {
    for (auto& file : files("surface_")) {
        Store g = load_npz(file);
        const Mesh& m = get_mesh((int)g["f"].at(0));
        auto in = [&](const char* k) { return gpu().array(as_list<float>(g[std::string("in_") + k])); };
        Surface s(m);
        Surface::In a{.z = in("z"), .sea = -50, .dt = 2e5, .precip = in("p"), .tmean = in("t"), .tz = in("tz"), .wind = in("u"), .hard = in("hard"), .sed = in("sed"),
                      .phi = 0.5f, .phi_sea = 1.5f, .cool = 6, .ice_iters = 40, .marine_iters = 60, .wind_iters = 20};
        s.step(a);
        double ms = 1e9;
        std::pair<Gpu::Buf, Gpu::Buf> r;
        for (int k = 0; k < 5; k++) {
            gpu().wait();
            auto t = std::chrono::steady_clock::now();
            r = s.step(a);
            gpu().wait();
            ms = std::min(ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
        }
        auto rec = gpu().list<int32_t>(s.flow.rec), base = gpu().list<int32_t>(s.base);
        double turned = 0, lost = 0;
        for (int64_t i = 0; i < m.n; i++) turned += rec[i] != g["rec"].at(i), lost += base[i] != g["base"].at(i);
        printf("    格子 %d: %.1f ミリ秒（Warp %.1f）。流れの向きが違うマス %.0f、陸と海が違うマス %.0f\n", m.f, ms, g["ms"].at(0), turned, lost);
        c.number("流れの向き", turned / m.n < 1e-4, 1), c.number("陸と海", lost, 0, 0);
        auto same = [&](const char* name, const Gpu::Buf& b, double tol) {
            auto x = get(b);
            auto y = as_list<float>(g[name]);
            double gap = 0, sum = 0, sum2 = 0, size = 0, worst = 0;
            for (int64_t i = 0; i < m.n; i++) {
                const double w = m.area[i], e = std::abs((double)x[i] - y[i]);
                gap += e * w, size += std::abs(y[i]) * w, sum += x[i] * w, sum2 += y[i] * w, worst = std::max(worst, e);
            }
            printf("      %-5s 合計 %.7g（Python %.7g）、違いの平均 ÷ 大きさの平均 %.1e、最大の違い %.2g\n", name, sum, sum2, gap / size, worst);
            c.number(std::string(name) + " の違い", gap / size < tol, 1);
        };
        same("zfill", s.flow.zfill, 1e-5), same("qi", s.qi, 1e-4), same("dz", r.first, 1e-3), same("dep", r.second, 1e-3);
    }
});
