// 部品: 乱数とグラフが、numpy と scipy の答えと同じか
#include <stdexcept>

#include "gold.h"
#include "graph.h"
#include "rng.h"

// tools/golden.py の draw と、番号をそろえる
static std::vector<double> draw(Rng& g, int op, double a, double b, int64_t n, const std::vector<double>& p) {
    std::vector<double> r;
    auto each = [&](auto f) { for (int64_t i = 0; i < n; i++) r.push_back((double)f()); };
    auto put = [&](const auto& v) { r.assign(v.begin(), v.end()); };
    switch (op) {
    case 0: each([&] { return g.random(); }); break;
    case 1: each([&] { return g.integers((int64_t)a, (int64_t)b); }); break;
    case 2: each([&] { return g.normal(a, b); }); break;
    case 3: each([&] { return g.uniform(a, b); }); break;
    case 4: each([&] { return g.poisson(a); }); break;
    case 5: each([&] { return g.gamma(a, b); }); break;
    case 6: each([&] { return g.lognormal(a, b); }); break;
    case 7: each([&] { return g.binomial((int64_t)a, b); }); break;
    case 8: each([&] { return g.exponential(a); }); break;
    case 9: each([&] { return g.geometric(a); }); break;
    case 10: put(g.choice(p, n)); break;
    case 11: put(g.pick((int64_t)a, n)); break;
    case 12: put(g.pick(p, n)); break;
    case 13: put(g.permutation(n)); break;
    case 14: put(g.dirichlet(p)); break;
    case 15: r = {(double)g.choice(p)}; break;
    default: throw std::runtime_error("知らない引き方");
    }
    return r;
}

void test_rng(Check& c) {
    for (auto& f : files("rng_")) {
        Gold g = load(f);
        Rng r(g["seed"].list<uint64_t>());
        auto op = g["op"].list<double>(), pool = g["pool"].list<double>();      // op: 引き方, a, b, 個数, 重みの始まり, 重みの個数, 答えの始まり, 答えの個数
        const Array& out = g["out"];
        for (size_t i = 0; i + 8 <= op.size(); i += 8) {
            const double* o = &op[i];
            auto got = draw(r, (int)o[0], o[1], o[2], (int64_t)o[3], {pool.begin() + (int64_t)o[4], pool.begin() + (int64_t)(o[4] + o[5])});
            std::string name = f.filename().string() + " " + std::to_string(i / 8) + "回目 引き方" + std::to_string((int)o[0]);
            c.number(name + " 個数", (double)got.size(), o[7], 0);
            for (size_t k = 0; k < got.size() && k < o[7]; k++) c.number(name, got[k], out.at((int64_t)o[6] + k), 0);      // 乱数は、小数も完全一致
        }
        uint64_t s[6];
        r.save(s);
        for (int k = 0; k < 6; k++) c.number("状態", s[k] == g["state"].as<uint64_t>()[k], 1, 0);
    }
}

void test_graph(Check& c) {
    for (auto& f : files("graph_")) {
        Gold g = load(f);
        Graph net(g["d"].size(), g["a"].list<int32_t>(), g["b"].list<int32_t>());
        Paths p = shortest(net, g["w"].list<double>(), g["from"].list<int64_t>());
        c.same("距離", p.d.data(), p.d.size(), "f8", g["d"]);
        c.same("前の点", p.up.data(), p.up.size(), "i4", g["up"]);
        std::vector<int32_t> l;
        c.number("集まりの数", components(net, l), g["parts"].at(0), 0);
        c.same("集まり", l.data(), l.size(), "i4", g["label"]);
    }
}
