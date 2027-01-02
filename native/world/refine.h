// 最後の時代の地形を細かくする（planet/refine.py）
#pragma once
#include <map>
#include <optional>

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
    double water(), land_frac(), land_at(double sea);          // 海水の量 km3、陸の割合

    void grow(int f2, double amp = 1);            // 格子を f2 に細かくし、その格子で初めて表せる大きさの起伏を加える
    void set_sea(double max_drop = 300);          // 目的の時代の海面を決める
    void climate(int fc, double warm);            // 気候を格子 fc で計算し直す。warm: 地球の今より何℃暖かいか
    void evolve(double dt, int steps, double cool = 0, double sea = 0, int ice_iters = 40);

private:
    uint32_t seed_;
    double land_;
    Say say_;
    Transfer tr_;
    Gpu::Buf kind_, age_, orogt_, wind_;          // 大陸なら1、海底の年齢と造山からの時間（百万年）、風
    std::vector<float> fdir_;                     // しゅう曲や海嶺の向き（n×3）
    std::optional<Surface> surface_;
};
// 途中の絵を作るための呼び出し: (r, 見出し, 寒さ ℃, 海面 m)
using OnFrame = std::function<void(Refiner&, const std::string&, double, double)>;
Refiner refine(const Store& tect, uint32_t seed, int f_end = 1024, double land = 0.31, Say say = {}, OnFrame show = {});
Store run_terrain(const Store& tect, uint32_t seed, int f_end, double land, Say say, OnFrame show);    // terrain.npz と同じ中身
