// 実際の地球の地形（planet/earth.py）。計算が地球の値になるかを確かめる道具と試験で使う
#pragma once
#include <vector>

// NOAA ETOPO を0.5度に間引いた data/earth_topo_05deg.npz から、格子 f の標高 m を作る。data は、いまのフォルダーから上へ探す
std::vector<float> earth_topo(int f);
