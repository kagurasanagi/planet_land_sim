// 試験に使う、なめらかな起伏と細かいがたつきのある地形（tests/test_flow.py の terrain と同じ値）
#pragma once
#include "mesh.h"
#include "rng.h"

inline std::vector<float> terrain(const Mesh& m, uint64_t seed) {
    Rng r({seed});
    std::vector<double> z(m.n);
    for (int k = 1; k < 40; k++) {
        double d[3];
        for (double& x : d) x = r.normal() * (2 + k);
        const double at = r.uniform(0, 6), w = 1 + 0.15 * k;
        parallel(m.n, [&](int64_t from, int64_t to) {
            for (int64_t c = from; c < to; c++) z[c] += std::sin(dot3(&m.pos[c * 3], d) + at) / w;
        });
    }
    std::vector<float> out(m.n);
    for (int64_t c = 0; c < m.n; c++) out[c] = (float)(z[c] * 500 + r.uniform(0, 80));
    return out;
}
inline double quantile(std::vector<float> z, double q) {
    std::sort(z.begin(), z.end());
    const double x = q * (z.size() - 1);
    const size_t i = (size_t)x;
    return z[i] + (x - i) * (z[std::min(i + 1, z.size() - 1)] - z[i]);
}
