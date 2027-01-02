// 侵食と堆積（planet/surface.py）
#pragma once
#include "flow.h"

struct SurfaceParams {                // 意味と決め方は planet/surface.py の SurfaceParams
    float k_river = 0.6e-6f, valley = 0.70f, head_km = 1.0f, k_ice = 2.0f, g_dep = 0.6f, diff = 0.02f, s_crit = 0.10f, wave = 0.45f, wind = 1.2e-5f, chem = 4.0e-6f, carbonate = 2.0e-5f;
    double min_sea_km2 = 4.0e5, closed_km2 = 1.0e7;
    float shelf_slope = 0.5f, fan_km = 185.0f;
};

class Surface {
public:
    const Mesh& m;
    SurfaceParams par;
    Flow flow;
    Gpu::Buf base, area, dz, t0, t1;              // 終点（int）、面積 km2、前の step の結果、途中の計算に使ってよい配列
    explicit Surface(const Mesh& m, SurfaceParams par = {});
    struct In {
        Gpu::Buf z; float sea; double dt;          // 標高 m、海面 m、年数
        Gpu::Buf precip, tmean, tz, wind, hard, sed;   // m/年、℃、その気温の標高、風（float3）、岩の侵食されやすさ、堆積物 m
        float phi = 1, phi_sea = 1, cool = 0, lapse = 5.5f;
        int ice_iters = 60, marine_iters = 80, wind_iters = 24;
    };
    // 陸の削剥の正負と、海の堆積（岩の厚さ m。正が増える）。次に step を呼ぶまで有効
    std::pair<Gpu::Buf, Gpu::Buf> step(const In& a);
    std::pair<double, double> denudation(double dt);                 // 陸の平均の削剥 mm/年、海へ出る土砂 km3/年
};
