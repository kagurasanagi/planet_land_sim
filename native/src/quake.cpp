// 地震。プレートの境目の近くで起き、人、町、国庫、国の落ち着きに被害を出す。
//
//   起きやすさ : 境目の長さ × ずれる速さに比例させる（hazard）。沈み込む所と大陸どうしが押しあう所で多く、海底が広がる所では少ない
//   大きさ     : マグニチュードが1大きいと、回数は10分の1（Gutenberg & Richter の関係）。境目の種類ごとに上限がある
//   被害       : 強く揺れる広さが、マグニチュード1ごとに10倍になる。沈み込む所の巨大地震は、津波も起こす
// 地球の平均（M7以上が年に約16回、M8以上が約1回。USGS）に合うように、回数の係数を決めた。強く揺れる広さと、亡くなる割合は、ここで決めた値。
//
// マスごとの起きやすさ（hazard）は、world/geology.cpp が地質の図から作る。
#include <cstdio>
#include <map>

#include "parts.h"

namespace {
constexpr const char* KIND[] = {"", "沈み込む境目", "大陸どうしが押しあう境目", "すれ違う境目", "裂けて広がる境目"};
constexpr double TOP[] = {0.0, 9.3, 8.6, 8.0, 7.2};                         // マグニチュードの上限
constexpr double LEAST = 6.5;                                               // 数えるマグニチュードの下限

}  // namespace

namespace quake {
// マス c の地震。harsh: 被害の出やすさ（地盤、家のつくり、時刻）、wave: 津波が起きるかを決める数
void strike(State& w, int64_t y, int64_t c, double M, double harsh, double wave, int mon) {
    const double area = std::pow(10.0, M - 3.4);                            // 強く揺れる広さ km2（M7 で4000、M8 で4万）
    Ints at{c};
    for (int k = 0; k < 6; k++)
        if (w.nb[c * 6 + k] >= 0) at.push_back(w.nb[c * 6 + k]);
    const bool wet = w.quake_kind[c] == 1 && M >= 7.8 && wave < 0.6;
    double wide = 0;
    for (size_t i = 1; i < at.size(); i++) wide += (double)w.area[at[i]];
    const double here = std::min(area / (double)w.area[c], 1.0), rest = std::max(area - (double)w.area[c], 0.0);
    const double around = wide > 0 ? std::min(rest / wide, 1.0) : 0.0;
    double dead = 0;
    bool sea = false, seat = false;
    std::map<int64_t, double> lost;
    for (size_t i = 0; i < at.size(); i++) {
        const int64_t n = at[i];
        const double f = i ? around : here;
        double hit = 0.03 * harsh * f;
        if (wet && w.coast[n]) hit += 0.015 * harsh, sea = true;
        hit = std::min(hit, 0.3);
        if (hit <= 0) continue;
        const double k = w.eco_N[n] * hit;
        dead += k;
        w.eco_N[n] -= k;
        w.eco_town[n] *= 1 - std::min(3 * hit, 0.7);                        // 家の建てこんだ町ほど、火事も出て被害が大きい
        w.eco_dmg[n] = (float)std::min((double)w.eco_dmg[n] + 0.35 * f + (sea && w.coast[n] ? 0.1 : 0.0), 0.8);
        const int64_t s = w.own[n];
        if (!w.is_state(s)) continue;
        lost[s] += k;
        if (n == w.cap[s] && f > 0.3) {                                     // 都が崩れると、建て直しに国庫を使い、天に見放されたと言われる
            seat = true;
            w.eco_gold[s] *= 1 - 0.3 * f;
            w.leg[s] = std::max(w.leg[s] - 0.04 * f, 0.05);
        }
    }
    for (auto [s, k] : lost) w.unrest[s] += std::min(4 * k / std::max(w.pop_[s], 1.0), 0.15);
    const int64_t s = w.own[c];
    if (!w.is_state(s) || !(dead >= 1500 || (M >= 7.8 && dead >= 300))) return;
    char size[16];
    std::snprintf(size, sizeof size, "%.1f", M);
    nations::event(w, y, "地震", {.a = s, .cell = c, .val = dead, .size = (int64_t)(8 + dead / 300),
                                .hint = std::string(KIND[w.quake_kind[c]]) + "の近くで起きた、マグニチュード" + size + "の地震" + (sea ? "。津波が海岸をおそった" : "") + (seat ? "。都も大きな被害を受けた" : ""), .mon = mon});
}

void year(State& w, int64_t y) {
    Rng& g = w.quake_rng;
    const double* sum = w.quake_sum;
    if (!w.K || sum[w.K - 1] <= 0) return;
    const double all = sum[w.K - 1];
    for (int64_t n = g.poisson(all); n > 0; n--) {
        const int64_t c = std::min<int64_t>(std::upper_bound(sum, sum + w.K, g.random() * all) - sum, w.K - 1);
        const double M = std::min(LEAST - std::log10(1 - g.random()), TOP[w.quake_kind[c]]);
        const double harsh = std::exp(0.6 * g.normal()), wave = g.random();
        strike(w, y, c, M, harsh, wave, (int)g.integers(12));
    }
}
}  // namespace quake
