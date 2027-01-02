// グラフの部品: 最短経路と、つながり
#pragma once
#include <cstdint>
#include <vector>

struct Graph {                                       // 向きのないグラフ。辺 i は a[i] と b[i] をつなぐ
    std::vector<int32_t> at, to, id;                 // 点ごとの辺の始まり、行き先、辺の番号
    Graph(int64_t n, const std::vector<int32_t>& a, const std::vector<int32_t>& b);
    int64_t size() const { return (int64_t)at.size() - 1; }
};

struct Paths {
    std::vector<double> d;                           // 届かない点は無限大
    std::vector<int32_t> up;                         // 1つ前の点。始点と、届かない点は -1
};
// 始点のうち一番近いものからの最短経路（scipy の dijkstra(min_only=True) と同じ）
Paths shortest(const Graph& g, const std::vector<double>& w, const std::vector<int64_t>& from);
// つながっている点の集まりに番号を付ける（scipy の connected_components と同じ順）
int components(const Graph& g, std::vector<int32_t>& label);
