#include "mesh.h"

#include <map>
#include <mutex>

int64_t vid(int d, int64_t i, int64_t j, int64_t f) {
    auto own = [&](int64_t dd, int64_t ii, int64_t jj) { return dd * f * f + (ii - 1) * f + jj; };
    const int k = d % 5, kn = (k + 1) % 5;
    if (d < 5) {
        if (i == 0) return j == 0 ? 10 * f * f : own(kn, j, 0);
        return j == f ? own(5 + k, i, 0) : own(d, i, j);
    }
    if (j == f) return i == f ? 10 * f * f + 1 : i == 0 ? own(5 + kn, f, 0) : own(5 + kn, f, i);
    return i == 0 ? own(kn, f, j) : own(d, i, j);
}

namespace {
using D3 = std::array<double, 3>;
D3 mid(const D3& a, const D3& b) {
    D3 m{a[0] + b[0], a[1] + b[1], a[2] + b[2]};
    double l = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    return {m[0] / l, m[1] / l, m[2] / l};
}
D3 sub(const D3& a, const D3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double len(const D3& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

// ひし形の (f+1)×(f+1) の点。中点の細分をくり返す
std::vector<D3> diamond(int f, const D3 corner[4]) {
    std::vector<D3> g{corner[0], corner[2], corner[1], corner[3]};
    for (int n = 1; n < f; n *= 2) {
        const int64_t a = n + 1, b = 2 * n + 1;
        std::vector<D3> h(b * b);
        auto G = [&](int64_t i, int64_t j) -> D3& { return g[i * a + j]; };
        parallel(b, [&](int64_t from, int64_t to) {
            for (int64_t i = from; i < to; i++)
                for (int64_t j = 0; j < b; j++) {
                    const int64_t p = i / 2, q = j / 2;
                    h[i * b + j] = i % 2 ? j % 2 ? mid(G(p + 1, q), G(p, q + 1)) : mid(G(p, q), G(p + 1, q)) : j % 2 ? mid(G(p, q), G(p, q + 1)) : G(p, q);
                }
        });
        g = std::move(h);
    }
    return g;
}
}  // namespace

Mesh::Mesh(int f_) : f(f_), n(10ll * f_ * f_ + 2) {
    const int64_t F = f, FF = F * F;
    pos.resize(n * 3), nb.assign(n * 6, -1);
    D3 up[5], lo[5], north{0, 0, 1}, south{0, 0, -1};
    const double la = std::atan(0.5), rad = M_PI / 180;
    for (int k = 0; k < 5; k++) {
        double a = 72.0 * k * rad, b = (72.0 * k + 36.0) * rad;
        up[k] = {std::cos(la) * std::cos(a), std::cos(la) * std::sin(a), std::sin(la)};
        lo[k] = {std::cos(la) * std::cos(b), std::cos(la) * std::sin(b), -std::sin(la)};
    }
    for (int d = 0; d < 10; d++) {
        const int k = d % 5, kn = (k + 1) % 5;
        const D3 c[4] = {d < 5 ? north : up[kn], d < 5 ? up[k] : lo[k], d < 5 ? up[kn] : lo[kn], d < 5 ? lo[k] : south};
        auto g = diamond(f, c);
        for (int64_t i = 1; i <= F; i++)
            for (int64_t j = 0; j < F; j++) std::copy_n(g[i * (F + 1) + j].data(), 3, &pos[(d * FF + (i - 1) * F + j) * 3]);
    }
    std::copy_n(north.data(), 3, &pos[(n - 2) * 3]), std::copy_n(south.data(), 3, &pos[(n - 1) * 3]);
    auto P = [&](int64_t c) { return D3{pos[c * 3], pos[c * 3 + 1], pos[c * 3 + 2]}; };

    // となり: 内側は番号の足し算、ふちは三角形を集めて、角度の順に並べる
    constexpr int OFF[6][2] = {{1, 0}, {0, 1}, {-1, 1}, {-1, 0}, {0, -1}, {1, -1}};
    std::vector<char> done(n);
    for (int d = 0; d < 10; d++)
        for (int64_t i = 2; i < F; i++)
            for (int64_t j = 1; j < F - 1; j++) {
                const int64_t c = d * FF + (i - 1) * F + j;
                for (int k = 0; k < 6; k++) nb[c * 6 + k] = (int32_t)(c + OFF[k][0] * F + OFF[k][1]);
                done[c] = 1;
            }
    std::map<int64_t, std::vector<std::pair<double, int32_t>>> ring;
    auto edge = [&](int64_t a, int64_t b) {
        if (done[a]) return;
        D3 pa = P(a), pb = P(b), ex = cross(std::abs(pa[2]) < 0.9 ? D3{0, 0, 1} : D3{1, 0, 0}, pa), ey = cross(pa, ex);
        ring[a].push_back({std::atan2(dot3(pb.data(), ey.data()), dot3(pb.data(), ex.data())), (int32_t)b});
    };
    for (int d = 0; d < 10; d++)
        for (int64_t i = 0; i < F; i++)
            for (int64_t j = 0; j < F; j++) {
                if (std::min({i, j, F - 1 - i, F - 1 - j}) > 2) continue;
                const int64_t a = vid(d, i, j, F), b = vid(d, i + 1, j, F), c = vid(d, i, j + 1, F), e = vid(d, i + 1, j + 1, F);
                edge(a, b), edge(b, c), edge(c, a), edge(b, e), edge(e, c), edge(c, b);
            }
    for (auto& [a, v] : ring) {
        std::sort(v.begin(), v.end());
        for (size_t k = 0; k < v.size(); k++) nb[a * 6 + k] = v[k].second;
    }

    area.resize(n), wid.assign(n * 6, 0), lat.resize(n), lon.resize(n);
    parallel(n, [&](int64_t from, int64_t to) {
        for (int64_t c = from; c < to; c++) {
            const int m = nb[c * 6 + 5] < 0 ? 5 : 6;
            const D3 p = P(c);
            auto center = [&](const D3& b, const D3& q) {
                D3 v = cross(sub(b, p), sub(q, p));
                double l = len(v);
                return D3{v[0] / l, v[1] / l, v[2] / l};
            };
            double s = 0;
            for (int k = 0; k < m; k++) {
                const D3 q0 = P(nb[c * 6 + (k + m - 1) % m]), q1 = P(nb[c * 6 + k]), q2 = P(nb[c * 6 + (k + 1) % m]), c0 = center(q0, q1), c1 = center(q1, q2);
                wid[c * 6 + k] = (float)len(sub(c1, c0));
                s += 0.5 * len(cross(sub(c0, p), sub(c1, p)));
            }
            area[c] = (float)s;
            lat[c] = (float)std::asin(clip(p[2], -1, 1)), lon[c] = (float)std::atan2(p[1], p[0]);
        }
    });
    dx = std::sqrt(4 * M_PI / n * 2 / std::sqrt(3.0)), dx_km = dx * R_KM;
    std::vector<float> p(pos.begin(), pos.end());
    g_pos = gpu().array(p), g_nb = gpu().array(nb), g_area = gpu().array(area), g_wid = gpu().array(wid);

    const int64_t g = std::min<int64_t>(16, F), s = F / g;
    for (int d = 0; d < 10; d++)
        for (int64_t i = 1; i <= g; i++)
            for (int64_t j = 0; j < g; j++) seed_.push_back((int32_t)(d * FF + (i * s - 1) * F + j * s));
    seed_.push_back((int32_t)n - 2), seed_.push_back((int32_t)n - 1);
    std::vector<float> sp;
    for (int32_t c : seed_)
        for (int k = 0; k < 3; k++) sp.push_back(p[(int64_t)c * 3 + k]);
    g_seed_ = gpu().array(sp), g_seed_id_ = gpu().array(seed_);
}

Mesh::Spot Mesh::locate(const std::vector<F3>& pts) const {
    Spot r;
    const int64_t m = pts.size();
    auto p = gpu().array(pts), tri = gpu().buffer(m * 12), wt = gpu().buffer(m * 12);
    for (int64_t at = 0; at < m; at += 1 << 20) {                          // 少しずつ送る
        if (at) gpu().wait();
        gpu().run("k_locate", (uint32_t)std::min<int64_t>(m - at, 1 << 20), {p, g_seed_, g_seed_id_, g_pos, g_nb, tri, wt}, {(int32_t)seed_.size(), (int32_t)at});
    }
    r.tri.resize(m * 3), r.wt.resize(m);
    gpu().read({{tri, r.tri.data()}, {wt, r.wt.data()}});
    return r;
}
std::vector<int32_t> Mesh::Spot::near() const {
    std::vector<int32_t> r(wt.size());
    for (size_t i = 0; i < r.size(); i++) {
        const float w[3] = {wt[i].x, wt[i].y, wt[i].z};
        r[i] = tri[i * 3 + (std::max_element(w, w + 3) - w)];
    }
    return r;
}

template <class T> static const T& once(std::map<int, std::unique_ptr<T>>& made, int f, T (*make)(int)) {
    auto& p = made[f];
    if (!p) p = std::make_unique<T>(make(f));
    return *p;
}
const Mesh& get_mesh(int f) {
    static std::map<int, std::unique_ptr<Mesh>> made;
    static std::recursive_mutex lock;
    std::lock_guard l(lock);
    auto& p = made[f];
    if (!p) p = std::make_unique<Mesh>(f);
    return *p;
}
const std::vector<int32_t>& fine_table(int f) {
    static std::map<int, std::unique_ptr<std::vector<int32_t>>> made;
    static std::mutex lock;
    std::lock_guard l(lock);
    return once<std::vector<int32_t>>(made, f, [](int f) {
        const int64_t g = 2ll * f, n = 10 * g * g + 2;
        std::vector<int32_t> par(n * 2);
        for (int d = 0; d < 10; d++)
            for (int64_t i = 1; i <= g; i++)
                for (int64_t j = 0; j < g; j++) {
                    const bool oi = i & 1, oj = j & 1;                       // 奇数・奇数は、斜めの辺 (i+1,j)-(i,j+1) の中点
                    const int64_t c = d * g * g + (i - 1) * g + j;
                    par[c * 2] = (int32_t)vid(d, oi && oj ? (i + 1) / 2 : i / 2, j / 2, f);
                    par[c * 2 + 1] = (int32_t)vid(d, oi && !oj ? (i + 1) / 2 : i / 2, oj ? (j + 1) / 2 : j / 2, f);
                }
        for (int k = 0; k < 2; k++) par[(n - 2) * 2 + k] = 10 * f * f, par[(n - 1) * 2 + k] = 10 * f * f + 1;
        return par;
    });
}
std::vector<int32_t> coarse_ids(int f) {
    std::vector<int32_t> r;
    for (int d = 0; d < 10; d++)
        for (int i = 1; i <= f / 2; i++)
            for (int j = 0; j < f / 2; j++) r.push_back(d * f * f + (2 * i - 1) * f + 2 * j);
    r.push_back(10 * f * f), r.push_back(10 * f * f + 1);
    return r;
}
