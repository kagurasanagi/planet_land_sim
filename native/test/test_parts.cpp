// 部品: 乱数、グラフ、数の計算、集まりの並びが、numpy、scipy、Python の答えと同じか
#include <stdexcept>

#include "gold.h"
#include "graph.h"
#include "near.h"
#include "num.h"
#include "pyset.h"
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
        Store g = load_store(f);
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
        Store g = load_store(f);
        Graph net(g["d"].size(), g["a"].list<int32_t>(), g["b"].list<int32_t>());
        Paths p = shortest(net, g["w"].list<double>(), g["from"].list<int64_t>());
        c.same("距離", p.d.data(), p.d.size(), "f8", g["d"]);
        c.same("前の点", p.up.data(), p.up.size(), "i4", g["up"]);
        std::vector<int32_t> l;
        c.number("集まりの数", components(net, l), g["parts"].at(0), 0);
        c.same("集まり", l.data(), l.size(), "i4", g["label"]);
    }
}

// 全部のビットが同じか
template <class T> static void exact(Check& c, const std::string& name, const std::vector<T>& got, const Array& want) {
    c.number(name + " 個数", got.size(), want.size(), 0);
    for (size_t i = 0; i < got.size() && i < (size_t)want.size(); i++) c.number(name + "[" + std::to_string(i) + "]", got[i], want.at(i), 0);
}

template <class T> static void numbers(Check& c, Store& g, const std::string& k) {
    auto x = g["x" + k].list<T>();
    auto each = [&](const std::string& name, auto f) {
        std::vector<T> r;
        for (T v : x) r.push_back(f(v));
        exact(c, name, r, g[name]);
    };
    each("exp" + k, [](T v) { return std::exp(v); });
    each("log" + k, [](T v) { return std::log(std::abs(v)); });
    each("sqrt" + k, [](T v) { return std::sqrt(std::abs(v)); });
    each("tanh" + k, [](T v) { return std::tanh(v); });
    each("sin" + k, [](T v) { return std::sin(v); });
    each("cos" + k, [](T v) { return std::cos(v); });
    each("acos" + k, [](T v) { return std::acos((T)clip(v, -1, 1)); });
    const double p[] = {0.5, 2, 0.6, 0.7, 1.5, 1.6};
    for (int i = 0; i < 6; i++) each("pow" + k + "_" + std::to_string(i), [&](T v) { return np_pow(std::abs(v), (T)p[i]); });
    std::vector<T> some;
    for (int n : {1, 2, 3, 7, 8, 9, 40, 127, 128, 129, 1000, 4001}) {
        std::vector<T> y(x.begin(), x.begin() + n);
        some.insert(some.end(), {np_sum(y), np_mean(y), np_median(y)});
    }
    exact(c, "some" + k, some, g["some" + k]);
    exact(c, "sort" + k, np_argsort(x.size(), [&](int64_t i) { return std::nearbyint(x[i]); }), g["sort" + k]);
}

// 近い点の組。並ぶ順も比べる
void test_near(Check& c) {
    Store g = load_store(files("near_")[0]);
    for (int i = 0; g.count("pos" + std::to_string(i)); i++) {
        auto r = near_pairs(g["pos" + std::to_string(i)].list<double>(), 800 / 6371.0);
        c.same("pair" + std::to_string(i), r.data(), r.size() * 2, "i4", g["pair" + std::to_string(i)]);
    }
}

void test_num(Check& c) {
    for (auto& f : files("num_")) {
        Store g = load_store(f);
        numbers<float>(c, g, "32"), numbers<double>(c, g, "64");
        std::vector<double> r, dot;
        for (int i = -20; i < 20; i++) r.push_back(std::nearbyint(i / 4.0));
        exact(c, "rint", r, g["rint"]);
        for (int n : {4, 5, 6, 7, 2810}) {
            std::string k = std::to_string(n);
            exact(c, "waves" + k, waves(g["B" + k].as<double>(), n, g["v" + k].as<float>()), g["waves" + k]);
        }
        const double* p = g["pos"].as<double>();
        for (int i = 0; i < 200; i++)
            for (int j = 0; j < 200; j++) dot.push_back(dot3(p + i * 3, p + j * 3));
        exact(c, "dot", dot, g["dot"]);
        std::vector<int64_t> in = g["set_in"].list<int64_t>(), out;
        for (size_t i = 0; i < in.size(); i += in[i] + 1) {
            auto v = PySet(std::vector<int64_t>(in.begin() + i + 1, in.begin() + i + 1 + in[i])).list();
            out.push_back(v.size()), out.insert(out.end(), v.begin(), v.end());
        }
        exact(c, "set", out, g["set_out"]);
    }
}
