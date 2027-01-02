// 生き物の多様さと、地表の見え方（planet/life.py。native/src に life.h があるので、名前を変えた）
#pragma once
#include <array>
#include <string>
#include <tuple>
#include <vector>

constexpr double ANIMALS = 540, PLANTS = 470, FORESTS = 385, SEEDS = 365;     // 現れた時 百万年前

// その時代に植物が地面をおおう割合 0〜1。ago: 目的の時代から何百万年前か。T: 年平均気温 ℃、P: 年降水量 m、z: 高さ m。
// 低く湿った土地に生え始め、乾いた土地と高い土地へ、少しずつ広がる。app/shaders/terrain.hlsl の greenOf と同じ式
struct Flora {                                     // 1つの時代の、たくさんの場所を調べるとき
    double dens, dry, top;
    explicit Flora(double ago);
    double green(double T, double P, double z) const;
};
double green(double T, double P, double z, double ago);
double extinction(double km3_per_year);

class Life {                                       // 海の動物の多様さ（浅い海が今の地球なみの広さなら、1に近づく割合）
public:
    static constexpr double MASS = 0.40;           // これを超えて減ったら「大量絶滅」と呼ぶ（白亜紀末の約40%を境目にした）
    double total, n = 0;
    explicit Life(double total) : total(total) {}
    struct News { double t; std::string text, why; };
    std::vector<News> news(double t);              // 時刻 t までに新しく過ぎた節目
    double step(double t, double dt, double shelf, double lost = 0, bool frozen = false);     // shelf: 浅い海の広さ（地球の今を1とする）。lost: この間の災害で消える割合
private:
    size_t seen_ = 0;
};
