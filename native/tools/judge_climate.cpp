// 実際の地球の地形で、気候・植生・川の計算を、観測のおよその値と比べる（planet/earth.py）。（）の中が観測の値
#include "earth.h"
#include "judge.h"
#include "label.h"
#include "world.h"

namespace {
struct City { const char* name; double lon, lat, jan, jul, rain; };       // 1月と7月の気温 ℃、年降水量 mm
const City CITIES[] = {
    {"サハラ中央", 15, 24, 5, 33, 20}, {"アマゾン", -62, -4, 26, 27, 2300}, {"コンゴ", 22, -1, 25, 25, 1700}, {"インド中部", 79, 20, 21, 31, 1100},
    {"ゴビ", 100, 42, -12, 22, 100}, {"ヤクーツク", 129, 62, -39, 19, 240}, {"モスクワ", 37, 55, -7, 19, 690}, {"ロンドン", 0, 52, 5, 18, 600},
    {"ニューヨーク", -75, 41, 0, 25, 1150}, {"シアトル", -122, 47, 4, 19, 1000}, {"関東", 138, 36, 5, 26, 1500}, {"豪州中央", 134, -25, 29, 12, 280},
    {"ボルネオ", 114, 1, 26, 26, 3000}, {"サヘル", 5, 13, 24, 28, 600}};
constexpr double DEG = M_PI / 180;

void weather() {
    Climate C;
    const Mesh& m = C.m;
    const auto z = earth_topo(C.par.f);
    Mask ocean(m.n);
    for (int64_t c = 0; c < m.n; c++) ocean[c] = z[c] <= 0;
    const auto r = C.run(z, ocean);
    std::vector<double> rain(m.n);
    double t = 0, p[2] = {}, a[2] = {};                                    // [0] 陸、[1] 海
    for (int64_t c = 0; c < m.n; c++) {
        double warm = 0;
        for (int k = 0; k < r.months; k++) warm += r.T[k * m.n + c] / r.months, rain[c] += r.P[k * m.n + c] / r.months;
        t += warm * m.area[c], p[ocean[c]] += rain[c] * m.area[c], a[ocean[c]] += m.area[c];
    }
    printf("気温の全球平均 %.1f ℃（14〜15）\n", t / (a[0] + a[1]));
    printf("降水 全球 %.2f（2.7） 陸 %.2f（2.0〜2.2） 海 %.2f（2.9〜3.1） mm/日\n", (p[0] + p[1]) / (a[0] + a[1]), p[0] / a[0], p[1] / a[1]);
    for (auto& s : CITIES) {
        const double la = s.lat * DEG, lo = s.lon * DEG, x = std::cos(la) * std::cos(lo), y = std::cos(la) * std::sin(lo), up = std::sin(la);
        auto near = [&](int64_t c) { const auto q = m.at(c); return q[0] * x + q[1] * y + q[2] * up; };
        int64_t at = 0;
        for (int64_t c = 1; c < m.n; c++)
            if (near(c) > near(at)) at = c;
        printf("  %s: 1月 %.0f（%.0f） 7月 %.0f（%.0f）℃  降水 %.0f（%.0f）mm\n", s.name, r.T[at], s.jan, r.T[6 * m.n + at], s.jul, rain[at] * 365, s.rain);
    }
}

// 氷床のある所（南極とグリーンランド）
bool icy(double lat, double lon) { return lat < -60 || (lat > 60 && lat < 84 && lon < -20 && lon > -73 + (lat < 70) * 13); }

void plants() {
    const int f = 256;
    const Mesh& m = get_mesh(f);
    Transfer tr;
    const auto z = earth_topo(f);
    std::vector<int32_t> sea(m.n);
    for (int64_t c = 0; c < m.n; c++) sea[c] = z[c] <= 0;
    Gpu& g = gpu();
    const auto gz = g.array(z), base = g.array(sea);
    drop_small(m, base, 500);
    sea = g.list<int32_t>(base);
    // 南極とグリーンランドの標高は氷の表面なので、氷床は計算しない
    const auto v = vegetation(m, tr, monthly_climate(tr, gz, f), gz, smooth(m, gz, 4), base, m.zeros());
    const auto biome = g.list<int32_t>(v.biome);
    const auto bio = g.list<float>(v.bio), runoff = g.list<float>(v.runoff);
    double area[biomes::COUNT] = {}, land = 0, desert = 0, steppe = 0, grow = 0, flow = 0;
    for (int64_t c = 0; c < m.n; c++) {
        const double a = m.area[c] * R_KM * R_KM;
        const int b = biome[c];
        area[b] += a;
        if (sea[c]) continue;
        grow += bio[7 * m.n + c] * a, flow += runoff[c] * a;
        if (icy(m.lat[c] / DEG, m.lon[c] / DEG)) continue;
        land += a;
        if (b == biomes::HOT_DESERT || b == biomes::SEMI_DESERT) desert += a;
        if (b == biomes::SHRUB || b == biomes::WARM_GRASS || b == biomes::STEPPE) steppe += a;
    }
    printf("植生の面積（百万km2）: ");
    for (int i = 1; i < biomes::ICE_SHEET; i++) printf("%s%s %.1f", i > 1 ? "、" : "", biomes::NAME[i], area[i] / 1e6);
    printf("\n氷のない陸に占める割合: 砂漠と半砂漠 %.1f %%、乾燥低木林と草原 %.1f %%\n", 100 * desert / land, 100 * steppe / land);
    printf("植物の生産量 %.0f 億t/年（約1200）、流出 %.1f 万km3/年（約4）\n", grow / 1e9 * 10, flow / 1e6 / 1e4);
    const auto w = rivers_and_lakes(m, z, sea, runoff, {bio.begin() + 8 * m.n, bio.begin() + 9 * m.n}, {bio.begin() + m.n, bio.begin() + 2 * m.n});
    printf("最大の川の流量 %.0f 万m3/秒（アマゾン川 約21）\n", *std::max_element(w.q.begin(), w.q.end()) / 1e4);
}
}  // namespace

int judge_climate() {
    weather();
    plants();
    return 0;
}
