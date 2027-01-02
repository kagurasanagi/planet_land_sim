// 球面の三角格子。planet/mesh.py と同じ番号の付け方、同じ値
#pragma once
#include <algorithm>
#include <array>
#include <memory>
#include <span>
#include <thread>
#include <vector>

#include "gpu.h"
#include "num.h"

struct F3 { float x = 0, y = 0, z = 0; };

// 0〜n-1 を、CPU のスレッドに分けて計算する。f(始まり, 終わり)。最大7つ
template <class F> void parallel(int64_t n, F f) {
    int64_t k = std::clamp<int64_t>(std::min<int64_t>(n / 4096, (int64_t)std::thread::hardware_concurrency() - 1), 1, 7);
    std::vector<std::jthread> t;
    for (int64_t i = 1; i < k; i++) t.emplace_back(f, n * i / k, n * (i + 1) / k);
    f((int64_t)0, n / k);
}

struct Mesh {
    int f = 0;
    int64_t n = 0;
    std::vector<double> pos;                          // n×3
    std::vector<int32_t> nb;                          // n×6。ないところは -1
    std::vector<float> area, wid, lat, lon;           // 立体角、となりとの境の長さ（n×6、単位球）、緯度と経度（ラジアン）
    double dx = 0, dx_km = 0;
    Gpu::Buf g_pos, g_nb, g_area, g_wid;              // 同じものの、GPU の上の配列（float3, int, float, float）

    explicit Mesh(int f);
    template <class T = float> Gpu::Buf zeros() const { return gpu().buffer(n * sizeof(T)); }
    struct Spot {
        std::vector<int32_t> tri;                     // N×3
        std::vector<F3> wt;
        std::vector<int32_t> near() const;            // 重みが一番大きい点
    };
    Spot locate(const std::vector<F3>& pts) const;    // 点を囲む三角形と、重み
    std::span<const double, 3> at(int64_t c) const { return std::span<const double, 3>(&pos[c * 3], 3); }

private:
    std::vector<int32_t> seed_;
    Gpu::Buf g_seed_, g_seed_id_;
};
const Mesh& get_mesh(int f);                          // 一度作ったものを、使い回す

int64_t vid(int d, int64_t i, int64_t j, int64_t f);                 // ひし形 d の (i, j) の番号
const std::vector<int32_t>& fine_table(int f);                       // 格子 f から 2f への対応表（2f の点ごとに、もとになる2点）
// 格子 f の値（1点に w 個ずつ）を、細かい格子や粗い格子へ移す
template <class T> std::vector<T> upsample(std::vector<T> a, int f, int f2, bool nearest = false, int w = 1) {
    for (; f < f2; f *= 2) {
        auto& par = fine_table(f);
        std::vector<T> b(par.size() / 2 * w);
        parallel(par.size() / 2, [&](int64_t from, int64_t to) {
            for (int64_t i = from; i < to; i++)
                for (int k = 0; k < w; k++) {
                    T p = a[(int64_t)par[i * 2] * w + k], q = a[(int64_t)par[i * 2 + 1] * w + k];
                    b[i * w + k] = nearest ? p : std::is_same_v<T, float> ? (T)(0.5f * (p + q)) : (T)(0.5 * (double)(p + q));
                }
        });
        a = std::move(b);
    }
    return a;
}
std::vector<int32_t> coarse_ids(int f);                              // 格子 f/2 の点の、格子 f での番号
template <class T> std::vector<T> downsample(std::vector<T> a, int f, int f2, bool mean = true, int w = 1) {
    using W = std::conditional_t<std::is_same_v<T, float>, float, double>;
    for (; f > f2; f /= 2) {
        auto id = coarse_ids(f);
        const std::vector<int32_t>* nb = mean ? &get_mesh(f).nb : nullptr;
        std::vector<T> b(id.size() * w);
        for (size_t i = 0; i < id.size(); i++)
            for (int k = 0; k < w; k++) {
                W v = (W)a[(int64_t)id[i] * w + k];
                if (nb) {
                    W s = 0;
                    for (int m = 0; m < 6; m++) {
                        int32_t q = (*nb)[(int64_t)id[i] * 6 + m];
                        s += q >= 0 ? (W)a[(int64_t)q * w + k] : v;
                    }
                    v = (v + (W)0.5 * s) / (W)4;
                }
                b[i * w + k] = (T)v;
            }
        a = std::move(b);
    }
    return a;
}
