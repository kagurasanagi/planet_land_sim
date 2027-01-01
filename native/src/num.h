// numpy と同じ答えになる、足し算など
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
