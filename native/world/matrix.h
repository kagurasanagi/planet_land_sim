// 3次元のベクトルと行列、小さな連立一次方程式（numpy の代わり）
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

struct Vec3 {
    double x = 0, y = 0, z = 0;
    double operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(const Vec3& a, double k) { return {a.x * k, a.y * k, a.z * k}; }
inline Vec3 operator/(const Vec3& a, double k) { return {a.x / k, a.y / k, a.z / k}; }
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double norm(const Vec3& a) { return std::sqrt(dot(a, a)); }

struct Mat3 {
    double a[3][3] = {};
    static Mat3 eye() { return {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}; }
    Vec3 row(int i) const { return {a[i][0], a[i][1], a[i][2]}; }
    Vec3 col(int j) const { return {a[0][j], a[1][j], a[2][j]}; }
    Mat3 T() const {
        Mat3 r;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) r.a[i][j] = a[j][i];
        return r;
    }
};
template <class F> Mat3 each(F f) {                                        // f(行, 列)
    Mat3 r;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) r.a[i][j] = f(i, j);
    return r;
}
inline Mat3 operator+(const Mat3& x, const Mat3& y) { return each([&](int i, int j) { return x.a[i][j] + y.a[i][j]; }); }
inline Mat3 operator-(const Mat3& x, const Mat3& y) { return each([&](int i, int j) { return x.a[i][j] - y.a[i][j]; }); }
inline Mat3 operator*(const Mat3& x, double k) { return each([&](int i, int j) { return x.a[i][j] * k; }); }
inline Mat3 operator*(const Mat3& x, const Mat3& y) { return each([&](int i, int j) { return dot(x.row(i), y.col(j)); }); }
inline Vec3 operator*(const Mat3& x, const Vec3& v) { return {dot(x.row(0), v), dot(x.row(1), v), dot(x.row(2), v)}; }
inline Mat3 outer(const Vec3& a, const Vec3& b) { return each([&](int i, int j) { return a[i] * b[j]; }); }

// 対称な行列の固有値（小さい順）と固有ベクトル。ヤコビ法
struct Eigen3 { double w[3]; Vec3 v[3]; };
inline Eigen3 eigh(Mat3 m) {
    Mat3 v = Mat3::eye();
    for (int turn = 0; turn < 60; turn++) {
        if (m.a[0][1] == 0 && m.a[0][2] == 0 && m.a[1][2] == 0) break;
        for (int p = 0; p < 2; p++)
            for (int q = p + 1; q < 3; q++) {
                if (m.a[p][q] == 0) continue;
                const double h = (m.a[q][q] - m.a[p][p]) / (2 * m.a[p][q]), t = (h >= 0 ? 1 : -1) / (std::abs(h) + std::sqrt(h * h + 1)), c = 1 / std::sqrt(t * t + 1), s = t * c;
                Mat3 r = Mat3::eye();
                r.a[p][p] = r.a[q][q] = c, r.a[p][q] = s, r.a[q][p] = -s;
                m = r.T() * m * r, v = v * r;
                m.a[p][q] = m.a[q][p] = 0;
            }
    }
    int o[3] = {0, 1, 2};
    std::stable_sort(o, o + 3, [&](int i, int j) { return m.a[i][i] < m.a[j][j]; });
    Eigen3 e;
    for (int k = 0; k < 3; k++) e.w[k] = m.a[o[k]][o[k]], e.v[k] = v.col(o[k]);
    return e;
}

// 連立一次方程式 A x = b（A は n×n を行の順に並べたもの）。行を入れかえるガウスの消去法
inline std::vector<double> solve(std::vector<double> A, std::vector<double> b) {
    const size_t n = b.size();
    for (size_t k = 0; k < n; k++) {
        size_t p = k;
        for (size_t i = k + 1; i < n; i++)
            if (std::abs(A[i * n + k]) > std::abs(A[p * n + k])) p = i;
        if (p != k) std::swap_ranges(&A[k * n], &A[k * n] + n, &A[p * n]), std::swap(b[k], b[p]);
        for (size_t i = k + 1; i < n; i++) {
            const double f = A[i * n + k] / A[k * n + k];
            if (f == 0) continue;
            for (size_t j = k; j < n; j++) A[i * n + j] -= f * A[k * n + j];
            b[i] -= f * b[k];
        }
    }
    for (size_t k = n; k-- > 0;) {
        for (size_t j = k + 1; j < n; j++) b[k] -= A[k * n + j] * b[j];
        b[k] /= A[k * n + k];
    }
    return b;
}

// 折れ線（numpy.interp）。外側は、端の値のまま
template <class X, class Y> double interp(double x, const X& xp, const Y& fp) {
    const size_t n = std::size(xp), j = std::upper_bound(std::begin(xp), std::end(xp), x) - std::begin(xp);
    if (j == 0) return fp[0];
    if (j == n) return fp[n - 1];
    return ((double)fp[j] - fp[j - 1]) / ((double)xp[j] - xp[j - 1]) * (x - xp[j - 1]) + fp[j - 1];
}
