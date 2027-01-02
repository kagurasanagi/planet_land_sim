// 氷床（planet/ice.py）。薄氷近似（SIA、Glen の流動則）で、降る雪と融ける量から厚さを求める
//   world.cpp : 目的の時代の氷床。月ごとの気候を使い、細かい格子で釣り合いを求める
//   ages.cpp  : 地質時代ごとの氷の量。粗い格子で、間氷期の氷と、9万年かけて寒くなる氷期に育つ氷を求める
#pragma once
#include "mesh.h"

constexpr double LAPSE = 6.0;                      // 高さによる気温の下がり方 ℃/km
constexpr double D_MAX = 4.0e8;                    // 氷の広がりやすさの上限 m2/年（計算を安定させるため）
constexpr double SOFT = 5.0;                       // 氷の流れやすさの倍率（薄氷近似の氷床モデルで、観測の厚さに合わせるために普通に使われる値は 1〜6）
constexpr double SLIDE = 0.8;                      // 底のすべりの係数（地球の今の氷の量に合わせた）

// 粗い格子の氷床。気候が年平均と季節の振れ幅で与えられるときに使う
class CoarseIce {
public:
    const Mesh& m;
    std::vector<double> km2;
    explicit CoarseIce(int f = 32);
    // h0 から years 年進めた厚さ m（氷の重みで沈んだ分も入れる）。bed: 地面の高さ m、t: 海面の年平均気温 ℃、amp: 季節の振れ幅 ℃、p: 年降水量 m、sea: 海面 m
    // cool: 終わりまでに下がる気温 ℃（場所ごと。はじめの9割の間に少しずつ下がる）。空なら変わらない。dry: そのとき減る雨の割合
    std::vector<float> grow(const std::vector<float>& h0, const std::vector<float>& bed, const std::vector<float>& t, const std::vector<float>& amp, const std::vector<float>& p, double years,
                            double sea = 0, const std::vector<float>& cool = {}, double dry = 0);

private:
    Gpu::Buf h_, h1_, d_, b_, bed_, t_, amp_, p_, cool_, peak_;
};
