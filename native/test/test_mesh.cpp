// 格子と、GPU の窓口、立方体の図
#include <set>

#include "cube.h"
#include "toy.h"

static double wave(const double* p) { return p[2] + 0.5 * p[0] * p[1]; }   // なめらかな値

static Test mesh("mesh", [](Check& c) {
    for (int f : {8, 64}) {
        const Mesh& m = get_mesh(f);
        int five = 0;
        bool apart = true, both = true, turn = true, angle = true;
        double area = 0, lo = 9, hi = 0;
        std::set<std::pair<int32_t, int32_t>> pairs;
        for (int64_t i = 0; i < m.n * 6; i++) m.nb[i] < 0 ? void(five++) : void(pairs.insert({(int32_t)(i / 6), m.nb[i]}));
        for (auto& [a, b] : pairs) {
            double d[3];
            for (int k = 0; k < 3; k++) d[k] = m.pos[a * 3 + k] - m.pos[b * 3 + k];
            const double v = std::sqrt(dot3(d, d)) / m.dx;
            apart = apart && 0.8 < v && v < 1.25, both = both && pairs.contains({b, a});
        }
        for (int64_t i = 0; i < m.n; i++) {
            const double* p = &m.pos[i * 3];
            area += m.area[i], lo = std::min<double>(lo, m.area[i]), hi = std::max<double>(hi, m.area[i]);
            angle &= std::abs(std::sin(m.lat[i]) - p[2]) < 1e-6 && std::abs(std::cos(m.lat[i]) * std::cos(m.lon[i]) - p[0]) < 1e-6;
            const int n = m.nb[i * 6 + 5] >= 0 ? 6 : 5;
            for (int k = 0; k < n; k++) {                                   // 隣のマスは、外から見て左まわりに並ぶ
                const double *a = &m.pos[m.nb[i * 6 + k] * 3ll], *b = &m.pos[m.nb[i * 6 + (k + 1) % n] * 3ll];
                const double q[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
                turn &= dot3(p, q) > 0;
            }
        }
        c.number("マスの数", m.n, 10 * f * f + 2, 0), c.number("五角形", five, 12, 0);
        yes(c, "隣までの距離", apart), yes(c, "隣どうしは相互", both), yes(c, "隣の並ぶ向き", turn), yes(c, "緯度と経度", angle);
        c.number("面積の合計", area / (4 * M_PI), 1, 2e-3), yes(c, "面積のばらつき", hi / lo < 2);
    }
    const Mesh &m = get_mesh(32), &g = get_mesh(64);
    std::vector<float> a, three;
    for (int64_t i = 0; i < m.n; i++) a.push_back((float)wave(&m.pos[i * 3]));
    const auto up = upsample(a, 32, 64), down = downsample(up, 64, 32), half = downsample(a, 32, 16);
    for (int64_t i = 0; i < g.n; i++) yes(c, "細かい格子へ", std::abs(up[i] - wave(&g.pos[i * 3])) < 2e-3);
    for (int64_t i = 0; i < m.n; i++) yes(c, "粗い格子へ", std::abs(down[i] - a[i]) < 3e-3);
    for (float v : a) three.insert(three.end(), {v, 2 * v, -v});            // 1点に3つずつの値も、1つずつと同じ結果になる
    const auto all = downsample(three, 32, 16, true, 3);
    for (size_t i = 0; i < half.size(); i++) yes(c, "3つずつの値", std::abs(all[i * 3] - half[i]) < 1e-6 && std::abs(all[i * 3 + 1] - 2 * half[i]) < 1e-6 && std::abs(all[i * 3 + 2] + half[i]) < 1e-6);
    const auto face = Cube::get(64, 96).linear([&](int64_t i) { return wave(&g.pos[i * 3]); });
    for (int k = 0, i = 0; k < 6; k++)
        for (const F3& p : cube_points(96, k)) {
            const double q[3] = {p.x, p.y, p.z};
            yes(c, "立方体の図へ", std::abs(face[i++] - wave(q)) < 2e-3);
        }
});
static Test big("gpu.big", [](Check& c) {                              // 1列に並べきれない数と、写し、書きかえ、64ビットの足しこみ
    const uint32_t n = 10'000'000;
    std::vector<int32_t> a(n);
    for (uint32_t i = 0; i < n; i++) a[i] = (int32_t)(i * 7 % 1000) - 500;
    auto& g = gpu();
    auto x = g.array(a), y = g.buffer(n * 4ull), sum = g.buffer(4 * 8);
    g.copy(y, x);
    g.run("k_test_sum", n, {y, sum}, {3.0e9f});
    int64_t want[4] = {};
    for (uint32_t i = 0; i < n; i++) want[i % 4] += (int64_t)((double)a[i] * 3.0e9), want[3] += 0;
    auto got = g.list<int64_t>(sum);
    for (int k = 0; k < 4; k++) c.number("64ビットの和", (double)got[k], (double)want[k], 1e-12);
    g.fill(y, 7);
    for (int32_t v : g.list<int32_t>(y)) c.seen++, c.bad += v != 7;
    g.write(y, a.data());
    c.bad += g.list<int32_t>(y) != a;
});
