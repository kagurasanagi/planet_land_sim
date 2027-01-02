// 氷床（planet/ice.py）
#pragma once
#include "mesh.h"

class CoarseIce {
public:
    const Mesh& m;
    std::vector<double> km2;
    explicit CoarseIce(int f = 32);
    // 中身は planet/ice.py の CoarseIce にそろえる（grow）
};
