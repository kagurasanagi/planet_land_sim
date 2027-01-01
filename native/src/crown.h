// 君主・家臣・結びつき・教皇・理由の組（rulers, court, unions, church, cause）の中だけで使う関数。確かめ（native/test/test_crown.cpp）からも呼ぶ
#pragma once
#include <numeric>

#include "num.h"
#include "parts.h"

inline Ints alive_ones(const State& w) {                                   // いまある国の席。小さい順
    Ints r;
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s]) r.push_back(s);
    return r;
}
inline bool at_war(const State& w, int64_t s) {                           // どこかの国と戦争中か
    return std::any_of(w.wars_war + s * w.S, w.wars_war + (s + 1) * w.S, [](int16_t v) { return v != 0; });
}
inline float clipf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

// 距離を100km単位に丸める。Python の round(x, -2) と同じで、ちょうど中間なら偶数のほうにする
inline double round100(double x) {
    double r = std::fmod(x, 100.0), q = (x - r) / 100;
    return (r > 50 || (r == 50 && std::fmod(q, 2.0) != 0) ? q + 1 : q) * 100;
}

namespace court {
struct Old {                                                               // 先代。同じ家の者が継ぐとき
    std::array<float, 7> ab{};
    int64_t house = -1, gen = 0, id = -1;
};
int64_t put(State& w, int64_t s, int64_t q, int64_t folk, int64_t cell, const Old* old = nullptr);
void weigh(State& w, const Ints& a);
}
namespace rulers {
std::array<double, 6> child(State& w, int64_t s);
void refresh(State& w, const Ints& a);
int64_t succeed(State& w, int64_t s, int64_t y, int64_t why);              // 戻り値: 争いの起き方。0 なら争いなし
}
namespace unions {
Ints mine(const State& w, int64_t s);
int64_t add(State& w, int64_t s, const Ints& c, int64_t was = -1, int64_t law = 1, int64_t parl = 0, int64_t army = 0, int64_t cap = -1);
void tidy(State& w, int64_t y);
void unions(State& w, int64_t y);
void head(State& w, int64_t s, int64_t y);
void allies(State& w, int64_t y);
void independent(State& w, int64_t y);
}
namespace church {
int64_t slot(const State& w, int64_t u);
void settle(State& w, int64_t k, int64_t y);
void close(State& w, int64_t k, int64_t y);
void work(State& w, int64_t k, int64_t y);
void call(State& w, int64_t k, int64_t p, const Ints& flock, int64_t y);
}
