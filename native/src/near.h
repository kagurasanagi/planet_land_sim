// 近い点どうしの組を、全部さがす
#pragma once
#include <array>
#include <cstdint>
#include <vector>

// pos: n 行 × 3。距離が r 以下の組（小さい番号, 大きい番号）。組の並ぶ順も、scipy の cKDTree(pos).query_pairs(r) と同じ
std::vector<std::array<int32_t, 2>> near_pairs(const std::vector<double>& pos, double r);
