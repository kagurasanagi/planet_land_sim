#include "mantle.h"

#include <array>

#include "num.h"

namespace flow4 {
constexpr double GRAV = 6.674e-11, RHO_MANTLE = 4500, D_RHO_CORE = 5400;     // マントルの平均の密度、核との密度差 kg/m3
constexpr double VIS = 1e21;

static Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            for (int k = 0; k < 4; k++) r[i][j] += a[i][k] * b[k][j];
    return r;
}
Mat4 carry(int l, double r0, double r1, double eta_lith, double eta_low) {
    const double L = l * (l + 1);
    Mat4 P{};
    for (int i = 0; i < 4; i++) P[i][i] = 1;
    const double layer[3][3] = {{C, A - 670e3, eta_low}, {A - 670e3, A - 100e3, 1}, {A - 100e3, A, eta_lith}};
    for (auto& [a, b, eta] : layer) {
        const double lo = std::max(r0, a), hi = std::min(r1, b);
        if (hi <= lo) continue;
        const Mat4 M{{{-2, L, 0, 0}, {-1, 1, 0, 1 / eta}, {12 * eta, -6 * L * eta, 1, L}, {-6 * eta, 2 * (2 * L - 1) * eta, -1, -2}}};
        // 行列の指数。この行列の固有値は、粘性によらず l+1, l-1, -l, -l-2 と決まっているので、固有値ごとの成分に分けて足す
        const double w[4] = {l + 1.0, l - 1.0, -1.0 * l, -l - 2.0};
        Mat4 E{};
        for (int i = 0; i < 4; i++) {
            Mat4 p{};
            for (int k = 0; k < 4; k++) p[k][k] = std::exp(w[i] * std::log(hi / lo));
            for (int j = 0; j < 4; j++) {
                if (j == i) continue;
                Mat4 q = M;
                for (int k = 0; k < 4; k++) q[k][k] -= w[j];
                for (auto& row : q)
                    for (double& v : row) v /= w[i] - w[j];
                p = mul(q, p);
            }
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) E[r][c] += p[r][c];
        }
        P = mul(E, P);
    }
    return P;
}
// [[a, b], [c, d]] x = (p, q)
static std::array<double, 2> solve2(double a, double b, double c, double d, double p, double q) {
    const double det = a * d - b * c;
    return {(p * d - b * q) / det, (a * q - p * c) / det};
}

std::vector<double> excitation(const std::vector<double>& depth_km, double eta_lith, double eta_low, int l) {
    auto pot = [&](double rs, double r) { return 4 * M_PI * GRAV * rs / (2 * l + 1) * (r >= rs ? std::pow(rs / r, l + 1) : std::pow(r / rs, l)); };
    const Mat4 full = carry(l, C, A, eta_lith, eta_low);
    std::vector<double> out;
    for (double d : depth_km) {
        const double rs = clip(A - d * 1e3, C, A);                          // 1 kg/m2 の重い膜を半径 rs に置く
        const Mat4 P = carry(l, rs, A, eta_lith, eta_low);
        double up[4];
        for (int i = 0; i < 4; i++) up[i] = P[i][2] * (rs * G0 / VIS);
        auto [vh, s] = solve2(full[0][1], full[0][2], full[3][1], full[3][2], -up[0], -up[3]);      // 境はどちらも、出入りがなく、横にはすべる
        const double top = full[2][1] * vh + full[2][2] * s + up[2], sa = top * VIS / A, sc = s * VIS / C;
        // 地表と核の境の起伏。起伏自身の引力も含めて解く
        // ha = (rho V(a) - sa) / (rho g)、hc = sc / (drho g) + V(c) / g
        const double k00 = RHO_MANTLE * pot(A, A) / G0, k01 = D_RHO_CORE * pot(C, A) / G0, k10 = RHO_MANTLE * pot(A, C) / G0, k11 = D_RHO_CORE * pot(C, C) / G0;
        auto h = solve2(1 - k00, -k01, -k10, 1 - k11, -sa / RHO_MANTLE / G0 + pot(rs, A) / G0, sc / D_RHO_CORE / G0 + pot(rs, C) / G0);
        out.push_back((pot(rs, A) + RHO_MANTLE * h[0] * pot(A, A) + D_RHO_CORE * h[1] * pot(C, A)) / pot(rs, A));
    }
    return out;
}

static std::vector<double> depths(int n) {
    std::vector<double> d(n);
    for (int i = 0; i < n; i++) d[i] = i == n - 1 ? (A - C) / 1e3 : i * ((A - C) / 1e3 / (n - 1));
    return d;
}

Traction traction(double eta_low, int lmax) {
    Traction t{depths(30), std::vector<std::vector<double>>(lmax + 1, std::vector<double>(30))};
    for (int l = 1; l <= lmax; l++) {
        const Mat4 full = carry(l, C, A, 1, eta_low);
        for (size_t i = 0; i < t.d.size(); i++) {
            const double rs = std::max(A - t.d[i] * 1e3, C), load = rs * G0 / VIS * (A / rs) * (A / rs);
            const Mat4 up = carry(l, rs, A, 1, eta_low);
            auto [vh, sc] = solve2(full[0][1], full[0][2], full[1][1], full[1][2], -up[0][2] * load, -up[1][2] * load);      // 表では縦にも横にも動かない
            t.out[l][i] = (full[3][1] * vh + full[3][2] * sc + up[3][2] * load) * VIS / A;
        }
    }
    return t;
}

Resist resist(double eta_low, double eta, int lmax) {
    Resist r{std::vector<double>(lmax + 1), std::vector<double>(lmax + 1)};
    for (int l = 1; l <= lmax; l++) {
        const Mat4 f = carry(l, C, A, 1, eta_low);
        auto [vh, sc] = solve2(f[0][1], f[0][2], f[1][1], f[1][2], 0, 1);     // 表だけを横に 1 で動かす
        r.pol[l] = (f[3][1] * vh + f[3][2] * sc) * eta / A;
        double w = 1, t = 0;                                                 // 速さ w = a r^l + b r^-(l+1) と、t = r × 応力。核との境ではすべる
        const double layer[2][3] = {{C, A - 670e3, eta_low}, {A - 670e3, A, 1}};
        for (auto& [r0, r1, e] : layer) {
            auto [a, b] = solve2(1, 1, e * (l - 1), -e * (l + 2), w, t);
            const double q = r1 / r0, p = a * std::pow(q, l), m = b * std::pow(q, -(l + 1));
            w = p + m, t = e * ((l - 1) * p - (l + 2) * m);
        }
        r.tor[l] = t / w * eta / A;
    }
    r.tor[1] = r.pol[1];     // 全プレートがそろって回る動き。層だけの計算では抵抗が0になり決まらないので、次数1のもう一方と同じとする（自分で決めた値）
    return r;
}
}  // namespace flow4

using namespace flow4;

Mat3 rotation(const Vec3& v) {
    const double a = norm(v);
    if (a < 1e-12) return Mat3::eye();
    const Vec3 u = v / a;
    const Mat3 K{{{0, -u.z, u.y}, {u.z, 0, -u.x}, {-u.y, u.x, 0}}};
    return Mat3::eye() + K * std::sin(a) + K * (1 - std::cos(a)) * K;
}

Mat3 tensor(const std::vector<Vec3>& x, const std::vector<double>& m) {
    Mat3 s;
    for (size_t i = 0; i < x.size(); i++) s = s + outer(x[i] * m[i], x[i]);
    return (Mat3::eye() * (np_sum(m) / 3) - s) * (1 / MASS);
}

Vec3 advance(const Vec3& n, const Mat3& I, double dt, double t_bulge) {
    const Eigen3 e = eigh(I);
    Vec3 r;
    for (int k = 0; k < 3; k++) r = r + e.v[k] * (dot(e.v[k], n) * std::exp((e.w[k] - e.w[2]) * dt / (BULGE * t_bulge)));
    return r / norm(r);
}

// ---- 球面調和関数 -----------------------------------------------------------
void Harmonics::at(const Vec3& x, int lmax, double* y) {
    const double c = clip(x.z, -1, 1), s = std::sqrt(1 - c * c), ph = std::atan2(x.y, x.x);
    double top = 1;                                                          // P(m, m)。平均の2乗が1になるようにそろえたルジャンドル陪関数
    for (int m = 0; m <= lmax; m++) {
        if (m) top *= -s * std::sqrt((2.0 * m + 1) / (2.0 * m));
        const double co = std::cos(m * ph) * (m ? std::sqrt(2.0) : 1), si = std::sin(m * ph) * std::sqrt(2.0);
        double a = 0, b = top;                                               // 次数 l-1 と l の値
        for (int l = m; l <= lmax; l++) {
            if (l > m) {
                const double L = l, M = m, k = std::sqrt((4 * L * L - 1) / (L * L - M * M)), d = l > m + 1 ? std::sqrt(((L - 1) * (L - 1) - M * M) / (4 * (L - 1) * (L - 1) - 1)) : 0;
                a = std::exchange(b, k * (c * b - d * a));
            }
            if (!l) continue;
            y[l * l - 1 + l + m] = b * co;
            if (m) y[l * l - 1 + l - m] = b * si;
        }
    }
}

Harmonics::Harmonics(const std::vector<Vec3>& x, int lmax) : count((lmax + 1) * (lmax + 1) - 1), Y(x.size() * count), dY(x.size() * 3 * count) {
    for (int l = 1; l <= lmax; l++) deg.insert(deg.end(), 2 * l + 1, l);
    std::vector<double> q0(count), q1(count);
    for (size_t i = 0; i < x.size(); i++) {
        at(x[i], lmax, &Y[i * count]);
        Vec3 e1 = cross(x[i], std::abs(x[i].z) < 0.9 ? Vec3{0, 0, 1} : Vec3{1, 0, 0});
        e1 = e1 / norm(e1);
        for (const Vec3& e : {e1, cross(x[i], e1)}) {                        // 傾きは、少しずらした2点の差で求める
            const double h = 1e-3, k = std::sqrt(1 + h * h);
            at((x[i] + e * h) / k, lmax, q0.data()), at((x[i] + e * -h) / k, lmax, q1.data());
            for (int d = 0; d < 3; d++)
                for (int j = 0; j < count; j++) dY[(i * 3 + d) * count + j] += (float)((q0[j] - q1[j]) / 2e-3 * e[d]);
        }
    }
}

// ---- プレートの抵抗 ---------------------------------------------------------
static std::vector<Vec3> points(const Mesh& m) {
    std::vector<Vec3> x(m.n);
    for (int64_t i = 0; i < m.n; i++) x[i] = {m.pos[i * 3], m.pos[i * 3 + 1], m.pos[i * 3 + 2]};
    return x;
}

PlateDrag::PlateDrag(const Mesh& mesh, double eta_low, double eta, double unit, int lmax, int f) {
    const Mesh& g = get_mesh(f);
    n_ = g.n;
    std::vector<F3> p(mesh.n);
    for (int64_t i = 0; i < mesh.n; i++) p[i] = {(float)mesh.pos[i * 3], (float)mesh.pos[i * 3 + 1], (float)mesh.pos[i * 3 + 2]};
    at_ = g.locate(p).near();
    area_ = mesh.area;
    const float mean = np_mean(mesh.area);
    for (float& a : area_) a /= mean;
    const auto x = points(g);
    Harmonics H(x, lmax);
    count_ = H.count;
    slope_ = std::move(H.dY), turn_.resize(slope_.size());
    for (int64_t i = 0; i < n_; i++)
        for (int j = 0; j < count_; j++) {
            auto at = [&](int d) { return (i * 3 + d) * count_ + j; };
            const Vec3 t = cross(x[i], {slope_[at(0)], slope_[at(1)], slope_[at(2)]});
            for (int d = 0; d < 3; d++) turn_[at(d)] = (float)t[d];
        }
    const Resist r = resist(eta_low, eta, lmax);
    for (int l : H.deg) {
        const double k = 1 / (l * (l + 1.0)) / mesh.n / unit;
        pol_.push_back(r.pol[l] * k), tor_.push_back(r.tor[l] * k);
    }
}

std::vector<double> PlateDrag::matrix(const std::vector<int32_t>& plate, const std::vector<int>& ids) const {
    const int k = (int)ids.size(), K = 3 * k;
    std::vector<int> no(ids.back() + 1);
    for (int i = 0; i < k; i++) no[ids[i]] = i;
    std::vector<double> Q(n_ * k);                                            // 粗いマスごとの、各プレートの面積
    for (size_t c = 0; c < plate.size(); c++) Q[(int64_t)at_[c] * k + no[plate[c]]] += area_[c];
    std::vector<double> a(K * count_), b(K * count_), r(K * K);
    for (int64_t i = 0; i < n_; i++)                                          // ほとんどの粗いマスには、プレートが1つか2つしかない
        for (int p = 0; p < k; p++) {
            const double q = (float)Q[i * k + p];
            if (q == 0) continue;
            for (int d = 0; d < 3; d++) {
                const float *t = &turn_[(i * 3 + d) * count_], *s = &slope_[(i * 3 + d) * count_];
                double *x = &a[(p * 3 + d) * count_], *y = &b[(p * 3 + d) * count_];
                for (int j = 0; j < count_; j++) x[j] += q * t[j], y[j] += q * s[j];
            }
        }
    for (int i = 0; i < K; i++)
        for (int j = 0; j <= i; j++) {
            double s = 0;
            for (int l = 0; l < count_; l++) s += a[i * count_ + l] * pol_[l] * a[j * count_ + l] + b[i * count_ + l] * tor_[l] * b[j * count_ + l];
            r[i * K + j] = r[j * K + i] = s;
        }
    return r;
}

// ---- マントル ---------------------------------------------------------------
constexpr double SPIN_M = 10990;                 // 遠心力だけによる、赤道と極の海面の差 m（自転の速さの2乗 × a^2 / 2g）
                                                 // 実際のふくらみ 21.4km の残り半分は、ふくらんだ地面自身の引力による
constexpr double ELASTIC = 0.69;                 // 固い地球がすぐに弾んで付いていく分を引いた割合（1 + k - h、k=0.30、h=0.61）

Mantle::Mantle(const MantleParams& p, int f) : par(p), m(get_mesh(f)), x(points(m)), hot(m.n), warm(m.n), area(m.area), depth_(depths(60)), weight_(excitation(depth_, p.eta_lith, p.eta_low)), pull_(traction(p.eta_low)), Y_(x, 12), blur_(m.n * m.n), blur_sum_(m.n) {
    for (size_t i = 0; i < depth_.size(); i++) weight_[i] *= std::pow((A - depth_[i] * 1e3) / A, 2);
    const float all = np_sum(m.area);
    for (float& a : area) a = a / all * 4.0f * (float)M_PI * (float)(A * A);
    const double w = 1 - std::cos(18.0 * (M_PI / 180));
    for (int64_t i = 0; i < m.n; i++) {
        for (int64_t j = 0; j < m.n; j++) blur_[i * m.n + j] = std::exp((dot(x[i], x[j]) - 1) / w);
        blur_sum_[i] = np_sum(&blur_[i * m.n], m.n);
    }
}

std::vector<double> Mantle::spread(const std::vector<double>& v) const {
    std::vector<double> r(m.n);
    for (int64_t j = 0; j < m.n; j++) {
        if (v[j] == 0) continue;
        const double *b = &blur_[j * m.n], k = v[j];
        for (int64_t i = 0; i < m.n; i++) r[i] += b[i] * k;
    }
    for (int64_t i = 0; i < m.n; i++) r[i] /= blur_sum_[i];
    return r;
}

double Mantle::depth(double age) const {
    const double t0 = 670.0 / par.v_up;
    return age < t0 ? age * par.v_up : 670.0 + (age - t0) * par.v_low;
}

std::vector<double> Mantle::hanging(double t) const {
    const double t0 = 670.0 / par.v_slow;
    if (slab.empty() || slab[0].t > t - t0) return {};
    std::vector<double> r(m.n);
    for (auto& s : slab) {
        if (s.t <= t - t0 - 30) continue;
        double end = s.t;                                                    // 1つの記録は、次の記録までの間に沈んだ分
        bool any = false;
        for (auto& q : slab)
            if (q.t > s.t && (!any || q.t < end)) end = q.t, any = true;
        const double f = clip((end - (t - t0)) / std::max(end - s.t, 1e-9), 0, 1);
        if (f > 0)
            for (int64_t i = 0; i < m.n; i++) r[i] += f * s.kg[i];
    }
    return r;
}

std::vector<double> Mantle::near(const std::vector<double>& a) const {
    std::vector<double> r(m.n);
    for (int64_t i = 0; i < m.n; i++) {
        double s = 0;
        for (int k = 0; k < 6; k++)
            if (int32_t q = m.nb[i * 6 + k]; q >= 0) s += a[q];
        r[i] = (a[i] + s) / 7.0;
    }
    return r;
}

void Mantle::insulate(double dt, const std::vector<double>& cover) {
    const auto b = spread(cover);
    const double k = 1 - std::exp(-dt / par.cover_time);
    for (int64_t i = 0; i < m.n; i++) warm[i] += (b[i] - warm[i]) * k;
}

Mat3 Mantle::step(double t, double dt, const std::vector<Vec3>& cells, const std::vector<double>& mass) {
    const int64_t n = m.n;
    if (!mass.empty()) {
        std::vector<F3> q(cells.size());
        const Mat3 B = R.T();
        for (size_t i = 0; i < q.size(); i++) {
            const Vec3 v = B * cells[i];
            q[i] = {(float)v.x, (float)v.y, (float)v.z};
        }
        const auto at = m.locate(q).near();
        Slab s{t, std::vector<double>(n)};
        for (size_t i = 0; i < at.size(); i++) s.kg[at[i]] += mass[i];
        slab.push_back(std::move(s));
    }
    const double bottom = (A - C) / 1e3;
    std::erase_if(slab, [&](const Slab& s) { return !(depth(t - s.t) < bottom); });
    std::vector<double> low(n);
    if (!slab.empty()) {
        std::vector<double> sum(n), deep(n);
        for (auto& s : slab) {
            const double d = depth(t - s.t), k = interp(d, depth_, weight_);
            for (int64_t i = 0; i < n; i++) sum[i] += k * s.kg[i];
            if (d > 1000)
                for (int64_t i = 0; i < n; i++) deep[i] += s.kg[i];
        }
        I_slab = tensor(x, sum);
        for (int64_t i = 0; i < n; i++) deep[i] /= area[i];
        low = spread(deep);
    }
    // 板の落ちてくる所は冷え、落ちてこない所には熱い塊が育つ
    std::vector<double> v(n);
    for (int64_t i = 0; i < n; i++) v[i] = low[i] * area[i];
    const double mean = np_sum(v) / np_sum(area), k = 1 - std::exp(-dt / par.hot_time), w = interp(par.hot_depth, depth_, weight_);
    for (int64_t i = 0; i < n; i++) {
        hot[i] += ((mean > 0 ? clip(1 - low[i] / mean, 0, 1) : 0) - hot[i]) * k;
        v[i] = -par.hot_mass * hot[i] * area[i] * w;
    }
    I_hot = tensor(x, v);
    I = I_slab + I_hot;
    const Vec3 n0 = axis(), z{0, 0, 1};
    if (!fossil) fossil = outer(n0, n0);
    const Vec3 n1 = par.on ? advance(n0, I, dt, par.t_bulge()) : n0;
    *fossil = *fossil + (outer(n1, n1) - *fossil) * (1 - std::exp(-dt / par.remnant_time));
    // 動いている間は、固い地球のふくらみが t_bulge だけ遅れる
    const double c = clip(dot(n0, n1), -1, 1);
    const Vec3 back = rotation(cross(n1, n0) / std::max(std::sqrt(1 - c * c), 1e-12) * (std::acos(c) * std::min(par.t_bulge() / dt, 1.0))) * n1;
    lag = outer(back, back);
    // 自転軸の座標で n1 を z へ持っていく最小の回転
    const Vec3 a = R * n1, ax = cross(a, z);
    const double s = norm(ax);
    const Mat3 S = s > 1e-12 ? rotation(ax / s * std::atan2(s, a.z)) : Mat3::eye();
    R = S * R;
    track.push_back({t + dt, n1});
    return S;
}

Mat3 Mantle::slabs_since(double t, double since) const {
    std::vector<double> sum(m.n);
    bool any = false;
    for (auto& s : slab) {
        if (s.t < since) continue;
        const double k = interp(depth(t - s.t), depth_, weight_);
        for (int64_t i = 0; i < m.n; i++) sum[i] += k * s.kg[i];
        any = true;
    }
    return any ? tensor(x, sum) : Mat3{};
}

std::vector<Vec3> Mantle::pull(double t) const {
    const int64_t n = m.n;
    const int L = (int)pull_.out.size();
    std::vector<double> w(n);
    const float all = np_sum(area);
    for (int64_t i = 0; i < n; i++) w[i] = area[i] / all;
    // 次数ごとに、深さの効き方をかけた重さを先に足し合わせてから、球面調和関数に分ける
    std::vector<std::vector<double>> F(L, std::vector<double>(n));
    const size_t at = std::lower_bound(pull_.d.begin(), pull_.d.end(), par.hot_depth) - pull_.d.begin();
    for (int l = 1; l < L; l++)
        for (int64_t i = 0; i < n; i++) F[l][i] = -par.hot_mass * hot[i] * pull_.out[l][at];
    for (auto& s : slab) {
        const double d = depth(t - s.t);
        if (d <= 670) continue;
        for (int l = 1; l < L; l++) {
            const double k = interp(d, pull_.d, pull_.out[l]);
            for (int64_t i = 0; i < n; i++) F[l][i] += s.kg[i] / area[i] * k;
        }
    }
    std::vector<double> a(Y_.count);
    for (int64_t i = 0; i < n; i++)
        for (int j = 0; j < Y_.count; j++) a[j] += Y_.Y[i * Y_.count + j] * (F[Y_.deg[j]][i] * w[i]);
    std::vector<Vec3> r(n);
    for (int64_t i = 0; i < n; i++) {
        double v[3] = {};
        for (int d = 0; d < 3; d++)
            for (int j = 0; j < Y_.count; j++) v[d] += Y_.dY[(i * 3 + d) * Y_.count + j] * a[j];
        r[i] = Vec3{v[0], v[1], v[2]} * -par.deep;
    }
    return r;
}

Mesh::Spot Mantle::look(int f) const {
    const Mesh& g = get_mesh(f);
    std::vector<F3> p(g.n);
    const Mat3 B = R.T();
    for (int64_t i = 0; i < g.n; i++) {
        const Vec3 v = B * Vec3{g.pos[i * 3], g.pos[i * 3 + 1], g.pos[i * 3 + 2]};
        p[i] = {(float)v.x, (float)v.y, (float)v.z};
    }
    return m.locate(p);
}
template <class T, class F> static std::vector<T> sample(const Mesh::Spot& s, const std::vector<T>& v, F turn) {
    std::vector<T> r(s.wt.size());
    for (size_t i = 0; i < r.size(); i++) r[i] = turn(v[s.tri[i * 3]] * s.wt[i].x + v[s.tri[i * 3 + 1]] * s.wt[i].y + v[s.tri[i * 3 + 2]] * s.wt[i].z);
    return r;
}
std::vector<double> Mantle::view(const Mesh::Spot& s, const std::vector<double>& v) const { return sample(s, v, [](double a) { return a; }); }
std::vector<Vec3> Mantle::view(const Mesh::Spot& s, const std::vector<Vec3>& v) const { return sample(s, v, [&](const Vec3& a) { return R * a; }); }

static double degrees(const Vec3& a, const Vec3& b) { return std::atan2(norm(cross(a, b)), dot(a, b)) * (180 / M_PI); }
double Mantle::moved(double t0, double t1) const {
    double s = 0;
    const Vec3* last = nullptr;
    for (auto& [t, n] : track) {
        if (t < t0 || t > t1 + 1e-6) continue;
        if (last) s += degrees(*last, n);
        last = &n;
    }
    return s;
}
double Mantle::shift(double t0, double t1) const {
    const Vec3 *a = nullptr, *b = nullptr;
    for (auto& [t, n] : track)
        if (t0 - 1e-6 <= t && t <= t1 + 1e-6) a = a ? a : &n, b = &n;
    return a ? degrees(*a, *b) : 0;
}
std::vector<Vec3> Mantle::path(double span) const {
    std::vector<Vec3> r;
    for (auto& [t, n] : track)
        if (t >= track.back().first - span) r.push_back(R * n);
    return r;
}

Mat3 Mantle::sea_shift() const {
    const Vec3 n = axis();
    const Mat3 now = outer(n, n), old = fossil ? *fossil : lag, d = (lag - now) * ELASTIC + (old - now) * par.remnant;
    return R * SPIN_M * d * R.T();
}

Mantle::Fields Mantle::fields(double t) const {
    std::vector<double> up(m.n), low(m.n);
    for (auto& s : slab) {
        auto& to = depth(t - s.t) > 670 ? low : up;
        for (int64_t i = 0; i < m.n; i++) to[i] += s.kg[i];
    }
    for (int64_t i = 0; i < m.n; i++) up[i] /= area[i], low[i] /= area[i];
    const auto at = look(64);
    Fields r{view(at, up), view(at, low), view(at, hot)};
    const double s = 3.0e7;                                                  // 色がほぼ振り切れる重さ kg/m2
    for (double& v : r.slab) v = 1 - std::exp(-std::max(v, 0.0) / (s / 2));
    for (double& v : r.deep) v = 1 - std::exp(-std::max(v, 0.0) / s);
    for (double& v : r.hot) v = clip((std::max(v, 0.0) - 0.35) / 0.6, 0, 1);
    return r;
}
