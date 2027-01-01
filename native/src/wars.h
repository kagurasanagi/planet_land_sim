// 外交と戦争（wars.cpp、wars_battle.cpp）の中だけで使うものと、単独で確かめる内側の関数。名前は planet/wars.py と同じ
#pragma once
#include <string>
#include <utility>

#include "num.h"
#include "parts.h"

namespace wars {
enum { BORDER, CONQUEST, REGAIN, KINFOLK, TRIBUTE, FREEDOM, CIVIL, SUCCESSION, COALITION, RESOURCE, HOLY };      // 戦争の目的。CB の番号
inline const std::string CB[] = {"国境", "征服", "奪回", "同胞", "朝貢", "独立", "内戦", "継承", "連合", "資源", "聖戦"};
int64_t cbi(const std::string& cb);

// 1年に起きる率 p を、1年の n 分の1の期間の率に直す。p が32ビットなら、32ビットのまま計算する
template <class T> T part(T p, int n) { return 1 - std::pow(1 - std::min(p, (T)1), (T)(1.0 / n)); }
std::string span(double t);                                                 // Python の long。年の小数 → 「3年2か月」

inline double value(const State& w, int64_t c) { return w.eco_N[c] + 4000; }
double reachto(const State& w, int64_t s, int64_t c);                       // 国 s の都から、マス c へ兵を送った時の、力の残り方
inline void both(const State& w, float* t, int64_t a, int64_t b, float v) { t[a * w.S + b] = t[b * w.S + a] = v; }
bool fights(const State& w, int64_t s);                                     // どこかの国と戦っているか
void pact(State& w, int64_t kind, int64_t a, int64_t b, int64_t y, bool on);

void outlook(State& w, int64_t y, const Ints& a);
void bonds(State& w, int64_t y, const Ints& a);
void leagues(State& w, int64_t y, const Ints& a);
void declare(State& w, int64_t y);
void scheme(State& w, int64_t y);
std::pair<std::string, Ints> choose(State& w, int64_t a, int64_t d, int64_t y, double r);

void fight(State& w, int64_t y, int64_t m);
void capture(State& w, int64_t m);
void peace(State& w, int64_t y, int64_t m);
}
