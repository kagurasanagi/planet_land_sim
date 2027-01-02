// 流れの向きと、上流の合計、川の侵食（planet/flow.py）
#pragma once
#include "mesh.h"

// 流路の木。route のあとに accumulate や erode を使う
class Flow {
public:
    const Mesh& m;
    Gpu::Buf area_km2, rec, zfill, base, lake, keep, part;             // マスの面積、次に流れるマス（終点では自分）、水面の高さ
    std::array<Gpu::Buf, 7> spare;                                     // 途中の計算に使ってよい配列（1点に4バイト）。この型の関数を呼ぶと、中身が変わる
    int levels = 0;
    explicit Flow(const Mesh& m);
    // z: 標高。base: 海など流れの終点なら1。fill: 窪地を、一番低い峠から流れ出るようにつなぐ
    Flow& route(const Gpu::Buf& z, const Gpu::Buf& base, bool fill = true);
    Gpu::Buf accumulate(const Gpu::Buf& v, Gpu::Buf out = {});         // 上流の合計（自分を含む）
    void solve(Gpu::Buf a, Gpu::Buf b, const Gpu::Buf& out);           // h_c = a_c + b_c h_rec(c) を厳密に解く。a, b は壊れる
    // 河川の侵食と堆積を dt 年ぶん進める。
    // z0: 標高。流れの終点（海）のマスには、海底ではなく水面の高さを入れておく。kq: K Q^m（m/年、勾配1のとき）。ga: G × マス面積 / 流域面積。
    // gam: マスの平均の標高と川の高さの差を、侵食の速さで割った値（年）。phi: アイソスタシーで目減りする割合（岩を1m削ると標高は phi m 下がる）。
    // z1: 出力。終わりの標高。qs: 出力。各マスを通る土砂（km2・m）。海岸のマスでは海へ出る量になる
    void erode(const Gpu::Buf& z0, const Gpu::Buf& kq, const Gpu::Buf& ga, const Gpu::Buf& gam, double dt, double phi, const Gpu::Buf& z1, const Gpu::Buf& qs, int iters = 5);

private:
    std::vector<Gpu::Buf> anc_;                                        // 2^k 歩先のマス。終点より先は -1
    Gpu::Buf sum_[2], room_, flag_;                                    // 足し算（64ビット）、湖の空き、くり返しを続ける印
    std::vector<int> guess_;
    void run(const char* k, const std::vector<Gpu::Buf>& b, const std::vector<Gpu::Num>& v = {}) { gpu().run(k, (uint32_t)m.n, b, v); }
    void lakes(const Gpu::Buf& z0), trap(const Gpu::Buf& s, double phi);
};
