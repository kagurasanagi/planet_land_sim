// 足し算などの決まった手順。足す順まで決めてあるので、同じ種からはいつも同じ歴史になる（順は numpy に合わせてある）
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

constexpr double R_KM = 6371.0;

inline double clip(double x, double a, double b) { return x < a ? a : x > b ? b : x; }

// numpy の sum。8個ずつに分け、長ければ半分に割って足す（順に足すのと、最後の桁が違う）
template <class T> T np_sum(const T* a, int64_t n) {
    if (n < 8) {
        T r = 0;
        for (int64_t i = 0; i < n; i++) r += a[i];
        return r;
    }
    if (n <= 128) {
        T r[8];
        for (int k = 0; k < 8; k++) r[k] = a[k];
        int64_t i = 8;
        for (; i < n - n % 8; i += 8)
            for (int k = 0; k < 8; k++) r[k] += a[i + k];
        T t = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; i++) t += a[i];
        return t;
    }
    int64_t m = n / 2;
    m -= m % 8;
    return np_sum(a, m) + np_sum(a + m, n - m);
}
template <class T> T np_sum(const std::vector<T>& v) { return np_sum(v.data(), (int64_t)v.size()); }

// numpy の mean と median（32ビットの小数は、32ビットのまま計算する）
template <class T> T np_mean(const std::vector<T>& v) { return np_sum(v) / (T)v.size(); }
template <class T> T np_median(std::vector<T> v) {
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return n % 2 ? v[n / 2] : (T)((v[n / 2 - 1] + v[n / 2]) / (T)2);
}

// numpy の argsort(kind="stable")。key(i) の小さい順。大きい順は key に - を付ける
template <class F> std::vector<int64_t> np_argsort(int64_t n, F key) {
    std::vector<int64_t> o(n);
    for (int64_t i = 0; i < n; i++) o[i] = i;
    std::stable_sort(o.begin(), o.end(), [&](int64_t a, int64_t b) { return key(a) < key(b); });
    return o;
}

// numpy の x ** p。0.5 と 2 は、pow を使わない
inline double np_pow(double x, double p) { return p == 0.5 ? std::sqrt(x) : p == 2 ? x * x : std::pow(x, p); }
inline float np_pow(float x, float p) { return p == 0.5f ? std::sqrt(x) : p == 2 ? x * x : std::pow(x, p); }

inline double dot3(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline double arc_km(const double* a, const double* b) { return std::acos(clip(dot3(a, b), -1, 1)) * R_KM; }      // 球の上の距離

// B（n 行 × 24）と v（24）の積。行の数が4で割りきれないとき、最後の1〜3行だけ、足す順が違う
template <class T> std::vector<double> waves(const double* B, int64_t n, const T* v) {
    std::vector<double> r(n);
    for (int64_t i = 0; i < n; i++) {
        double p[24], s[4];
        for (int k = 0; k < 24; k++) p[k] = B[i * 24 + k] * v[k];
        auto run = [&](int from, int step) {
            double t = p[from];
            for (int k = from + step; k < 24; k += step) t += p[k];
            return t;
        };
        if (i < n - n % 4) {
            for (int k = 0; k < 24; k += 4) {
                double q = ((p[k] + p[k + 1]) + p[k + 2]) + p[k + 3];
                r[i] = k ? r[i] + q : q;
            }
        } else if (n % 2 && i == n - 1) {
            for (int k = 0; k < 4; k++) s[k] = run(k, 4);
            r[i] = (s[0] + s[2]) + (s[1] + s[3]);
        } else
            r[i] = run(0, 2) + run(1, 2);
    }
    return r;
}
