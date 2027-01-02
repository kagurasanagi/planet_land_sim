// 部品: 乱数、グラフ、近い点の組、数の計算、状態の保存
#include <set>

#include "graph.h"
#include "near.h"
#include "num.h"
#include "rng.h"
#include "toy.h"

static Test rng_("rng", [](Check& c) {                                     // numpy の default_rng([1, 2]) と、全部のビットまで同じ数が、同じ順に出る。違うと、同じ種でも別の惑星になる
    Rng g{1, 2};
    auto is = [&](const char* what, double got, double want) { c.number(what, got, want, 0); };
    auto all = [&](const char* what, const auto& got, std::vector<double> want) {
        is(what, got.size(), want.size());
        for (size_t i = 0; i < std::min(got.size(), want.size()); i++) is(what, got[i], want[i]);
    };
    is("random", g.random(), 0.44841514333227195), is("integers", g.integers(0, 1000), 938), is("normal", g.normal(1, 2), 2.273606697994163), is("uniform", g.uniform(3, 5), 3.5540467533862636);
    is("poisson", g.poisson(4), 2), is("poisson（多い）", g.poisson(40), 48), is("gamma", g.gamma(2, 3), 9.481253540967472), is("lognormal", g.lognormal(1, .5), 1.3503697688111085);
    is("binomial", g.binomial(20, .3), 9), is("exponential", g.exponential(2), 2.165739931221941), is("geometric", g.geometric(.2), 1), is("choice", g.choice({.1, .2, .3, .3, .1}), 1);
    all("pick", g.pick(10, 4), {7, 3, 8, 9}), all("permutation", g.permutation(6), {4, 5, 0, 3, 1, 2}), all("dirichlet", g.dirichlet({1, 2, 3}), {0.1712614130124242, 0.4926982254523103, 0.3360403615352656});
    is("gumbel", g.gumbel(1, 2), 3.5649478590607884);
    uint64_t s[6];
    g.save(s);
    Rng h{9};
    h.load(s);
    is("random", g.random(), 0.46753745366308963), is("状態を写した後", h.random(), 0.46753745366308963);
});

static Test graph("graph", [](Check& c) {                                  // 最短経路を、全部の点の組を調べる素朴な計算と比べる
    Rng g{5};
    for (int round = 0; round < 20; round++) {
        const int64_t n = 40;
        std::vector<int32_t> a, b, label;
        std::vector<double> w, d(n * n, INFINITY);
        for (int64_t i = 0; i < n; i++) d[i * n + i] = 0;
        for (int i = 0; i < 20 + round * 3; i++) {
            const int64_t x = g.integers(n), y = g.integers(n);
            if (x == y) continue;
            a.push_back((int32_t)x), b.push_back((int32_t)y), w.push_back(g.uniform(1, 9));
            d[x * n + y] = d[y * n + x] = std::min(d[x * n + y], w.back());
        }
        for (int64_t k = 0; k < n; k++)
            for (int64_t i = 0; i < n; i++)
                for (int64_t j = 0; j < n; j++) d[i * n + j] = std::min(d[i * n + j], d[i * n + k] + d[k * n + j]);
        const Graph net(n, a, b);
        const Ints from{0, 7};
        const Paths p = shortest(net, w, from);
        const int parts = components(net, label);
        std::set<int32_t> seen(label.begin(), label.end());
        c.number("集まりの数", parts, seen.size(), 0);
        for (int64_t i = 0; i < n; i++) {
            const double best = std::min(d[i], d[7 * n + i]);
            yes(c, "最短の距離", std::isinf(best) ? std::isinf(p.d[i]) : std::abs(p.d[i] - best) < 1e-9);
            if (p.up[i] >= 0) yes(c, "1つ前の点", d[p.up[i] * n + i] <= p.d[i] - p.d[p.up[i]] + 1e-9);
            else yes(c, "始点か、届かない点", i == 0 || i == 7 || std::isinf(p.d[i]));
            for (int64_t j = 0; j < n; j++) yes(c, "つながり", (label[i] == label[j]) == std::isfinite(d[i * n + j]));
        }
    }
});

static Test near_("near", [](Check& c) {                                   // 近い点の組を、全部の組を調べる素朴な計算と比べる
    Rng g{6};
    for (int n : {2, 17, 400}) {
        std::vector<double> pos;
        for (int i = 0; i < n; i++) {
            double v[3] = {g.normal(), g.normal(), g.normal()}, l = std::sqrt(dot3(v, v));
            for (double x : v) pos.push_back(x / l);
        }
        std::set<std::pair<int, int>> want, got;
        for (int i = 0; i < n; i++)
            for (int j = i + 1; j < n; j++) {
                double d[3];
                for (int k = 0; k < 3; k++) d[k] = pos[i * 3 + k] - pos[j * 3 + k];
                if (dot3(d, d) <= 0.3 * 0.3) want.insert({i, j});
            }
        const auto r = near_pairs(pos, 0.3);
        for (auto& p : r) got.insert({p[0], p[1]});
        yes(c, "近い点の組", got == want && r.size() == want.size());
    }
});

static Test num("num", [](Check& c) {
    std::vector<double> x;
    Rng g{7};
    for (int i = 0; i < 4001; i++) x.push_back(g.normal());
    double s = 0;
    for (double v : x) s += v;
    c.number("和", np_sum(x), s, 1e-12), c.number("平均", np_mean(x), s / x.size(), 1e-12);
    c.number("中央値", np_median(std::vector<double>{5, 1, 4}), 4, 0), c.number("中央値（偶数個）", np_median(std::vector<double>{5, 1, 4, 2}), 3, 0);
    const auto o = np_argsort(x.size(), [&](int64_t i) { return std::nearbyint(x[i]); });
    bool ok = o.size() == x.size();
    for (size_t i = 1; i < o.size(); i++) {
        const double a = std::nearbyint(x[o[i - 1]]), b = std::nearbyint(x[o[i]]);
        ok &= a < b || (a == b && o[i - 1] < o[i]);                         // 同じ値は、元の順のまま
    }
    yes(c, "並べかえ", ok);
});

static Test state("state", [](Check& c) {                                  // 途中の状態を書き出して読むと、全部のビットが同じで、続きも同じ歴史になる
    auto w = toy_world(2, 120);
    const Store s = w->save();
    State again(s);
    c.states("読みなおした状態", again.save(), s, true);
    for (int y = 120; y < 150; y++) nations::step(*w, y), nations::step(again, y);
    c.states("続きの歴史", again.save(), w->save(), true);
});
