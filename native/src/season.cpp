// 季節: 月ごとの行軍のしやすさ、収穫の月、食べ物の蓄え。
//
// 気温と雨は、気候の計算の月ごとの値を使う。ないとき（試験など）は、緯度から簡単に作る。
// 境目の値（雪は -2℃、雨季は1日6mm、作物が育つのは5℃から）は、ここで決めた値。冬に戦争が少ないことは、農耕の社会で広く知られている。
//
// 行軍のしやすさなどの表は begin.cpp で作り、ここでは収穫と蓄えを計算する。
#include "num.h"
#include "parts.h"

// 3か月ぶんの収穫と消費
void season::quarter(State& w, int64_t m) {
    for (int64_t c = 0; c < w.K; c++) {
        int64_t d = (w.season_reap[c] - m + 12) % 12, d2 = (w.season_reap[c] + 6 - m + 12) % 12;
        double got = w.season_twice[c] ? 0.6 * (d < 3) + 0.4 * (d2 < 3) : d < 3;
        w.season_food[c] = (float)clip(w.season_food[c] + got * w.eco_ratio[c] - 0.25, 0, 1.5);
    }
}
