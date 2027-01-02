// マントルと自転軸、理由の文、生き物を減らす出来事。見本は tools/golden_a.py parts words
#include <sstream>

#include "gold.h"
#include "mantle.h"
#include "peril.h"
#include "tectonics.h"

namespace {
// 見本の配列と比べる。tol は、値の大きさ（配列の中で一番大きい絶対値）に対する誤差
template <class T> void near(Check& c, const std::string& what, const T* got, int64_t n, const Array& want, double tol) {
    if (n != want.size()) return c.number(what + " の個数", (double)n, (double)want.size(), 0);
    double top = 1e-300, worst = 0;
    int64_t where = 0;
    for (int64_t i = 0; i < n; i++) top = std::max(top, std::abs(want.at(i)));
    for (int64_t i = 0; i < n; i++) {
        double d = std::abs((double)got[i] - want.at(i)) / top;
        if (!(d <= worst)) worst = d, where = i;
    }
    c.seen += n, c.worst = std::max(c.worst, worst);
    if (!(worst <= tol)) c.bad++, printf("    %s: 誤差 %.2e（%lld 番 %.10g、見本 %.10g）\n", what.c_str(), worst, (long long)where, (double)got[where], want.at(where));
}
template <class T> void near(Check& c, const std::string& what, const std::vector<T>& got, const Array& want, double tol) {
    if constexpr (std::is_same_v<T, Vec3>) near(c, what, &got.data()->x, (int64_t)got.size() * 3, want, tol);
    else near(c, what, got.data(), (int64_t)got.size(), want, tol);
}
void near(Check& c, const std::string& what, const Mat3& got, const Array& want, double tol) {
    double v[9];
    for (int i = 0; i < 9; i++) v[i] = got.a[i / 3][i % 3];
    near(c, what, v, 9, want, tol);
}
std::vector<std::string> lines(const Array& a) {
    std::vector<std::string> r;
    std::stringstream s(std::string(a.bytes.begin(), a.bytes.end()));
    for (std::string l; std::getline(s, l);) r.push_back(l);
    return r;
}
void same(Check& c, const std::vector<std::string>& got, const std::vector<std::string>& want, const std::string& what) {
    int shown = 0;
    c.number(what + " の行数", (double)got.size(), (double)want.size(), 0);
    for (size_t i = 0; i < std::min(got.size(), want.size()); i++) {
        c.seen++;
        if (got[i] == want[i]) continue;
        c.bad++;
        if (shown++ < 5) printf("    %s %zu 行:\n      C++    %s\n      Python %s\n", what.c_str(), i, got[i].c_str(), want[i].c_str());
    }
}
std::string fmt(const char* f, auto... a) {
    char b[256];
    snprintf(b, sizeof b, f, a...);
    return b;
}
}  // namespace

static Test parts("mantle", [](Check& c) {
    for (auto& file : files("tect_parts")) {
        Store g = load_store(file);
        const auto dep = as_list<double>(g["dep"]);
        const double how[3][3] = {{10, 30, 2}, {1, 1, 2}, {10, 100, 3}};
        for (int i = 0; i < 3; i++) near(c, "excitation", flow4::excitation(dep, how[i][0], how[i][1], (int)how[i][2]), g["excite" + std::to_string(i)], 1e-10);
        auto p = flow4::traction(30);
        std::vector<double> flat;
        for (auto& r : p.out) flat.insert(flat.end(), r.begin(), r.end());
        near(c, "traction の深さ", p.d, g["pull_d"], 1e-12), near(c, "traction", flat, g["pull"], 1e-9);
        auto r = flow4::resist(30, 4e20, 20);
        near(c, "resist（集まる）", r.pol, g["pol"], 1e-10), near(c, "resist（ねじれる）", r.tor, g["tor"], 1e-10);

        const Mesh& m16 = get_mesh(16);
        std::vector<Vec3> x(m16.n);
        for (int64_t i = 0; i < m16.n; i++) x[i] = {m16.pos[i * 3], m16.pos[i * 3 + 1], m16.pos[i * 3 + 2]};
        Harmonics h(x, 12);
        near(c, "球面調和関数", h.Y, g["Y"], 1e-12), near(c, "その傾き", h.dY, g["dY"], 2e-6);
        auto plate = as_list<int32_t>(g["plate"]);
        std::vector<int> ids;
        for (int i = 0; i < 9; i++)
            if (std::count(plate.begin(), plate.end(), i)) ids.push_back(i);
        PlateDrag D(get_mesh(32), 30, 4e20, 3e15);
        near(c, "プレートの抵抗", D.matrix(plate, ids), g["drag"], 5e-3);           // 2つの粗いマスのちょうど真ん中のマスは、丸めで割り当て先が変わる
        D.at = as_list<int32_t>(g["drag_at"]);
        near(c, "プレートの抵抗（割り当て先をそろえる）", D.matrix(plate, ids), g["drag"], 1e-6);

        Mantle M;
        auto cells = as_list<double>(g["cells"]), kg = as_list<double>(g["kg"]);
        for (int t = 0; t < 200; t++) {
            std::vector<Vec3> at(30);
            for (int i = 0; i < 30; i++) at[i] = {cells[(t * 30 + i) * 3], cells[(t * 30 + i) * 3 + 1], cells[(t * 30 + i) * 3 + 2]};
            std::vector<double> cover;
            for (auto& q : M.x) cover.push_back(q.y * 0.6 + q.z * 0.8 > 0.5);
            M.insulate(1, cover);
            M.step(t, 1, at, {kg.begin() + t * 30, kg.begin() + (t + 1) * 30});
        }
        near(c, "R", M.R, g["R"], 1e-8), near(c, "I", M.I, g["I"], 1e-8), near(c, "lag", M.lag, g["lag"], 1e-8), near(c, "fossil", *M.fossil, g["fossil"], 1e-8);
        near(c, "hot", M.hot, g["hot"], 1e-8), near(c, "warm", M.warm, g["warm"], 1e-10), near(c, "pull", M.pull(200), g["flow"], 5e-7), near(c, "hanging", M.hanging(200), g["hang"], 1e-8);
        near(c, "shift", std::vector<double>{M.shift(20, 180), M.moved(20, 180)}, g["shift"], 1e-8), near(c, "sea_shift", M.sea_shift(), g["sea"], 1e-8), near(c, "slabs_since", M.slabs_since(200, 150), g["since"], 1e-8), near(c, "path", M.path(50), g["path"], 1e-8);
        auto f = M.fields(200);
        for (auto* v : {&f.deep, &f.hot}) f.slab.insert(f.slab.end(), v->begin(), v->end());
        near(c, "fields", f.slab, g["fields"], 1e-6);

        Rng rng({5});
        std::vector<F3> q(m16.n);
        for (int64_t i = 0; i < m16.n; i++) q[i] = {(float)x[i].x, (float)x[i].y, (float)x[i].z};
        near(c, "fbm", fbm(q, rng, 3, 4), g["fbm"], 2e-6);
        c.number("海面", sea_level(as_list<float>(g["z"]), get_mesh(64).area, 1.362e9), g["level"].at(0), 2e-5);     // Python は32ビットの小数で足していくので、1mm ほど違う
    }
});

static Test words("why", [](Check& c) {
    for (auto& file : files("tect_words")) {
        Store g = load_store(file);
        auto a = as_list<double>(g["args"]);
        const double* p = a.data();
        std::vector<std::string> s;
        for (int k = 0; k < 300; k++) {
            const double* v = p;
            p += 8;
            s.insert(s.end(), {why::span(v[0] * 300), why::merge(900 + 4000 * v[1], 90 * v[2], 30 * v[3] - 3), why::rift(v[0], v[1], v[2], v[3], v[4], int(20 * v[5]), 14, 3 * v[6]), why::crack(v[0], v[1], v[2], int(20 * v[5]), 14, 3 * v[6]),
                               why::trench(300 * v[0], v[1], 4 * v[2]), why::plume(v[0]), why::round2(1e5 * std::pow(v[0], 3))});
            Mat3 I[5];
            for (auto& q : I)
                for (int i = 0; i < 9; i++) q.a[i / 3][i % 3] = *p++;
            s.push_back(why::pole({I[0], I[1]}, {I[2], I[3]}, I[4], 1e-5 * v[7]));
            why::Era e[2];
            for (auto& q : e) q.co2 = *p++, q.volcano = *p++, q.wear = *p++, q.polar = *p++, q.high = *p++, q.ice = *p++, q.pole = *p++;
            s.push_back(why::climate(e[0], e[1]));
        }
        same(c, s, lines(g["text"]), "理由の文");
    }
});

static Test sky("peril", [](Check& c) {
    using namespace peril;
    for (auto& file : files("tect_words")) {
        Store g = load_store(file);
        std::vector<double> y;
        for (int i = 0; i < 40; i++) {
            double v = 0.01 + i * (0.99 / 39);
            for (double q : {gas(6 * v), airless(30 * v), shiver(25 * v), crater(40 * v), strike(40 * v, Rock::thick), strike(40 * v, Rock::land), strike(40 * v, Rock::sea), ozone_nova(150 * v), ozone_burst(2000 * v), scorch(v, 1.5)}) y.push_back(q);
        }
        near(c, "消える割合の式", y, g["curves"], 1e-12);
        const Mesh& m = get_mesh(16);
        std::vector<std::string> L;
        for (int seed = 0; seed < 40; seed++) {
            Perils P(seed);
            std::deque<Happening> ev;
            const double co2 = 300.0 + 200 * seed;
            Scene s{.t = 0, .total = 1000, .co2 = co2, .frozen = seed % 7 == 6};
            s.probe = [&](double v) { return std::log(v / co2) * 5; };
            s.at = [&](const Vec3& x) {
                int64_t k = 0;
                double best = -2;
                for (int64_t i = 0; i < m.n; i++)
                    if (double d = m.pos[i * 3] * x.x + m.pos[i * 3 + 1] * x.y + m.pos[i * 3 + 2] * x.z; d > best) best = d, k = i;
                return Ground{100.0 * std::sin(5 * m.pos[k * 3]), m.pos[k * 3 + 1] > 0, m.pos[k * 3 + 2] > 0 ? 3.0 : 0.5};
            };
            s.note = [&](Happening h) { return ev.push_back(std::move(h)), &ev.back(); };
            for (int t = 2; t <= 1000; t += 2) {
                s.t = t;
                P.step(s, 2);
                if (t % 50 == 0) {
                    Happening* e = s.note({.t = (double)t, .kind = "lip", .text = "噴火"});
                    P.erupt(s, 0.5 + 5.0 * ((seed * 7 + t / 50) % 20) / 20, t % 150 != 0, t % 200 ? e : nullptr);
                }
                if (auto [lost, w] = P.take(); lost) L.push_back(fmt("%.6f ", lost) + w);
            }
            auto num = [](const std::optional<double>& v) { return !v ? std::string("0") : fmt("%.15g", *v); };
            for (auto& e : ev) L.push_back(fmt("%.1f ", e.t) + e.kind + " " + e.text + " " + e.why + " " + std::to_string(e.luck) + " " + num(e.size) + " " + e.then);
            L.push_back(fmt("%.4f %.3f", P.jolt, P.puff));
        }
        same(c, L, lines(g["sky"]), "宇宙からの出来事");
    }
});
