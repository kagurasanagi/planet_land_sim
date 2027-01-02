// 氷床・植生・川・湖・湿地（planet/world.py と lakes.py）。見本は tools/golden_c.py world
#include <chrono>

#include "diff.h"
#include "npz.h"
#define Say WorldSay                  // gold.h にも Say があるので、world/say.h のほうの名前を変えて読む
#include "world.h"
#undef Say
#include "lakes.h"
#include "rng.h"
#include "setting.h"

using namespace biomes;
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static void yes(Check& c, const std::string& what, bool ok) {
    c.seen++;
    if (!ok) c.bad++, printf("    違い: %s\n", what.c_str());
}

// 緯度・年平均気温・年較差の半分・雨（mm/日）が一様な惑星で、その緯度の植生を調べる
static int biome_of(double lat, double mean, double amp, double rain) {
    const Mesh& m = get_mesh(16);
    Monthly y{16, {}, std::vector<float>(12 * m.n, (float)rain)};
    for (int k = 0; k < 12; k++)
        for (int64_t c = 0; c < m.n; c++) y.T_sl.push_back((float)(mean + amp * std::cos(2 * M_PI * (k - 6.5) / 12) * (m.lat[c] + 1e-9 < 0 ? -1 : 1)));
    Transfer tr;
    auto b = gpu().list<int32_t>(vegetation(m, tr, y, m.zeros(), m.zeros(), m.zeros(), m.zeros()).biome);
    int64_t at = 0;
    for (int64_t c = 0; c < m.n; c++)
        if (std::abs(m.lat[c] * 180 / M_PI - lat) < std::abs(m.lat[at] * 180 / M_PI - lat)) at = c;
    return b[at];
}
static Test known("world.biomes", [](Check& c) {
    yes(c, "アマゾン", biome_of(0, 26, 1, 8.0) == RAIN_FOREST), yes(c, "サハラ", biome_of(23, 23, 9, 0.05) == HOT_DESERT);
    const int europe = biome_of(50, 9, 9, 2.2), siberia = biome_of(62, -4, 19, 1.6);
    yes(c, "中央ヨーロッパ", europe == LEAF_FOREST || europe == MIXED_FOREST), yes(c, "シベリア", siberia == TAIGA || siberia == COLD_LEAF);
    yes(c, "ツンドラ", biome_of(72, -12, 15, 0.8) == TUNDRA), yes(c, "極地", biome_of(84, -25, 14, 0.3) == POLAR_DESERT);
    // 寒さ・暖かさ・乾きのどんな組み合わせでも、植生が決まる
    for (double tc = -60; tc < 30; tc += 2.5)
        for (double dt : {0, 5, 10, 20, 30, 45}) {
            const double tw = tc + dt;
            double g0 = 0, g5 = 0;
            for (int d = 0; d < 365; d++) {
                const double t = (tc + tw) / 2 + dt / 2 * std::cos(2 * M_PI * d / 365);
                g0 += std::max(t, 0.0), g5 += std::max(t - 5, 0.0);
            }
            for (int i = 0; i <= 25; i++) {
                const double al = i * 0.04;
                int best = 99, bits = 0;
                for (int k = 0; k < (int)PFT.size(); k++) {
                    auto& p = PFT[k];
                    if (!(p.tc_min <= tc && tc < p.tc_max && g0 >= p.gdd0 && g5 >= p.gdd5 && tw >= p.tw_min && p.wet_min <= al && al < p.wet_max)) continue;
                    if (p.order < best) best = (int)p.order, bits = 0;
                    if (p.order == best) bits |= 1 << k;
                }
                yes(c, "植生の決まらない気候", std::any_of(COMBO.begin(), COMBO.end(), [&](auto& x) { return x.order == best && x.bits == bits; }));
            }
        }
});

static std::vector<float> bumpy(const Mesh& m, int seed, double a, double b, double noise, double up, bool taper) {
    Rng rng({(uint64_t)seed});
    std::vector<float> z(m.n);
    for (int64_t c = 0; c < m.n; c++) z[c] = (float)(a * std::cos(m.lat[c] * 3) + b * std::sin(m.lon[c] * 4) * (taper ? std::cos(m.lat[c]) : 1) + rng.normal(0, noise) + up);
    return z;
}
static std::vector<int32_t> sea_of(const std::vector<float>& z) {
    std::vector<int32_t> r;
    for (float v : z) r.push_back(v <= 0);
    return r;
}

static Test water("world.rivers", [](Check& c) {                      // 川は水を失わない
    const Mesh& m = get_mesh(64);
    auto z = bumpy(m, 0, 900, 300, 60, 0, false);
    auto base = sea_of(z);
    std::vector<float> ro(m.n);
    double total = 0, out = 0;
    for (int64_t i = 0; i < m.n; i++) ro[i] = base[i] ? 0 : 300, total += ro[i] * (double)m.area[i] * R_KM * R_KM * 1e3 / 3.156e7;
    auto h = rivers_and_lakes(m, z, base, ro, std::vector<float>(m.n, 1), std::vector<float>(m.n, 500));       // 蒸発しない → 湖は全部あふれる
    for (int64_t i = 0; i < m.n; i++)
        if (!base[i] && base[h.rec[i]] && h.rec[i] != i) out += h.q[i];
    c.number("海へ出る水", out / total, 1, 0.01);
});

// 湧いた水 = 海へ出る水 + 川の終わる盆地の水 + あふれる湖の蒸発。大きな川が、蒸発しきれない盆地で消えない
static Test lakes("lakes", [](Check& c) {
    const Mesh& m = get_mesh(64);
    auto z = bumpy(m, 3, 700, 500, 150, 250, true);
    auto base = sea_of(z);
    std::vector<float> ro(m.n);
    std::vector<double> src(m.n), need(m.n);
    auto top = z;
    double total = 0;
    for (int64_t i = 0; i < m.n; i++) {
        const double km2 = (double)m.area[i] * R_KM * R_KM, s = std::sin(m.lat[i]);
        ro[i] = base[i] ? 0 : (float)(20 + 600 * s * s), top[i] = std::max(z[i], 0.0f);
        src[i] = ro[i] * km2 * 1e3 / 3.156e7, need[i] = (1500 * 1.15 - 500) * km2 * 1e3 / 3.156e7, total += src[i];
    }
    Flow fl(m);
    fl.route(gpu().array(top), gpu().array(base), false);
    auto b = balance(m, top, Mask(base.begin(), base.end()), gpu().list<int32_t>(fl.rec), src, need);
    yes(c, "盆地と湖がある", b.ends.size() > 20 && b.full.size() > 20);
    auto h = rivers_and_lakes(m, z, base, ro, std::vector<float>(m.n, 1500), std::vector<float>(m.n, 500));
    double out = 0;
    for (auto& e : b.ends) {
        double most = 0;
        for (int32_t i : e.cells) most += need[i];
        c.number("川の道すじで集めた水", h.q[e.pit] / std::max(e.water, 1.0), e.water / std::max(e.water, 1.0), 1e-3);
        yes(c, "来た水を全部蒸発させられる", e.water < most), out += e.water;
    }
    for (int32_t i : b.full) out += need[i];
    for (int64_t i = 0; i < m.n; i++)
        if (!base[i] && base[h.rec[i]] && h.rec[i] != i) out += h.q[i];
    c.number("水の合計", out / total, 1, 1e-3), yes(c, "塩湖がある", std::count(h.salt.begin(), h.salt.end(), 1) > 0);
});

// 極に丸い陸を置く。釣り合った氷床の厚さが、解析解（Vialov 1958、丸い氷床）に合う。解析解は底のすべりを含まないので、すべりを止めて比べる
static Test ice("world.ice", [](Check& c) {
    const Mesh& m = get_mesh(64);
    std::vector<float> bed(m.n);
    Monthly y{64, std::vector<float>(12 * m.n), std::vector<float>(12 * m.n, 1.0f)};
    for (int64_t i = 0; i < m.n; i++) {
        bed[i] = m.lat[i] > 1.15f ? 300 : -500;
        for (int k = 0; k < 12; k++) y.T_sl[k * m.n + i] = (float)(8 - 40 * std::pow(std::sin(std::max(m.lat[i], 0.0f)), 8));
    }
    auto a = ice_years(bed, y, 64, 30000, {}, 0), b = ice_years(bed, y, 64, 36000, {}, 0);
    const double L = (M_PI / 2 - 1.15) * R_KM * 1000, H = std::pow(2, 3.0 / 8) * std::pow(0.365 / 0.91 / 2 / (SOFT * 3.0e-5), 1.0 / 8) * std::sqrt(L);      // 半径 m、真ん中の厚さ m
    c.number("厚さ", *std::max_element(b.begin(), b.end()) / H, 1, 0.08);
    for (int64_t i = 0; i < m.n; i++)
        if (bed[i] < 0) c.number("海の氷", b[i], 0, 0);
    c.number("釣り合い", (double)np_sum(b) / np_sum(a), 1, 0.05);
});

// 氷の縁は、広さを変えずに、低い谷では先へ伸び、高い尾根では引っこむ
static Test edge("world.edge", [](Check& c) {
    const Mesh &m = get_mesh(256), &g = get_mesh(64);
    std::vector<float> z(m.n), h(g.n);
    double want = 0, got = 0, n[2] = {}, on[2] = {};
    for (int64_t i = 0; i < m.n; i++) z[i] = 600 + 300 * std::sin(m.lon[i] * 40);
    for (int64_t i = 0; i < g.n; i++)
        if (g.lat[i] > 1.1f) h[i] = 1000, want += g.area[i];
    Transfer tr;
    auto v = ice_cover(m, tr, z, h, 64);
    for (int64_t i = 0; i < m.n; i++) {
        got += v[i] ? m.area[i] : 0;
        if (std::abs(m.lat[i] - 1.1f) < 0.03f && (z[i] < 400 || z[i] > 800)) n[z[i] > 800]++, on[z[i] > 800] += v[i];
        if (m.lat[i] > 1.25f || m.lat[i] < 0.95f) yes(c, "縁から離れた所", v[i] == (m.lat[i] > 1.25f));
    }
    c.number("広さ", got / want, 1, 0.02), yes(c, "谷と尾根", on[0] / n[0] > on[1] / n[1] + 0.3);
});

// ---- Python の答えとの比較 ----
static Test balance_("lakes.gold", [](Check& c) {
    for (auto& f : files("world_")) {
        Store g = load_npz(f);
        const Mesh& m = get_mesh((int)g["w_f"].at(0));
        const double t = now();
        auto b = balance(m, as_list<float>(g["b_z"]), as_list<uint8_t>(g["b_sea"]), as_list<int32_t>(g["b_rec"]), as_list<double>(g["b_src"]), as_list<double>(g["b_need"]));
        printf("    %.2f 秒、川の終わる盆地 %zu、あふれる湖のマス %zu\n", now() - t, b.ends.size(), b.full.size());
        std::vector<int32_t> pit, len, cells;
        std::vector<double> water;
        for (auto& e : b.ends) pit.push_back(e.pit), len.push_back((int32_t)e.cells.size()), water.push_back(e.water), cells.insert(cells.end(), e.cells.begin(), e.cells.end());
        c.same("底", pit.data(), pit.size(), "i4", g["b_pit"]), c.same("水", water.data(), water.size(), "f8", g["b_water"]), c.same("広さ", len.data(), len.size(), "i4", g["b_len"]);
        c.same("マス", cells.data(), cells.size(), "i4", g["b_cells"]), c.same("あふれる湖", b.full.data(), b.full.size(), "i4", g["b_full"]);
    }
});

// 通しの計算を、答えの npz と比べる。氷の縁や植生の境目、川の道すじは、気候のわずかな差で1マス動くので、一致した割合と、広さや合計で比べる
static void compare(Check& c, const Built& b, const Store& w, const Store& cl) {
    for (const char* k : {"T_sl", "P", "U", "slp"}) diff(c, k, as_list<float>(b.climate.at(k)), cl.at(k), k[0] == 'T' ? 0.2 : 3, k[0] == 'T' ? 0.01 : 0.05);
    const Mesh& m = get_mesh((int)w.at("f").at(0));
    auto land = as_list<uint8_t>(w.at("sea"));
    for (auto& v : land) v = !v;
    double all = 0;
    for (int64_t i = 0; i < m.n; i++) all += land[i] ? m.area[i] : 0;
    auto share = [&](const char* k, auto on, double tol) {                // 陸のうち、答えが同じ所の割合と、広さの比
        auto &x = b.world.at(k), &y = w.at(k);
        double same = 0, a = 0, e = 0;
        for (int64_t i = 0; i < m.n; i++) {
            const bool p = on(x.at(i)), q = on(y.at(i));
            if (land[i]) same += p == q ? m.area[i] : 0, a += p ? m.area[i] : 0, e += q ? m.area[i] : 0;
        }
        printf("    %-8s 一致 %.4f%%、広さ %.3f / %.3f 百万km2\n", k, same / all * 100, a * R_KM * R_KM / 1e6, e * R_KM * R_KM / 1e6);
        c.number(std::string(k) + " の一致", same / all, 1, tol), c.number(std::string(k) + " の広さ", a / all, e / all, tol);
    };
    auto some = [](double v) { return v > 0; };
    share("ice", some, 2e-3), share("sea", some, 0), share("lake", some, 1e-2), share("salt", some, 1e-2), share("wet", some, 1e-2);
    double same = 0;
    for (int64_t i = 0; i < m.n; i++) same += land[i] && b.world.at("biome").at(i) == w.at("biome").at(i) ? m.area[i] : 0;
    printf("    植生の一致 %.4f%%\n", same / all * 100), c.number("植生の一致", same / all, 1, 3e-3);
    for (int k = 0; k < COUNT; k++) {
        double x = 0, y = 0;
        for (int64_t i = 0; i < m.n; i++) x += b.world.at("biome").at(i) == k ? m.area[i] : 0, y += w.at("biome").at(i) == k ? m.area[i] : 0;
        c.number(std::string(NAME[k]) + "の広さ", x / all, y / all, 2e-3);
    }
    for (int k = 0; k < 10; k++) {                                         // 指標ごとの、陸の平均
        double x = 0, y = 0;
        for (int64_t i = 0; i < m.n; i++)
            if (land[i]) x += b.world.at("bio").at(k * m.n + i) * m.area[i], y += w.at("bio").at(k * m.n + i) * m.area[i];
        printf("    指標%d の陸の平均 %.6g / %.6g\n", k, x / all, y / all), c.number("指標の平均", x / all, y / all, 1e-3);
    }
    for (const char* k : {"z", "runoff", "q"}) {                           // 平均と、上から決まった順位の値
        auto x = as_list<float>(b.world.at(k)), y = as_list<float>(w.at(k));
        double sx = 0, sy = 0, near = 0;
        for (int64_t i = 0; i < m.n; i++) sx += x[i], sy += y[i], near += std::abs(x[i] - y[i]) <= 0.01f * std::max(1.0f, std::abs(y[i]));
        std::sort(x.begin(), x.end()), std::sort(y.begin(), y.end());
        printf("    %-8s 平均 %.6g / %.6g、差が1%%以内のマス %.3f%%、最大 %.6g / %.6g\n", k, sx / m.n, sy / m.n, near / m.n * 100, x.back(), y.back());
        c.number(std::string(k) + " の平均", sx / m.n, sy / m.n, 5e-3);
        for (double p : {0.5, 0.9, 0.99, 0.999, 1.0}) c.number(std::string(k) + " の順位", x[(size_t)(p * (m.n - 1))], y[(size_t)(p * (m.n - 1))], 0.02);
    }
}

static Test gold_("world.gold", [](Check& c) {
    for (auto& f : files("world_")) {
        Store g = load_npz(f), w, cl;
        for (auto& [k, a] : g)
            if (k.starts_with("w_")) w[k.substr(2)] = a;
            else if (k.starts_with("c_")) cl[k.substr(2)] = a;
        HERE = {};
        const double t = now();
        auto b = run_world({{"f", g["w_f"]}, {"z", g["terrain"]}, {"co2", g["co2"]}}, [&](const std::string& s) { printf("    [%3.0f秒] %s\n", now() - t, s.c_str()); });
        compare(c, b, w, cl);
    }
});

// 計算ずみの惑星（PLANET_STAR のフォルダー）の terrain.npz から通しで計算して、その world.npz と climate.npz に比べる。大きいので、ふだんは動かさない
static Test star("world.star", [](Check& c) {
    const wchar_t* p = _wgetenv(L"PLANET_STAR");
    if (!p) return (void)printf("    PLANET_STAR がないので、飛ばす\n");
    const std::filesystem::path dir = p;
    HERE = {};
    const double t = now();
    auto b = run_world(load_npz(dir / "terrain.npz"), [&](const std::string& s) { printf("    [%3.0f秒] %s\n", now() - t, s.c_str()), fflush(stdout); });
    printf("    %.0f 秒\n", now() - t);
    compare(c, b, load_npz(dir / "world.npz"), load_npz(dir / "climate.npz"));
});
