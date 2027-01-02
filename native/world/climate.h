// 月ごとの気温・風・海流・雨（planet/climate.py）
#pragma once
#include "mesh.h"

using Mask = std::vector<uint8_t>;

struct ClimateParams {                            // 意味は planet/climate.py
    int f = 64;
    double solar = 1361, obliquity = 23.44, ecc = 0.0167, olr_a = 211, olr_b = 2.05;
    int years = 10;
    double d_ocean = 0.75, d_land = 0.30, air = 1.0e6, lapse = 6.0;
};
ClimateParams here(int f = 64, bool star = false);

class Climate {
public:
    ClimateParams par;
    const Mesh& m;
    explicit Climate(ClimateParams par = {});
    struct Year {                                 // 月 × マス。U は月 × マス × 3
        int months = 0;
        std::vector<float> T_sl, T, P, U, slp, W, soil;      // ℃、℃、mm/日、m/s、hPa、水蒸気 mm、土壌水分
    };
    // z: 海面からの高さ m（この格子）
    Year run(const std::vector<float>& z, const Mask& ocean, bool currents = true, double warm = 0, bool moist = true);
};
struct Annual { std::vector<float> t, p; std::vector<F3> u; };         // ℃、m/年、m/s
// 地質時代用の簡易版
Annual coarse_annual(Climate& clim, const std::vector<float>& z, const Mask& ocean, double warm = 3.0);
template <class T> std::vector<T> to_mesh(std::vector<T> a, int f, int f2, int w = 1) { return f2 >= f ? upsample(std::move(a), f, f2, false, w) : downsample(std::move(a), f, f2, true, w); }
