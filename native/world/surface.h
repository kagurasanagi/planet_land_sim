// 侵食と堆積（planet/surface.py）
#pragma once
#include "flow.h"

struct SurfaceParams {
    float k_river = 0.6e-6f;          // K（m=0.5、降水1m/年、基準の岩）。惑星の種1〜3で、陸の高さと土砂が目標の範囲に入る値。今の地球の地形では年37億トンで、過去5.4億年の平均（50億トン）より少ない。どの格子でも同じ値を使う
    float valley = 0.70f;             // マスより細かい谷の高低差の係数（川の網目を4つの格子で比べて決めた。test_surface.cpp の surface.grid）
    float head_km = 1.0f;             // 川の始まる、斜面の長さ km（これより細かい所は斜面とみなす。自分で決めた値）
    float k_ice = 2.0f;               // 氷河の侵食されやすさ（河川に対する倍率。Hergarten 2021 の例と同じ）
    float g_dep = 0.6f;               // 堆積の効き方 G
    float diff = 0.02f;               // 土壌の匍匐 m2/年（格子幅に合わせて増やす）
    float s_crit = 0.10f;             // 格子の幅で平均した限界勾配
    float wave = 0.45f;               // 波が崩す土砂。開けた岸1mあたり m3/年
    float wind = 1.2e-5f;             // 風食 m/年（完全な砂漠、風速8m/s）
    float chem = 4.0e-6f;             // 化学的風化 m/年（降水1m/年、15℃）
    float carbonate = 2.0e-5f;        // 石灰岩のたまり方 m/年
    double min_sea_km2 = 4.0e5;       // これより小さく切り離された水域は湖とみなす
    double closed_km2 = 1.0e7;        // 外洋から切り離された、これより小さい海は、土砂が外へ出ずに中で積もり、埋まれば平野になる（自分で決めた値。地中海は約250万km2）
    float shelf_slope = 0.5f;         // 大陸棚の傾き m/km
    float fan_km = 185.0f;            // 深海へ流れ下る土砂の量が 1/e になる距離 km（自分で決めた値）
};

class Surface {
public:
    const Mesh& m;
    SurfaceParams par;
    Flow flow;
    Gpu::Buf base, area, dz, t0, t1;              // 終点（int）、面積 km2、前の step の結果、途中の計算に使ってよい配列
    Gpu::Buf qi;                                  // 氷の流量 km2・m/年
    explicit Surface(const Mesh& m, SurfaceParams par = {});
    struct In {
        Gpu::Buf z; float sea; double dt;          // 標高 m、海面 m、年数
        Gpu::Buf precip, tmean, tz, wind, hard, sed;   // m/年、℃、その気温の標高、風（float3）、岩の侵食されやすさ、堆積物 m
        float phi = 1, phi_sea = 1, cool = 0, lapse = 5.5f;              // phi, phi_sea: アイソスタシーの沈み込みを同時に計算するときの、標高の変わり方の割合
        int ice_iters = 60, marine_iters = 80, wind_iters = 24;
    };
    // 陸の削剥の正負と、海の堆積（岩の厚さ m。正が増える）。次に step を呼ぶまで有効
    std::pair<Gpu::Buf, Gpu::Buf> step(const In& a);
    std::pair<double, double> denudation(double dt);                 // 陸の平均の削剥 mm/年、海へ出る土砂 km3/年

private:
    Gpu::Buf temp_, zs_, z1_, z2_, t2_, kq_, ga_, gam_, qs_;
    void run(const char* k, const std::vector<Gpu::Buf>& b, const std::vector<Gpu::Num>& v = {}) { gpu().run(k, (uint32_t)m.n, b, v); }
    std::pair<Gpu::Buf, int> closed_seas();
};
