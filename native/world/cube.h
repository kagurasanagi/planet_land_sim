// 格子の値を、立方体の6面の画像（Direct3D のキューブマップと同じ向き）へ写す
#pragma once
#include "mesh.h"

std::vector<F3> cube_points(int n, int face);         // 1面 n×n の画素の向き（単位ベクトル）

class Cube {
public:
    const int n;
    const Mesh::Spot spot;                            // 画素ごとの、囲む3点と重み
    static const Cube& get(int f, int n);             // 格子 f から、1面 n×n へ。一度作ったものを使い回す
    static void forget();                             // 使い回すために持っているものを捨てる（大きいので）

    template <class F> std::vector<float> linear(F a) const {          // a(点の番号): 値
        std::vector<float> r(spot.wt.size());
        parallel(r.size(), [&](int64_t from, int64_t to) {
            for (int64_t i = from; i < to; i++) {
                const int32_t* t = &spot.tri[i * 3];
                const F3& w = spot.wt[i];
                r[i] = (float)a(t[0]) * w.x + (float)a(t[1]) * w.y + (float)a(t[2]) * w.z;
            }
        });
        return r;
    }
    template <class F> auto nearest(F a) const {
        std::vector<std::decay_t<decltype(a(0))>> r(near_.size());
        parallel(r.size(), [&](int64_t from, int64_t to) { for (int64_t i = from; i < to; i++) r[i] = a(near_[i]); });
        return r;
    }

private:
    const std::vector<int32_t> near_;
    Cube(int f, int n);
};

// 画像に入れる形に刻む
constexpr double Z_STEP = 2;                          // 標高の刻み m
template <class T> uint8_t u8(T v, T k = 1) { return std::isnan(v) ? 0 : (uint8_t)std::clamp(std::nearbyint(v * k), (T)0, (T)255); }
inline int16_t height(float z) { return (int16_t)std::clamp(std::nearbyint(z / (float)Z_STEP), -32000.0f, 32000.0f); }
inline int16_t temp16(float t) { return (int16_t)std::clamp(std::nearbyint(t * 100), -32000.0f, 32000.0f); }
template <class T> uint8_t rain8(T p) { return u8((T)std::sqrt(std::clamp(p, (T)0, (T)6.5)) * 100); }      // 年降水量 m。少ない所ほど細かく刻む
template <class T, class F> auto each(const std::vector<T>& v, F f) {
    std::vector<std::decay_t<decltype(f(v[0]))>> r(v.size());
    parallel(r.size(), [&](int64_t from, int64_t to) { for (int64_t i = from; i < to; i++) r[i] = f(v[i]); });
    return r;
}
