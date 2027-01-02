// 気候。見本は tools/golden_c.py climate（npz）
#include <chrono>

#include "climate.h"
#include "curve.h"
#include "diff.h"
#include "npz.h"
#include "sparse.h"

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static std::vector<F3> vectors(const Array& a) {
    std::vector<F3> r(a.size() / 3);
    for (size_t i = 0; i < r.size(); i++) r[i] = {(float)a.at(i * 3), (float)a.at(i * 3 + 1), (float)a.at(i * 3 + 2)};
    return r;
}
static std::vector<float> flat(const std::vector<F3>& a) { return {&a[0].x, &a[0].x + a.size() * 3}; }
static Mask sea(const std::vector<float>& z) {
    Mask r;
    for (float v : z) r.push_back(v <= 0);
    return r;
}

// 部品ごと。同じ入力で、同じ答えになるか
static Test parts("climate.parts", [](Check& c) {
    for (auto& f : files("climate_")) {
        Store g = load_npz(f);
        ClimateParams par;
        par.years = 3;
        Climate C(par);
        auto z = as_list<float>(g["z"]);
        auto u = vectors(g["u"]);
        diff(c, "日射", C.insolation(g["day"].at(0)), g["sun"], 1e-3, 1e-4);
        double t = now();
        auto flow = C.ocean_currents(u, sea(z));
        printf("    海流 %.3f 秒\n", now() - t);
        double most = 0;
        for (double v : as_list<double>(g["psi"])) most = std::max(most, std::abs(v));
        diff(c, "流線関数", C.psi, g["psi"], most * 1e-10, most * 1e-11);
        diff(c, "海流の熱", flow, g["flow"], 1e-3, 1e-5);
        diff(c, "風の熱", C.air_heat(u), g["air"], 1e-3, 1e-4);
        auto T = as_list<float>(g["T_sl"]);
        auto [p, itcz] = C.pressure(&T[6 * C.m.n]);
        diff(c, "気圧", gpu().list<float>(p), g["p6"], 1e-3, 1e-4);
        c.number("熱帯収束帯", itcz, g["itcz"].at(0), 1e-9);
    }
});

static Test whole("climate.run", [](Check& c) {
    for (auto& f : files("climate_")) {
        Store g = load_npz(f);
        ClimateParams par;
        par.years = 3;
        Climate C(par);
        auto z = as_list<float>(g["z"]);
        double t = now();
        auto y = C.run(z, sea(z));
        printf("    1年目から3年目まで %.1f 秒\n", now() - t);
        diff(c, "気温", y.T_sl, g["T_sl"], 0.02, 0.002), diff(c, "雨 mm/日", y.P, g["P"], 0.1, 0.005), diff(c, "風", y.U, g["U"], 0.1, 0.005), diff(c, "気圧", y.slp, g["slp"], 0.05, 0.005);
        diff(c, "土の水分", y.soil, g["soil"], 0.02, 0.001), diff(c, "水蒸気", y.W, g["W"], 0.2, 0.01);
    }
});

static Test coarse("climate.coarse", [](Check& c) {
    for (auto& f : files("coarse_")) {
        Store g = load_npz(f);
        auto z = as_list<float>(g["z"]);
        ClimateParams par;
        while (10 * par.f * par.f + 2 < (int)z.size()) par.f *= 2;
        Climate C(par);
        coarse_annual(C, z, sea(z));
        double t = now();
        auto a = coarse_annual(C, z, sea(z), g["warm"].at(0));
        printf("    格子 %d: %.2f 秒\n", par.f, now() - t);
        diff(c, "気温", a.t, g["t"], 1e-3, 1e-4), diff(c, "雨 m/年", a.p, g["p"], 0.02, 0.001), diff(c, "風", flat(a.u), g["u"], 0.05, 0.002);
    }
});

// 見本のいらないもの: 補間の式と、連立一次方程式の残り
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
