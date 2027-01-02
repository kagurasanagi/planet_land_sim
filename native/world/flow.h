// 流れの向きと、上流の合計、川の侵食（planet/flow.py）
#pragma once
#include "mesh.h"

class Flow {
public:
    const Mesh& m;
    Gpu::Buf area_km2, rec, zfill, base, lake, keep, part;
    explicit Flow(const Mesh& m);
    // 中身は planet/flow.py の Flow にそろえる（route, accumulate, solve, erode）
};
