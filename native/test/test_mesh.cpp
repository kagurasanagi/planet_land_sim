// 格子と、GPU の窓口。見本は tools/golden.py mesh（npz）
#include "gold.h"
#include "mesh.h"
#include "npz.h"

static Test mesh("mesh", [](Check& c) {
    for (auto& f : files("mesh_")) {
        Store g = load_npz(f), h;
        const Mesh& m = get_mesh((int)g["f"].at(0));
        auto near = [&](const std::string& what, const auto& got, const Array& want, double tol) {
            if ((int64_t)got.size() != want.size()) return c.number(what + " の個数", (double)got.size(), (double)want.size(), 0);
            for (size_t i = 0; i < got.size(); i++) c.number(what, got[i], want.at(i), tol);
        };
        near("pos", m.pos, g["pos"], 1e-15), near("nb", m.nb, g["nb"], 0), near("area", m.area, g["area"], 1e-9), near("wid", m.wid, g["wid"], 1e-8), near("lat", m.lat, g["lat"], 1e-6), near("lon", m.lon, g["lon"], 1e-6);
        auto p = as_list<float>(g["pts"]);
        std::vector<F3> q(p.size() / 3);
        for (size_t i = 0; i < q.size(); i++) q[i] = {p[i * 3], p[i * 3 + 1], p[i * 3 + 2]};
        auto s = m.locate(q);
        std::vector<float> a(m.n), x(q.size());                       // 境目の点は、丸めでとなりの三角形にもなるので、なめらかな値を写した結果で比べる
        for (int64_t i = 0; i < m.n; i++) a[i] = (float)std::sin(3 * m.pos[i * 3] + 5 * m.pos[i * 3 + 1] - 2 * m.pos[i * 3 + 2]);
        for (size_t i = 0; i < q.size(); i++) x[i] = a[s.tri[i * 3]] * s.wt[i].x + a[s.tri[i * 3 + 1]] * s.wt[i].y + a[s.tri[i * 3 + 2]] * s.wt[i].z;
        near("locate", x, g["linear"], 2e-5);
        auto v = as_list<float>(g["val"]);
        near("upsample", upsample(v, m.f, 2 * m.f), g["up"], 0), near("nearest", upsample(v, m.f, 2 * m.f, true), g["upn"], 0), near("downsample", downsample(v, m.f, m.f / 4), g["down"], 2e-7);
        save_npz(f.parent_path() / "write.npz.tmp", g);                // 書いて読むと、同じになるか
        h = load_npz(f.parent_path() / "write.npz.tmp");
        std::filesystem::remove(f.parent_path() / "write.npz.tmp");
        c.states("npz", h, g, true);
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
