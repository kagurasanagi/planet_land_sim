// 太陽・二酸化炭素・氷の歴史（planet/ages.py）
#pragma once
#include "climate.h"
#include "ice.h"

constexpr double ICE_TO_WATER = 0.917 / 1.028;
double greenhouse(double co2);

class Ages {
public:
    const Mesh& m;
    double total;
    ClimateParams par;
    std::vector<double> x, T;                     // sin(緯度) の帯と、その気温 ℃
    double co2 = 400, mean = 15, earth = 15, ice_frac = 0, edge = 0, fall = 0, chill = 0, v_warm = 0, v_cold = 0, albedo = 0.3, albedo_bare = 0.3;
    bool frozen = false, house = false;
    CoarseIce sheet;
    std::vector<float> h_warm, h_cold;
    explicit Ages(int f = 64, double total = 1000);
    // z: 海面からの高さ m、rain: 平均気温15℃のときの雨 m/年（どちらも格子 f）
    void calibrate(const std::vector<double>& z, const std::vector<double>& rain);
    void step(double t, double dt, const std::vector<float>& z, const std::vector<double>& rain, double volcano = 1, double wear = 1);
    void settle(double t, const std::vector<float>& z, const std::vector<double>& rain);
    double probe(double co2);
    double warmer() const;
    double drop(const std::vector<float>& area, const Mask& ocean) const;
};
Ages earth_ages(double total);                    // pipeline.py の earth_ages。地球の地形での較正値はプログラムの中に入れておく
