// 地質の図（tect.npz）から求める、地震の起きやすさ（planet/quake.py の hazard）と、資源の場所（planet/economy.py の resources）
#pragma once
#include "people.h"

struct Hazard {
    Reals rate;                                    // 国の格子のマスごとの、M6.5以上の回数 /年
    std::vector<int8_t> kind;                      // 境目の種類（0 なし、1 沈み込む、2 大陸どうしが押しあう、3 すれ違う、4 裂けて広がる）
};
Hazard hazard(const Store& tect, const Land& L);
std::vector<float> resources(const Store& tect, const Land& L, uint32_t seed);      // マス × 7種（銅、錫、鉄、金銀、塩、馬、香料）
