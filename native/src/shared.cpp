// どの部品からも使う、短い関数。Python では、それぞれの部品にある
#include "num.h"
#include "parts.h"

namespace {
int64_t wrap(int64_t i, int64_t n) { return i < 0 ? i + n : i; }           // numpy の、後ろから数える番号
}

namespace nations {
Ints cells_of(const State& w, int64_t s) {
    Ints r;
    for (int64_t c = 0; c < w.K; c++)
        if (w.own[c] == s) r.push_back(c);
    return r;
}
}

namespace folk {
double near(const State& w, int64_t a, int64_t b) {
    if (a == b) return 1;
    int64_t i = wrap(a, FOLKS), j = wrap(b, FOLKS);
    const int32_t* up = w.folk_up;
    if (up[i] == b || up[j] == a || (up[i] == up[j] && up[i] >= 0) || w.folk_tongue[i] == w.folk_tongue[j]) return 0.85;
    return w.folk_root[i] == w.folk_root[j] ? 0.6 : 0;
}
}

namespace faith {
double near(const State& w, int64_t a, int64_t b) {
    if (a == 0 || b == 0) return 0;
    return a == b ? 1 : w.faith_root[wrap(a, CREEDS)] == w.faith_root[wrap(b, CREEDS)] ? 0.5 : 0;
}
double clash(const State& w, int64_t a, int64_t b) {
    if (a == b || a == 0 || b == 0) return 0;
    int64_t i = wrap(a, CREEDS), j = wrap(b, CREEDS);
    return std::max(w.faith_excl[i], w.faith_excl[j]) * (w.faith_root[i] == w.faith_root[j] ? 0.7 : 1.0);
}
}

namespace roads {
double cut(const State& w, int64_t s, int64_t c) { return w.roads_of[c] == s && w.roads_made[c] == w.made[s] ? w.roads_ease[c] : 1 - 0.5 * w.roads_gain * w.roads_hub[c]; }
}

namespace season {
int hungry(State& w, int64_t c) { return (int)((w.season_reap[c] - 1 - w.rng.integers(3) + 12) % 12); }
}

namespace unions {
bool claims(const State& w, int64_t a, int64_t d) {
    auto* v = w.unions_heir.find({w.uid[a], w.uid[d]});
    return (v ? *v : -1) >= w.y;
}
bool modern(const State& w, int64_t s) { return w.eco_T[w.cap[s] * 12 + 8] && w.y > w.start - 1200; }      // 8: 紙と印刷
}

namespace wars {
Ints neighbors(const State& w, int64_t s) {
    Ints r;
    auto add = [&](int64_t t) { if (w.alive[t] && t != s) r.push_back(t); };
    for (size_t i = 0; i < w.wars_pa.size(); i++)
        if (w.wars_pa[i] == s) add(w.wars_pb[i]);
    for (size_t i = 0; i < w.wars_pa.size(); i++)
        if (w.wars_pb[i] == s) add(w.wars_pa[i]);
    return r;
}
bool touch(const State& w, int64_t a, int64_t b) {
    for (size_t i = 0; i < w.wars_pa.size(); i++)
        if (w.wars_pa[i] == std::min(a, b) && w.wars_pb[i] == std::max(a, b)) return true;
    return false;
}
}
