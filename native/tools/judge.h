#pragma once
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct Job {
    std::filesystem::path folder, save;
    std::vector<int64_t> seeds;
    int years = -1, jobs = 3, f = 256;
    double total = 1000;
    std::vector<std::pair<std::string, double>> set;
};
// 戻り値: 範囲の外だった項目の数
int judge_nations(const Job& o);
int judge_earth(const Job& o);       // 大地の歴史の17項目
int judge_plates(const Job& o);      // 地球のプレートの形と板から、力の釣り合いの式が実際の動きを出せるか
int judge_climate();                 // 地球の地形での、気候・植生・川
