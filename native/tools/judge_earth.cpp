// 大地の歴史が、地球らしいかを確かめる（planet/check.py）。
//
// 目標の範囲は、係数を調整する前に、地球の値から決めた。調整には種1〜3だけを使い、合否は調整に使っていない種で見る。
// 種4〜21は、直しの途中や前の版の判定で結果を見たので、もう判定には使わない。
// 粗い格子では山の高さなどが少し違うので、合否は本番の格子で見る。
// 陸の割合や高さなどの地形の値は、地球の地形を同じ格子にならし、同じ数え方で求めた値と比べる。
// プレートの動きは少しの違いで大きく変わるので、1つの種ではなく、平均で比べる
#include <chrono>
#include <map>

#include "earth.h"
#include "history.h"
#include "judge.h"

namespace {
// 範囲は、地球の値の幅か、±35〜50% を目安に決めた。earth が空なら、地球の地形から求めた値に対する比
struct Goal { const char *key, *name, *earth; double lo, hi; bool most; };
const Goal GOALS[] = {
    {"land", "陸の割合", "0.29", 0.22, 0.34, false},
    {"height", "陸の平均の高さ m（南極とグリーンランドを除く）", "", 0.65, 1.35, false},
    {"high2", "2000m を超える割合 %（同上）", "", 0.5, 1.6, false},
    {"high3", "3000m を超える割合 %（同上）", "", 0.4, 1.7, false},
    {"near", "2000m を超える山地から 100〜300km の所の高さ m（同上）", "", 0.65, 1.35, false},
    {"wear", "陸から海へ出る土砂 km³/年", "2（過去5億年の地層）〜8（今の自然の川）", 2.0, 8.0, false},
    {"close", "境界で縮む面積 km²/年", "3.5（Bird 2003 の公開データの集計）", 2.3, 4.7, false},
    {"speed", "プレートの速さ km/百万年", "約45", 30.0, 65.0, false},
    {"floor", "海底の平均の年齢 百万年", "64", 40.0, 85.0, false},
    {"crust", "大陸地殻の体積の変化 %", "ほぼ釣り合い", -15.0, 15.0, false},
    {"super", "超大陸のある時間 %", "20〜45（パンゲア、ロディニア）", 12.0, 55.0, false},
    {"longest", "一番長く続いた超大陸 百万年", "150（パンゲア）〜470（ヌーナの長い見積もり）", 80.0, 500.0, true},
    {"tpw", "真の極移動の速さ 度/百万年", "0.34±0.14（過去3.2億年）", 0.1, 0.7, false},
    {"fast", "極移動が1度/百万年を超える時間 %", "過去3.2億年では0", 0.0, 12.0, false},
    {"ice", "間氷期にも氷床が残る時代 %", "20〜30", 5.0, 50.0, false},
    {"snow", "全球凍結の時間 %", "約7（7.2億〜6.35億年前）", 0.0, 15.0, false},
    {"fall", "氷期の海面の下がり方の最大 m（全球凍結を除く）", "130（最近）、60〜120（古生代後期）", 40.0, 250.0, true},
};
using Row = std::map<std::string, double>;

// 地形の値。z: 海面からの高さ、ok: 数える陸（空なら全部）
Row shape(const std::vector<double>& z, const Mesh& m, const Mask& ok) {
    const int64_t n = m.n;
    auto in = [&](int64_t c) { return ok.empty() || ok[c]; };
    std::vector<double> far(n), next(n);                                     // 2000m を超える山地からの距離
    for (int64_t c = 0; c < n; c++) far[c] = z[c] > 2000 && in(c) ? 0 : 1e9;
    for (int i = 0; i < (int)(400 / m.dx_km) + 1; i++) {
        for (int64_t c = 0; c < n; c++) {
            double d = 1e9;
            for (int k = 0; k < 6; k++)
                if (int32_t q = m.nb[c * 6 + k]; q >= 0) d = std::min(d, far[q]);
            next[c] = std::min(far[c], d + m.dx_km);
        }
        far.swap(next);
    }
    double all = 0, sum = 0, a2 = 0, a3 = 0, ring = 0, near = 0;
    for (int64_t c = 0; c < n; c++) {
        if (!(z[c] > 0) || !in(c)) continue;
        const double a = m.area[c];
        all += a, sum += a * z[c], a2 += z[c] > 2000 ? a : 0, a3 += z[c] > 3000 ? a : 0;
        if (far[c] >= 100 && far[c] < 300) ring += a, near += a * z[c];
    }
    return {{"height", sum / all}, {"high2", 100 * a2 / all}, {"high3", 100 * a3 / all}, {"near", ring ? near / ring : NAN}};
}
Row earth_shape(int f) {
    const Mesh& m = get_mesh(f);
    const auto z = earth_topo(f);
    Mask ok(m.n);
    for (int64_t c = 0; c < m.n; c++) {
        const double la = m.lat[c] * (180 / M_PI), lo = m.lon[c] * (180 / M_PI);
        ok[c] = la > -60 && !(la > 59 && lo > -73 && lo < -12);
    }
    return shape({z.begin(), z.end()}, m, ok);
}
double mean(const std::vector<double>& v) {                                  // 値のないもの（NaN）を除いた平均
    double s = 0;
    int n = 0;
    for (double x : v)
        if (!std::isnan(x)) s += x, n++;
    return n ? s / n : NAN;
}

struct Result { int64_t seed; Row out; double wall; std::vector<std::pair<std::string, std::vector<double>>> series; std::string events; };
Result run(int64_t seed, const Job& o) {
    const auto start = std::chrono::steady_clock::now();
    auto H = make_tectonics(o.f, (uint64_t)seed, o.total, {.tune = o.set});
    Tectonics& T = H->T;
    Ages& g = H->ages;
    const int every = 5;
    const double v0 = T.stats().find("vol")->number();
    double area = 0, longest = 0, run = 0;
    std::map<std::string, std::vector<double>> S;
    while (T.t < o.total) {
        H->step();
        area += T.closure();
        if (T.step_no % every) continue;
        const Json d = H->stats();
        auto get = [&](const char* k) { return d.find(k)->number(); };
        std::vector<double> z(T.m.n);
        for (int64_t c = 0; c < T.m.n; c++) z[c] = T.z.cpu[c] - (float)T.sea;
        Row r = shape(z, T.m, {});
        r.insert({{"land", get("land")}, {"wear", H->surface.denudation(T.par.dt * T.par.erosion_every * 1e6).second}, {"close", area / every / 1e6}, {"speed", get("vrms")}, {"floor", get("ocean_age")}, {"crust", 100 * (get("vol") / v0 - 1)},
                  {"super", 100.0 * T.super}, {"tpw", T.mantle.shift(T.t - 10, T.t) / 10}, {"ice", 100.0 * (g.house && !g.frozen)}, {"snow", 100.0 * g.frozen}, {"fall", g.frozen ? 0.0 : get("drop")}, {"share", T.share}, {"temp", g.mean}});
        for (auto& [k, v] : r) S[k].push_back(v);
        run = T.super ? run + every : 0, longest = std::max(longest, run), area = 0;
    }
    Result R{seed};
    for (auto& [k, v] : S) R.out[k] = mean(v);
    R.out["crust"] = S["crust"].back(), R.out["longest"] = longest, R.out["fall"] = *std::max_element(S["fall"].begin(), S["fall"].end());
    R.out["fast"] = 100.0 * std::count_if(S["tpw"].begin(), S["tpw"].end(), [](double v) { return v > 1; }) / S["tpw"].size();
    for (auto& e : T.events)
        if (e.kind == "super" || e.kind == "snow" || e.kind == "ice" || e.kind == "death") R.events += (R.events.empty() ? "" : " / ") + std::to_string((int)std::nearbyint(e.t)) + " " + e.text;
    for (const char* k : {"share", "height", "wear", "fall", "temp"}) {
        auto& q = R.series.emplace_back(k, std::vector<double>()).second;
        for (size_t i = 3; i < S[k].size(); i += 8) q.push_back(rounded(S[k][i], 2));
    }
    R.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return R;
}
}  // namespace

int judge_earth(const Job& o) {
    std::vector<Result> res;
    for (int64_t s : o.seeds) res.push_back(run(s, o));                      // GPU は1つなので、1つずつ計算する
    Row E = earth_shape(o.f);
    printf("格子 %d、%.0f百万年", o.f, o.total);
    for (auto& [k, v] : o.set) printf(" %s=%g", k.c_str(), v);
    printf("\n");
    int bad = 0;
    for (auto& g : GOALS) {
        std::vector<double> v;
        std::string each, earth = g.earth;
        char b[64];
        for (auto& r : res) v.push_back(r.out[g.key]), snprintf(b, sizeof b, "%s%.3g", each.empty() ? "" : " ", v.back()), each += b;
        const double x = g.most ? *std::max_element(v.begin(), v.end()) : mean(v);
        double lo = g.lo, hi = g.hi;
        if (earth.empty()) lo *= E[g.key], hi *= E[g.key], snprintf(b, sizeof b, "%.1f", E[g.key]), earth = b;
        const bool ok = lo <= x && x <= hi;
        bad += !ok;
        printf("%s %s: %s %.3g（種ごと %s） 目標 %.3g〜%.3g 地球 %s\n", ok ? "○" : "×", g.name, g.most ? "最大" : "平均", x, each.c_str(), lo, hi, earth.c_str());
    }
    for (auto& r : res) {
        printf("種%lld（%.0f秒） %s\n", (long long)r.seed, r.wall, r.events.c_str());
        for (auto& [k, v] : r.series) {
            printf("    %s", k.c_str());
            for (double x : v) printf(" %s", Json(x).dump().c_str());
            printf("\n");
        }
    }
    printf("範囲の外: %d\n", bad);
    return bad;
}
