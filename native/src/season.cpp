// 季節: 収穫と、食べ物の蓄え。planet/season.py と同じ計算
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
