// 地球の地形（data/earth_topo_05deg.npz と data/earth_climate.npz）。気候や氷が、地球の値になるかを確かめるのに使う
#pragma once
#include "climate.h"
#include "npz.h"

std::filesystem::path data_dir();
std::vector<float> earth_topo(int f);                                              // NOAA ETOPO を0.5度に間引いたものから、格子 f の標高 m
// 南極とグリーンランドの氷を取り除き、地面が浮き上がったあとの、およその高さ（自分で決めた、ならした値）
std::vector<float> bare_earth(std::vector<float> z, const Mesh& m);
// 地球の緯度ごとの年平均気温 ℃（海面の高さに直した、およその値）。南緯85度から10度ごと
inline const std::vector<double> ZONAL_LAT{-85, -75, -65, -55, -45, -35, -25, -15, -5, 5, 15, 25, 35, 45, 55, 65, 75, 85};
inline const std::vector<double> ZONAL_T{-30, -20, -5, 3, 10, 16.5, 21.5, 25, 26.5, 26.5, 26.5, 23.5, 17, 9.5, 2, -6, -13.5, -17.0};
Mask sea_of(const std::vector<float>& z);                                          // 0m 以下の所
