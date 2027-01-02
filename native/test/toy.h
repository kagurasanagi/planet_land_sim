// 作りものの小さな世界: 平らな丸い大陸に、語族8つ、言語40の人々が住んでいる。見本のファイルがなくても、国の歴史を確かめられる
#pragma once
#include "check.h"
#include "mesh.h"
#include "npz.h"

struct Toy {
    int f = 32, tongues = 40, start = 1500;
    double edge = 0.45;                            // x がこれより大きい所が陸
    bool mountains = false;                        // 北半分を山にする
};
Store toy_input(uint64_t seed, const Toy& o = {});                          // nations::begin に渡すもの
std::unique_ptr<State> toy_world(uint64_t seed, int years, const Toy& o = {}); // years 年めの手前まで進めた世界
const State& toy_history();                                                 // 1500年を終わりまで計算した世界。1度だけ計算して使い回す
void sound(Check& c, const std::string& what, State& w);                    // 状態がこわれていないか
inline void yes(Check& c, const std::string& what, bool ok) { c.number(what, ok, 1, 0); }
