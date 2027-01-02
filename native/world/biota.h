// 生き物の多様さと、地表の見え方（planet/life.py。native/src に life.h があるので、名前を変えた）
#pragma once
#include <array>
#include <string>
#include <tuple>
#include <vector>

constexpr double ANIMALS = 540, PLANTS = 470, FORESTS = 385, SEEDS = 365;     // 現れた時 百万年前
double green(double T, double P, double z, double ago);
double extinction(double km3_per_year);

class Life {
public:
    static constexpr double MASS = 0.40;
    double total, n = 0;
    explicit Life(double total) : total(total) {}
    struct News { double t; std::string text, why; };
    std::vector<News> news(double t);
    double step(double t, double dt, double shelf, double lost = 0, bool frozen = false);
private:
    size_t seen_ = 0;
};
