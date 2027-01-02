// 最後の時代の地形を細かくする（planet/refine.py）
#pragma once
#include <map>

#include "say.h"
#include "store.h"
#include "surface.h"

class Transfer {                                  // GPU の上の、格子の変換（float）
public:
    Gpu::Buf up(Gpu::Buf a, int f, int f2), down(Gpu::Buf a, int f, int f2);
private:
    std::map<int, Gpu::Buf> par_, idx_;
};
Gpu::Buf smooth(const Mesh& m, const Gpu::Buf& a, int n);

class Refiner {
public:
    int f;
    Gpu::Buf z, sed, hard, up, t, tz, p;         // 標高、堆積物 m、岩、隆起 m/年、気温とその標高、雨 m/年
    double drop = 120;                            // 氷期に海面が下がる高さ m
    Refiner(const Store& tect, uint32_t seed, double land, Say say);
    double water(), land_frac(), land_at(double sea);
};
// 途中の絵を作るための呼び出し: (r, 見出し, 寒さ ℃, 海面 m)
using OnFrame = std::function<void(Refiner&, const std::string&, double, double)>;
Refiner refine(const Store& tect, uint32_t seed, int f_end = 1024, double land = 0.31, Say say = {}, OnFrame show = {});
Store run_terrain(const Store& tect, uint32_t seed, int f_end, double land, Say say, OnFrame show);    // terrain.npz と同じ中身
