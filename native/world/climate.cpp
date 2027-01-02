// 気候（GPU）。地形から月ごとの気温・風・降水を求める
//   気温: 季節つき2次元エネルギー収支モデル（North & Coakley 1979 の系統）。海と陸で熱容量が違い、氷で反射率が上がる
//   風  : 緯度帯の気圧（熱帯収束帯・亜熱帯高圧帯・寒帯低圧帯）＋気温差による気圧（季節風）から、摩擦つき地衡風
//   海流: 風の回転力による循環（Stommel 1948）。西岸の暖流と東岸の寒流を作り、気温の式で熱を運ぶ
//   降水: 水蒸気の輸送を解く。雨の強さは相対的な湿り具合の指数関数（Bretherton et al. 2004）、
//         山の風上で増え、風下は乾く（Smith & Barstad 2004 の考え方を格子幅に合わせて簡単にしたもの）
#include "climate.h"

#include "curve.h"
#include "setting.h"
#include "sparse.h"

namespace {
constexpr double R_M = R_KM * 1000.0, YEAR = 365.0 * 86400.0;
constexpr double CAP_LAND = 0.9e7;                 // 陸と大気の熱容量 J/m2/K
constexpr double RAD = M_PI / 180;

// 水蒸気の式の係数。地球の地形で、緯度平均と各地の降水量に合うように決めた。並びは climate.hlsl の MOIST と同じ
struct Moist {
    float kd = 2.9e6;                              // 渦による拡散 m2/s
    float eddy = 0.47;                             // 中緯度の低気圧による拡散の上乗せ
    float jet = 1.15;                              // 上空の西風 m/s
    float low = 1.3;                               // 地表の風のうち水蒸気を運ぶ割合
    float rate = 14.5;                             // 雨の強さの指数
    float crit = 0.20;                             // 雨が強まる湿り具合
    float front = 0.50;                            // 温帯低気圧の雨
    float sub = 1.0e-6, sub_lo = 0.56, sub_hi = 3.0;     // 上昇・下降で雨が増減する目安 1/s と、その範囲
    float oro = 0.06;                              // 斜面で雨になる割合
    float evap = 0.63;
    float storm = 9.8;                             // 低気圧が発達する気温の傾き K/1000km
    float turn = 4.7;                              // 極へ向かう風で空気が上がる目安 m/s
    float wet = 0.40;                              // 陸の蒸発の割合
    float life = 3.0;                              // 水蒸気が雨になるまでの最短の日数
    float side = 2.0;                              // 低気圧の発達で、東西の気温の傾きが南北に比べて効く割合
    float gust = 9.0;                              // 低気圧の風が海の蒸発を増やす分 m/s
    float bake = 6.3;                              // 乾ききった土の上で、夏の空気が暖まる分 K
    float dry = 0.68;                              // 低気圧の雨のうち、平均の風の下降に消されない割合
};
const Moist MP;
std::vector<Gpu::Num> moist(std::initializer_list<Gpu::Num> more = {}) {
    const float* p = &MP.kd;
    std::vector<Gpu::Num> r(p, p + sizeof(Moist) / 4);
    r.insert(r.end(), more);
    return r;
}
// 気圧の形: 熱帯収束帯の深さ hPa と幅 度、陸と海の気温差が気圧に変わる割合 hPa/K、収束帯が暖かい所へ寄る割合、暖かさを選ぶ幅 K、亜熱帯高圧帯の強さ hPa
constexpr double TROUGH = 9.0, WIDTH = 22.0, HEAT = 2.15, SEEK = 0.72, HIGH = 6.85;
constexpr float WARM = 0.40f;

// となりへ向かうベクトル
std::array<double, 3> toward(const Mesh& m, int64_t c, int32_t q) { return {m.pos[q * 3ll] - m.pos[c * 3], m.pos[q * 3ll + 1] - m.pos[c * 3 + 1], m.pos[q * 3ll + 2] - m.pos[c * 3 + 2]}; }
std::array<double, 2> east(const Mesh& m, int64_t c) {                 // 東向き（z の成分は 0）
    const double x = m.pos[c * 3], y = m.pos[c * 3 + 1], l = std::sqrt(x * x + y * y) + 1e-9;
    return {-y / l, x / l};
}
}  // namespace

ClimateParams here(int f, bool star) {
    ClimateParams p;
    p.f = f, p.obliquity = HERE.tilt;
    if (star) p.solar *= HERE.star;
    return p;
}

Climate::Climate(ClimateParams p) : par(p), m(get_mesh(p.f)), edge_(m.n * 6, 1.0), lat_(gpu().array(m.lat)) {
    std::vector<double> sw(m.n * 6);
    double most = 0;
    for (int64_t c = 0; c < m.n; c++) {
        double s = 0;
        for (int64_t i = c * 6; i < c * 6 + 6; i++) {
            if (m.nb[i] < 0) continue;
            auto d = toward(m, c, m.nb[i]);
            edge_[i] = std::sqrt(dot3(d.data(), d.data()));
            s += sw[i] = m.wid[i] / edge_[i] / m.area[c];
        }
        most = std::max(most, s);
    }
    std::vector<float> w(m.n * 6);
    for (size_t i = 0; i < w.size(); i++) w[i] = (float)(sw[i] * (0.8 / most));
    sw_ = gpu().array(w);
}

void Climate::smooth(Gpu::Buf& a, Gpu::Buf& b, int n) const {
    for (; n > 0; n--) {
        gpu().run("k_air_smooth", m.n, {m.g_nb, sw_, a, b});
        std::swap(a, b);
    }
}

// ---- 日射 ----
std::vector<float> Climate::insolation(double day) const {
    const double lam = 2 * M_PI * (day - 80.0) / 365.0, dec = std::asin(std::sin(par.obliquity * RAD) * std::sin(lam));
    const double r = 1 + par.ecc * std::cos(lam - 283.0 * RAD), k = par.solar / M_PI * r * r, td = std::tan(dec), sd = std::sin(dec), cd = std::cos(dec);
    std::vector<float> q(m.n);
    parallel(m.n, [&](int64_t from, int64_t to) {
        for (int64_t c = from; c < to; c++) {
            const float la = m.lat[c];
            const double h = std::acos(clip(-std::tan(std::clamp(la, -1.5707f, 1.5707f)) * td, -1, 1));
            q[c] = (float)std::max(k * (h * std::sin(la) * sd + std::cos(la) * cd * std::sin(h)), 0.0);
        }
    });
    return q;
}

// ---- 気圧と風 ----
std::pair<Gpu::Buf, double> Climate::pressure(const float* t) const {
    // なめらかな緯度平均
    constexpr int BINS = 60, NL = 72;
    std::vector<double> sum(BINS), all(BINS), mid(BINS), zon(BINS);
    for (int64_t c = 0; c < m.n; c++) {
        const int k = std::clamp((int)((m.pos[c * 3 + 2] + 1) / 2 * BINS), 0, BINS - 1);
        sum[k] += t[c] * m.area[c], all[k] += m.area[c];
    }
    for (int k = 0; k < BINS; k++) sum[k] /= all[k], mid[k] = (k + 0.5) / BINS * 2 - 1;
    for (int k = 0; k < BINS; k++)
        for (int j = -2; j <= 2; j++) zon[k] += sum[std::clamp(k + j, 0, BINS - 1)] * (1.0 / 5);

    // 熱帯収束帯は、その経度で一番暖かい緯度に寄る（夏の大陸では内陸へ入り、季節風になる）
    auto turn = [&](int64_t c) { return (m.lon[c] + (float)M_PI) / (float)(2 * M_PI) * (float)NL; };
    auto trop = [&](int64_t c) { return std::abs(m.pos[c * 3 + 2]) < 0.56; };
    float top[NL];
    std::fill(top, top + NL, -1e9f);
    for (int64_t c = 0; c < m.n; c++)
        if (trop(c)) top[(int)turn(c) % NL] = std::max(top[(int)turn(c) % NL], t[c]);
    double wx[NL] = {}, w[NL] = {}, g[29], gs = 0, mean = 0;
    for (int64_t c = 0; c < m.n; c++) {
        if (!trop(c)) continue;
        const int k = (int)turn(c) % NL;
        const float v = std::exp((t[c] - top[k]) / WARM) * m.area[c];
        wx[k] += v * m.pos[c * 3 + 2], w[k] += v;
    }
    for (int i = 0; i < 29; i++) gs += g[i] = std::exp(-0.5 * ((i - 14) / 3.5) * ((i - 14) / 3.5));
    std::vector<double> at(NL + 2), loc(NL + 2);                          // 両端に、反対側の端の値を1つずつ足しておく
    for (int k = 0; k < NL; k++) {
        for (int i = 0; i < 29; i++) {
            const int q = (k + i - 14 + NL) % NL;
            loc[k + 1] += wx[q] / w[q] * (g[i] / gs);
        }
        mean += loc[k + 1] / NL;
    }
    loc[0] = loc[NL], loc[NL + 1] = loc[1];
    for (int k = 0; k < NL + 2; k++) at[k] = k - 1;
    const double itcz = std::asin(mean) * 0.8;
    static const curve::Spline band({0, 14, 31, 46, 62, 76, 90}, {2.0, 4.0, HIGH, 1.0, -8.0, -4.0, 0.0});

    auto a = gpu().buffer(m.n * 4, t), b = m.zeros();
    smooth(a, b, (int)(14 * (120 / m.dx_km) * (120 / m.dx_km)));
    auto ts = gpu().list<float>(a);
    std::vector<float> p(m.n);
    parallel(m.n, [&](int64_t from, int64_t to) {
        for (int64_t c = from; c < to; c++) {
            const double itc = std::asin(clip((0.95 - SEEK) * mean + SEEK * curve::interp(turn(c) - 0.5f, at, loc), -1, 1));
            const double la = m.lat[c] * (float)(180 / M_PI) - 0.45 * (itcz / RAD), eq = (m.lat[c] - itc) / RAD;
            const double pz = band(std::min(std::abs(la), 90.0)) - TROUGH * std::exp(-(eq / WIDTH) * (eq / WIDTH));
            p[c] = (float)(pz - HEAT * (ts[c] - curve::interp(m.pos[c * 3 + 2], mid, zon)));
        }
    });
    gpu().write(a, p.data());
    smooth(a, b, 6);
    return {a, itcz};
}

Climate::Wind Climate::wind(const float* t, const Gpu::Buf& ocean) const {
    auto [p, itcz] = pressure(t);
    auto u = m.zeros<F3>();
    gpu().run("k_wind", m.n, {m.g_pos, m.g_nb, p, ocean, u});
    return {u, p, itcz};
}

// 温帯低気圧の強さ（約1でふつうの通り道）
Gpu::Buf Climate::storms(const float* t) const {
    const int n = (int)(14 * (120 / m.dx_km) * (120 / m.dx_km));
    auto a = gpu().buffer(m.n * 4, t), b = m.zeros(), st = m.zeros();
    smooth(a, b, n);
    gpu().run("k_storm", m.n, {m.g_pos, m.g_nb, a, st}, moist());
    smooth(st, b, n);
    return st;
}

// ---- 海流 ----
// 年平均の風から流線関数を解き、隣へ運ぶ熱の係数にする
std::vector<float> Climate::ocean_currents(const std::vector<F3>& u, const Mask& ocean) {
    constexpr double DRAG = 5.0e-6, H = 500.0;                            // 海底の摩擦 1/s、風の力を受ける層の厚さ m
    const int64_t n = m.n;
    std::vector<std::array<float, 3>> tau(n);                              // N/m2
    for (int64_t c = 0; c < n; c++) {
        const float s = (float)(1.3e-3 * 1.2) * std::sqrt(u[c].x * u[c].x + u[c].y * u[c].y + u[c].z * u[c].z);
        tau[c] = {s * u[c].x, s * u[c].y, s * u[c].z};
    }
    // r ∇²ψ + (2Ω/R) ∂ψ/∂λ(東向き) = curl τ / ρH
    std::vector<double> A(n * 6), diag(n), rhs(n);
    parallel(n, [&](int64_t from, int64_t to) {
        for (int64_t c = from; c < to; c++) {
            const double* x = &m.pos[c * 3];
            const double area = m.area[c], beta = 1.458e-4 * std::sqrt(1 - x[2] * x[2]) / R_M;
            auto e = east(m, c);
            double curl = 0, lap = 0, slope = 0, up = 0;
            for (int64_t i = c * 6; i < c * 6 + 6; i++) {
                const int32_t q = m.nb[i];
                if (q < 0) continue;
                auto d = toward(m, c, q);
                for (double& v : d) v /= edge_[i];
                const double tang[3] = {x[1] * d[2] - x[2] * d[1], x[2] * d[0] - x[0] * d[2], x[0] * d[1] - x[1] * d[0]};      // 境に沿う向き（反時計回り）
                double s = 0;
                for (int k = 0; k < 3; k++) s += (tau[c][k] + tau[q][k]) * 0.5f * tang[k];
                curl += s * m.wid[i];
                const double l = DRAG * (m.wid[i] / edge_[i] / area / (R_M * R_M));
                const double b = beta * (2.0 / 6 * (d[0] * e[0] + d[1] * e[1]) / edge_[i] / R_M);      // 東向きの微分。西岸の流れが細く残るよう、西の壁側は風上差分にする
                A[i] = l + b + std::abs(b) * 0.6;
                lap += l, slope += b, up += std::abs(b) * 0.6;
            }
            diag[c] = -lap - slope - up, rhs[c] = curl / area / R_M / (1025.0 * H);
        }
    });
    psi.assign(n, 0);
    if (std::count(ocean.begin(), ocean.end(), 0) < n - 100) psi = solve_cells(m, ocean, A, diag, rhs);
    std::vector<float> coef(n * 6);
    for (int64_t c = 0; c < n; c++) {
        if (!ocean[c]) continue;
        const int w = m.nb[c * 6 + 5] < 0 ? 5 : 6;
        for (int k = 0; k < w; k++) {
            const int32_t q = m.nb[c * 6 + k];
            if (!ocean[q]) continue;
            // 境の両端（三角形の中心）のψの差 = 通る水の量 m2/s。外向きが正（u = k×∇ψ）
            const double c1 = (psi[c] + psi[q] + psi[m.nb[c * 6 + (k + 1) % w]]) / 3, c0 = (psi[c] + psi[q] + psi[m.nb[c * 6 + (k + w - 1) % w]]) / 3;
            coef[c * 6 + k] = (float)std::min(std::max(c1 - c0, 0.0) / (m.area[c] * (R_M * R_M)) * 1025 * 3990 * 120.0, 900.0);          // 上から120mが熱を運ぶ
        }
    }
    return coef;
}

// 風が隣のマスから運び込む熱の係数（中緯度の西風で大陸の西岸が暖かくなる）
std::vector<double> Climate::air_heat(const std::vector<F3>& u) const {
    std::vector<std::array<double, 3>> v(m.n);
    for (int64_t c = 0; c < m.n; c++) {
        const float y = (std::abs(m.lat[c]) - 0.87f) / 0.33f, jet = 9.0f * std::exp(-(y * y));
        auto e = east(m, c);
        v[c] = {0.5f * u[c].x + e[0] * jet, 0.5f * u[c].y + e[1] * jet, 0.5f * u[c].z};
    }
    std::vector<double> r(m.n * 6);
    for (int64_t c = 0; c < m.n; c++)
        for (int64_t i = c * 6; i < c * 6 + 6; i++) {
            const int32_t q = m.nb[i];
            if (q < 0) continue;
            auto d = toward(m, c, q);
            double s = 0;
            for (int k = 0; k < 3; k++) s += (v[c][k] + v[q][k]) * 0.5 * d[k];
            r[i] = std::max(-s / edge_[i], 0.0) * m.wid[i] / (m.area[c] * (float)R_M) * par.air;
        }
    return r;
}

// ---- 本体 ----
Climate::Year Climate::run(const std::vector<float>& z, const Mask& ocean, bool currents, double warm, bool moist) {
    auto& g = gpu();
    const int64_t n = m.n;
    std::vector<float> D(n), t(n), sl(n), high(n), cf(n * 6);
    for (int64_t c = 0; c < n; c++) {
        // 熱の輸送 W/m2/K。海と陸、緯度で変える（Zhuang et al. 2017 の2次元EBMと同じ形）
        const float la = m.lat[c], s = std::sin(la), a = std::abs(s);
        D[c] = ocean[c] ? 0.65f + (float)(par.d_ocean - 0.65) * std::pow(a, 3.0f) : 0.65f + (float)(par.d_land - 0.65) * a;
        if (std::abs(la) < 0.45f) {
            const float k = std::cos(la / 0.45f * (float)M_PI / 2.0f);
            D[c] *= 1.0f + 0.45f * (k * k);
        }
        t[c] = 28.0f - 48.0f * (s * s), sl[c] = s, high[c] = std::max(z[c], 0.0f);
    }
    double most = 0;
    for (int64_t c = 0; c < n; c++) {
        double s = 0;
        for (int64_t i = c * 6; i < c * 6 + 6; i++) {
            if (m.nb[i] < 0) continue;
            const double v = m.wid[i] / edge_[i] / m.area[c] * (0.5f * (D[c] + D[m.nb[i]]));
            cf[i] = (float)v, s += v;
        }
        most = std::max(most, s);
    }
    std::vector<int32_t> oc(ocean.begin(), ocean.end());
    for (auto& v : oc) v = v != 0;
    auto g_oc = g.array(oc), cond = g.array(cf), adv = m.zeros<std::array<float, 6>>(), t0 = g.array(t), t1 = m.zeros(), qf = m.zeros(), g_z = g.array(high), g_sl = g.array(sl), qc = m.zeros();
    const int steps = (int)std::ceil(YEAR / (CAP_LAND / (most + 900.0) * 0.95) / 480) * 480, sm = steps / 12;
    std::vector<Gpu::Buf> q;
    for (int k = 0; k < 48; k++) q.push_back(g.array(insolation((k + 0.5) * 365 / 48)));
    const std::vector<Gpu::Buf> go[2] = {{m.g_nb, cond, adv, g_oc, g_z, g_sl, qc, qf, t0, t1}, {m.g_nb, cond, adv, g_oc, g_z, g_sl, qc, qf, t1, t0}};
    const std::vector<Gpu::Num> num{par.olr_a - warm * par.olr_b, par.olr_b, YEAR / steps};
    Year y;
    y.months = 12;
    for (int year = 0; year < par.years; year++) {
        y.T_sl.assign(12 * n, 0);
        for (int mo = 0; mo < 12; mo++)
            for (int part = 0; part < 4; part++) {
                g.copy(qc, q[mo * 4 + part]);
                for (int k = 0; k < sm / 40 * 10; k++) g.run("k_ebm", n, go[k % 2], num);
                g.read(t0, t.data());
                for (int64_t c = 0; c < n; c++) y.T_sl[mo * n + c] += t[c] / 4.0f;
            }
        if (currents && (year == par.years / 3 || year == 2 * par.years / 3)) {
            std::vector<F3> u(n);
            for (int mo = 0; mo < 12; mo++) {
                auto w = g.list<F3>(wind(&y.T_sl[mo * n], g_oc).u);
                for (int64_t c = 0; c < n; c++) u[c].x += w[c].x, u[c].y += w[c].y, u[c].z += w[c].z;
            }
            for (F3& v : u) v.x /= 12.0f, v.y /= 12.0f, v.z /= 12.0f;
            auto flow = ocean_currents(u, ocean);
            auto air = air_heat(u);
            for (size_t i = 0; i < flow.size(); i++) flow[i] = (float)std::min(flow[i] + air[i], 1500.0);
            g.write(adv, flow.data());
        }
    }
    y.T = y.T_sl;
    for (size_t i = 0; i < y.T.size(); i++) y.T[i] -= (float)par.lapse * high[i % n] / 1000.0f;
    if (moist) moisture(y, g_z, g_oc, {});
    return y;
}

void Climate::moisture(Year& y, const Gpu::Buf& z, const Gpu::Buf& ocean, const Days& o) {
    auto& g = gpu();
    const int64_t n = m.n;
    const int nm = y.months, warmup = o.init ? 0 : 2;
    std::vector<float> w(n), all(n * 6);
    for (int64_t c = 0; c < n; c++) w[c] = 12.0f * std::exp(0.06f * y.T[c]);
    auto w0 = g.array(w), w1 = m.zeros(), soil = m.zeros(), pr = m.zeros(), inflow = m.zeros<std::array<float, 6>>(), dif = m.zeros<std::array<float, 6>>();
    auto leave = m.zeros(), div = m.zeros(), lift = m.zeros(), um = m.zeros<F3>(), tmp = m.zeros();
    g.write(soil, std::vector<float>(n, 0.5f).data());
    std::vector<Wind> winds;
    std::vector<Gpu::Buf> air;
    for (int k = 0; k < nm; k++) {
        winds.push_back(wind(&y.T_sl[k * n], ocean));
        // 水蒸気の柱の気温。山のマスでも、まわりの低い空気がかなり残っているので、標高の影響は半分にする
        for (int64_t c = 0; c < n; c++) w[c] = 0.5f * (y.T[k * n + c] + y.T_sl[k * n + c]);
        air.push_back(g.array(w));
    }
    for (auto* v : {&y.P, &y.slp, &y.W, &y.soil}) v->resize(nm * n);
    y.U.resize(nm * n * 3);
    for (int turn = -warmup; turn < nm; turn++) {
        const int k = (turn + 2 * nm) % nm;                               // はじめの2回は、最後の2か月を慣らしに解く
        if (o.init) g.write(w0, &o.init->W[k * n]), g.write(soil, &o.init->soil[k * n]);
        auto& [u, p, itcz] = winds[k];
        g.run("k_steer", n, {lat_, m.g_pos, u, um}, moist({itcz}));
        auto st = storms(&y.T_sl[k * n]);
        g.run("k_edge", n, {m.g_pos, m.g_nb, m.g_wid, m.g_area, um, z, st, inflow, dif, leave, div, lift}, moist());
        smooth(div, tmp, 4);
        g.read(leave, w.data()), g.read(dif, all.data());
        float rate = -1e9f;
        for (int64_t c = 0; c < n; c++) {
            float s = 0;
            for (int j = 0; j < 6; j++) s += all[c * 6 + j];
            rate = std::max(rate, w[c] + s);
        }
        const double dt = std::min(0.8 / (rate + 1.0 / ((double)MP.life * 86400)), 7200.0);
        const int n0 = (int)((turn == -warmup && warmup ? o.spin : o.days) * 86400 / dt) / 20 + 1, n1 = (int)(o.avg * 86400 / dt) / 20 + 1;
        const std::vector<Gpu::Buf> go[2] = {{m.g_nb, inflow, dif, leave, div, lift, air[k], u, ocean, w0, w1, soil, pr, m.g_pos, st}, {m.g_nb, inflow, dif, leave, div, lift, air[k], u, ocean, w1, w0, soil, pr, m.g_pos, st}};
        const auto num = moist({dt, 1.0 / (20 * n1)});
        for (int i = 0; i < (n0 + n1) * 20; i++) {
            if (i == n0 * 20) g.fill(pr);
            g.run("k_moist", n, go[i % 2], num);
        }
        if (turn < 0) continue;
        g.read(w0, &y.W[k * n]), g.read(soil, &y.soil[k * n]), g.read(pr, &y.P[k * n]), g.read(um, &y.U[k * n * 3]), g.read(p, &y.slp[k * n]);
        for (int64_t c = 0; c < n; c++) y.P[k * n + c] *= 86400.0f;
    }
}

Annual coarse_annual(Climate& clim, const std::vector<float>& z, const Mask& ocean, double warm) {
    const Mesh& m = clim.m;
    const int64_t n = m.n;
    std::vector<float> land(n), high(n);
    std::vector<int32_t> oc(n);
    for (int64_t c = 0; c < n; c++) land[c] = !ocean[c], oc[c] = ocean[c] != 0, high[c] = std::max(z[c], 0.0f);
    auto a = gpu().array(land), b = m.zeros();
    clim.smooth(a, b, (int)(40 * (111 / m.dx_km) * (111 / m.dx_km)));       // まわりの約700kmに占める陸の割合
    gpu().read(a, land.data());
    Climate::Year y;
    y.months = 2;
    y.T_sl.resize(2 * n), y.T.resize(2 * n);
    Annual r{std::vector<float>(n), std::vector<float>(n), std::vector<F3>(n)};
    for (int64_t c = 0; c < n; c++) {
        const float x = std::sin(m.lat[c]), t = 28.0f - 46.0f * (x * x) + (float)warm * (0.4f + x * x), down = 6.0f * high[c] / 1000.0f;
        const float swing = (4.0f + 11.0f * land[c]) * x;                  // 夏と冬の振れ幅の半分。内陸ほど大きい
        y.T_sl[c] = t + swing, y.T_sl[n + c] = t - swing;
        y.T[c] = y.T_sl[c] - down, y.T[n + c] = y.T_sl[n + c] - down;
        r.t[c] = t - down;
    }
    clim.moisture(y, gpu().array(high), gpu().array(oc), {.days = 0, .spin = 0});
    for (int64_t c = 0; c < n; c++) {
        r.p[c] = (y.P[c] + y.P[n + c]) / 2.0f * 0.365f;
        const float *p = &y.U[c * 3], *q = &y.U[(n + c) * 3];
        r.u[c] = {(p[0] + q[0]) / 2.0f, (p[1] + q[1]) / 2.0f, (p[2] + q[2]) / 2.0f};
    }
    return r;
}
