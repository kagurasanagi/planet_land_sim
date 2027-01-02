// 月ごとの気温・風・海流・雨（planet/climate.py）
#pragma once
#include "mesh.h"

using Mask = std::vector<uint8_t>;

struct ClimateParams {
    int f = 64;
    double solar = 1361, obliquity = 23.44, ecc = 0.0167;
    double olr_a = 211, olr_b = 2.05;              // 放射 A + B T（W/m2）。A を下げると温暖になる（温室効果）
    int years = 10;
    double d_ocean = 0.75, d_land = 0.30;          // 高緯度の海と陸の熱輸送 W/m2/K
    double air = 1.0e6;                            // 風が運ぶ熱の係数 J/m2/K（地表の気温に効く分）
    double lapse = 6.0;                            // K/km
};
ClimateParams here(int f = 64, bool star = false);     // いまの惑星の設定での係数。star: 恒星の明るさも入れるか（大地の歴史では、明るさは ages.cpp がまとめて扱う）

class Climate {
public:
    ClimateParams par;
    const Mesh& m;
    std::vector<double> psi;                       // 最後に解いた海流の流線関数 m2/s
    explicit Climate(ClimateParams par = {});
    struct Year {                                 // 月 × マス。U は月 × マス × 3
        int months = 0;
        std::vector<float> T_sl, T, P, U, slp, W, soil;      // ℃、℃、mm/日、m/s、hPa、水蒸気 mm、土壌水分
    };
    // z: 海面からの高さ m（この格子）
    Year run(const std::vector<float>& z, const Mask& ocean, bool currents = true, double warm = 0, bool moist = true);

    // 雨を解く日数。init: 粗い格子で解いた月ごとの W と soil（この格子に直したもの）。あれば、そこから短い時間だけ解く
    struct Days { double days = 12, spin = 40, avg = 18; const Year* init = nullptr; };
    void moisture(Year& y, const Gpu::Buf& z, const Gpu::Buf& ocean, const Days& n);          // y の T_sl と T から、残りを求める

    std::vector<float> insolation(double day) const;                                         // 1日平均の日射 W/m2
    std::pair<Gpu::Buf, double> pressure(const float* t_sl) const;                            // 気圧の偏差 hPa と、熱帯収束帯の緯度（ラジアン）
    std::vector<float> ocean_currents(const std::vector<F3>& u, const Mask& ocean);           // 隣へ運ぶ熱の係数 W/m2/K（n×6）
    std::vector<double> air_heat(const std::vector<F3>& u) const;                             // 同じく、風の分
    void smooth(Gpu::Buf& a, Gpu::Buf& b, int n) const;                                       // 拡散の式でならす。答えは a に入る

private:
    struct Wind { Gpu::Buf u, p; double itcz; };
    Wind wind(const float* t_sl, const Gpu::Buf& ocean) const;
    Gpu::Buf storms(const float* t_sl) const;
    std::vector<double> edge_;                     // となりとの距離（単位球、n×6。ないところは 1）
    Gpu::Buf lat_, sw_;
};
struct Annual { std::vector<float> t, p; std::vector<F3> u; };         // ℃、m/年、m/s
// 地質時代用の簡易版。気温は緯度と、海からの遠さだけで決め、降水は夏と冬の2回だけ解く
Annual coarse_annual(Climate& clim, const std::vector<float>& z, const Mask& ocean, double warm = 3.0);
template <class T> std::vector<T> to_mesh(std::vector<T> a, int f, int f2, int w = 1) { return f2 >= f ? upsample(std::move(a), f, f2, false, w) : downsample(std::move(a), f, f2, true, w); }
