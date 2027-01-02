// 気候の部品: 補間の式と、連立一次方程式の残り。気候そのものは、judge climate で地球と比べる
#include "climate.h"
#include "curve.h"
#include "check.h"
#include "sparse.h"

static Test math("climate.math", [](Check& c) {
    const curve::Spline s({0, 14, 31, 46, 62, 76, 90}, {2.0, 4.0, 6.85, 1.0, -8.0, -4.0, 0.0});       // scipy の CubicSpline(bc_type=((1, 0), (1, 0))) の値
    const double x[] = {0, 5, 14, 22.5, 40, 61.99, 70, 90}, y[] = {2.0, 2.2980259228759548, 4.0, 6.11496369891122, 4.3701701244684585, -7.998645595971332, -6.678416770993911, -4.440892098500626e-16};
    for (int i = 0; i < 8; i++) c.number("スプライン", s(x[i]), y[i], 1e-13);
    c.number("折れ線", curve::interp(1.5, {0, 1, 2}, {5, 6, 8}), 7), c.number("折れ線の外", curve::interp(9, {0, 1, 2}, {5, 6, 8}), 8);
    const Mesh& m = get_mesh(32);
    Mask in(m.n);
    std::vector<double> a(m.n * 6), d(m.n), b(m.n);
    for (int64_t i = 0; i < m.n; i++) {
        in[i] = std::sin(3 * m.lon[i]) + m.lat[i] < 1.2, b[i] = std::cos(i * 0.7);
        for (int k = 0; k < 6; k++)
            if (m.nb[i * 6 + k] >= 0) a[i * 6 + k] = 1 + 0.3 * std::sin(i + k), d[i] -= a[i * 6 + k];
    }
    auto r = solve_cells(m, in, a, d, b);
    for (int64_t i = 0; i < m.n; i++) {
        double e = in[i] ? d[i] * r[i] - b[i] : r[i];
        for (int k = 0; k < 6; k++)
            if (m.nb[i * 6 + k] >= 0 && in[i]) e += a[i * 6 + k] * r[m.nb[i * 6 + k]];
        c.number("方程式の残り", e, 0, 1e-10);
    }
});
