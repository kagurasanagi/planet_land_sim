// 惑星の初期設定。計算を始める前に決め、計算のあいだは変えない。何も変えなければ地球の値（planet/setting.py）
#pragma once
#include <cstdint>
#include <string>

#include "json.h"

struct Setting {
    std::string name, seed;          // 惑星の名前、好きな文字や数字（空でもよい）。UTF-8
    double total = 1000;             // 大地の歴史の長さ 百万年
    int plates = 14;                 // はじめのプレートの枚数（その後も、この枚数へ近づく）
    double continents = 0.40;        // はじめの大陸地殻の面積（大陸棚を含む。地球は約0.40）
    double water = 1;                // 海水の量（地球を1とする）
    int hotspots = 36;               // マントルから熱いかたまりが上がる所の数
    double erosion = 1;              // 川の侵食の強さ（地球に合わせた値を1とする）
    double stiff = 30;               // 下部マントルの硬さ（上部を1とする）
    double star = 1;                 // 目的の時代の恒星の明るさ（太陽を1とする）
    double tilt = 23.44;             // 自転軸の傾き 度
    int naming = 0;                  // 名前の付け方。0 = 言語の単語から、1 = 日本語の一般名詞から（乱数の種には入れないので、歴史は変わらない）
    int people = 0;                  // 人名の付け方。0 = 国や町と同じ、1 = 戦国武将風（これも、歴史は変わらない）

    static Setting of(const std::string& json);      // 1段の JSON から作る。範囲の外の値は、範囲の端にそろえる
    Json json() const;
    uint32_t number() const;         // 名前とシードから決まる、乱数の種。同じ名前と同じシードなら、いつも同じ惑星になる
};
extern Setting HERE;                 // いま計算している惑星
