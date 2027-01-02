// 太陽・二酸化炭素・氷の歴史（planet/ages.py）
#pragma once
#include "climate.h"
#include "ice.h"

constexpr double ICE_TO_WATER = 0.917 / 1.028;
double greenhouse(double co2);                     // 二酸化炭素による温室効果の増え方 W/m2（280ppm との差）

class Ages {
public:
    static constexpr double GLACIAL = 6.2;         // 地球の最寒期に、今より下がった気温の全球平均 ℃（Tierney et al. 2020 の約6℃）
    const Mesh& m;
    double total;
    ClimateParams par;
    std::vector<double> x, T;                     // sin(緯度) の帯と、その気温 ℃
    double co2 = 400, mean = 15, earth = 15;       // 二酸化炭素 ppm、平均気温 ℃、地球の今の平均気温
    double ice_frac = 0, edge = 0;                 // 氷床の広さ（惑星の面積に対する割合）、海の氷の縁の緯度
    double fall = 0, chill = 0;                    // 氷期に海面が下がる高さ m、気温が下がる幅 ℃
    double v_warm = 0, v_cold = 0;                 // 間氷期と最寒期の氷の量 km3
    double albedo = 0.3, albedo_bare = 0.3;        // 惑星の反射率と、そのうち雪と氷を除いた分
    bool frozen = false, house = false;
    CoarseIce sheet;                               // 氷床を解く粗い格子（約220km）
    std::vector<float> h_warm, h_cold;             // 間氷期と最寒期の氷の厚さ m
    double ref = 1;                                // 地球の風化の速さ
    std::vector<double> plain;                     // 陸と海の反射率の、地球の今の平均（緯度の帯ごと）
    explicit Ages(int f = 64, double total = 1000);

    // z: 海面からの高さ m、rain: 平均気温15℃のときの雨 m/年（どちらも格子 f）
    void calibrate(const std::vector<double>& z, const std::vector<double>& rain);      // 地球の今の地形で、280ppm のときの風化を1とする
    // 1ステップ進める。volcano: 火山の盛んさ。wear: 陸の侵食の速さ（どちらも地球の今を1とする）
    void step(double t, double dt, const std::vector<float>& z, const std::vector<double>& rain, double volcano = 1, double wear = 1);
    // はじめの二酸化炭素と気温を、その時代の太陽と大陸で釣り合う値にする（適当な値から始めると、すぐに全球凍結することがある）
    void settle(double t, const std::vector<float>& z, const std::vector<double>& rain);
    // 二酸化炭素が急に co2 ppm になって釣り合ったら、全球平均気温が何度変わるか。1ステップより短い変化を調べるためのもので、今の状態は変えない
    double probe(double co2);
    double warmer() const;                         // 地球の今より何度暖かいか（細かい地形づくりに渡す。極端な時代でも地図が作れる範囲に収める）
    double drop(const std::vector<float>& area, const Mask& ocean) const;               // 氷期の最寒期に、間氷期より海面が下がる高さ m

    struct Zones { std::vector<double> land, high; };                                   // 緯度の帯ごとの、陸の割合と、陸の平均の高さ m
    template <class Z> Zones zones(const std::vector<Z>& z) const;
    double solar(double t) const { return par.solar / (1 + 0.4 * (total - t) / 4570.0); }
    void solve(double S, double co2, const Zones& on, int n = 3);                       // 緯度ごとの年平均気温（海面）を釣り合いへ進める
    template <class Z> void shade(const std::vector<Z>& z, const std::vector<double>& rain, double ago);
    void ice_step(const std::vector<float>& z, const std::vector<double>& rain);        // 間氷期と、氷期の最寒期の氷床
    void look();                                   // 一覧や出来事に使う値

private:
    std::vector<int> band_, band32_;
    std::vector<double> dry_, wet_;                // 陸と海の反射率の、地球の今の平均との差
    double S_ = 0;
    Zones on_;                                     // step で使った日射と陸
    template <class Z> std::vector<double> paint(const std::vector<Z>& z, const std::vector<double>& rain, double ago) const;
    template <class Z> double weather(const std::vector<Z>& z, const std::vector<double>& rain) const;
    double drop_of(double sea_km2) const;
};
Ages earth_ages(double total);                    // pipeline.py の earth_ages。地球の地形での較正値はプログラムの中に入れておく
