// 今の地球のプレートと地形を入れて、力の釣り合いの式が実際の速さと向きを、川の侵食が実際の土砂の量を出せるかを確かめる（planet/earth_plates.py）。
//
// data/earth_plates.npz の中身と出どころ:
//   plate, code  プレートの形（Bird 2003, PB2002。https://github.com/fraxen/tectonicplates ）
//   sub          沈み込む側と上側の組（PB2002 の境界の表）
//   spin         過去500万年の平均の回転 度/百万年（Müller et al. 2022 の、マントルに対する動き）。主なプレートだけ
//   slab_age, slab_kg, hot
//                過去10億年の海溝（Müller et al. 2022 の復元、2千万年ごと）から、どこも年5cmで、平均的な年齢の海底が沈んだとして
//                求めた、マントルの中の板（10^15 kg、mesh 16）と、底の熱い塊
// 海底の年齢は、水深から冷却の式で求める
#include "climate.h"
#include "earth.h"
#include "judge.h"
#include "surface.h"
#include "tectonics.h"

namespace {
Store data() {                                       // いまのフォルダーから上へ探す
    for (auto p = std::filesystem::current_path();; p = p.parent_path()) {
        if (auto f = p / "data" / "earth_plates.npz"; std::filesystem::exists(f)) return load_npz(f);
        if (p == p.parent_path()) throw std::runtime_error("data/earth_plates.npz がありません");
    }
}
Vec3 at(const Mesh& m, int64_t c) { return {m.pos[c * 3], m.pos[c * 3 + 1], m.pos[c * 3 + 2]}; }
std::vector<Vec3> spins(const Store& d) {            // ラジアン/百万年。わからないプレートは NaN
    std::vector<Vec3> w(NP, {NAN, NAN, NAN});
    const Array& s = d.at("spin");
    for (int64_t i = 0; i < s.size() / 3; i++) w[i] = Vec3{s.at(i * 3), s.at(i * 3 + 1), s.at(i * 3 + 2)} * (M_PI / 180);
    return w;
}

class EarthPlates {
public:
    Tectonics T;
    const Mesh& m;
    std::vector<int32_t> plate;
    std::vector<std::string> code;
    Mask land, known;
    std::vector<Vec3> real;                          // 実際の速さ km/百万年
    explicit EarthPlates(int f = 64) : T({.f = f, .seed = 1, .t_total = 10}), m(T.m), land(T.m.n), known(T.m.n), real(T.m.n) {
        const Store d = data();
        std::vector<F3> x(m.n);
        for (int64_t c = 0; c < m.n; c++) x[c] = {(float)m.pos[c * 3], (float)m.pos[c * 3 + 1], (float)m.pos[c * 3 + 2]};
        const auto near = get_mesh(64).locate(x).near();
        const auto z = earth_topo(f);
        const auto w = spins(d);
        std::vector<int32_t> kind(m.n);
        std::vector<float> age(m.n), hc(m.n);
        for (int64_t c = 0; c < m.n; c++) {
            const int p = plate.emplace_back((int32_t)d.at("plate").at(near[c]));
            land[c] = kind[c] = z[c] > -2000;
            const float q = std::max(-z[c] - 2600.0f, 0.0f) / 350.0f;
            age[c] = std::clamp(q * q, 1.0f, 160.0f), hc[c] = land[c] ? 38.0f : 7.0f;
            known[c] = std::isfinite(w[p].x);
            if (known[c]) real[c] = cross(w[p], at(m, c)) * R_KM;
        }
        T.plate.set(plate), T.kind.set(kind), T.age.set(age), T.hc.set(hc);
        std::fill(T.pol.begin(), T.pol.end(), 0), std::fill(T.young.begin(), T.young.end(), 0.0f);
        for (int64_t i = 0; i < d.at("sub").size(); i += 2) {
            const int a = (int)d.at("sub").at(i), b = (int)d.at("sub").at(i + 1);
            T.pol[a * NP + b] = 1, T.pol[b * NP + a] = -1;
        }
        const Array &t = d.at("slab_age"), &kg = d.at("slab_kg"), &names = d.at("code");
        const int64_t n = T.mantle.m.n;
        T.mantle.slab.clear();
        for (int64_t i = 0; i < t.size(); i++) {
            auto& s = T.mantle.slab.emplace_back(Mantle::Slab{-t.at(i), std::vector<double>(n)});
            for (int64_t c = 0; c < n; c++) s.kg[c] = kg.at(i * n + c) * 1e15;
        }
        T.mantle.hot = as_list<double>(d.at("hot"));
        const int64_t k = (int64_t)names.bytes.size() / 4 / names.size();    // 1文字4バイト
        for (int64_t i = 0; i < names.size(); i++) {
            std::string s;
            for (int64_t j = 0; j < k; j++)
                if (char a = names.bytes[(i * k + j) * 4]) s += a;
            code.push_back(s);
        }
    }
    std::vector<Vec3> solve() {                      // 力の釣り合いから求めた速さ km/百万年
        std::fill(T.w.begin(), T.w.end(), Vec3{});
        T.upload_plates(), T.pull_under();
        for (int i = 0; i < 25; i++) T.velocities(0.5);                      // 境界の力は速さで変わるので、落ち着くまでくり返す
        std::vector<Vec3> v(m.n);
        for (int64_t c = 0; c < m.n; c++) v[c] = cross(T.w[plate[c]], at(m, c)) * R_KM;
        return v;
    }
    // 速さの2乗平均の平方根。on: 数えるマス。動きのわかっているプレートだけを数える
    template <class V, class F> double size(V v, F on) const {
        double s = 0, a = 0;
        for (int64_t c = 0; c < m.n; c++)
            if (known[c] && on(c)) s += dot(v(c), v(c)) * m.area[c], a += m.area[c];
        return std::sqrt(s / a);
    }
    void print(const std::vector<Vec3>& v) const {
        auto mine = [&](int64_t c) { return v[c]; };
        auto his = [&](int64_t c) { return real[c]; };
        auto all = [](int64_t) { return true; };
        auto on = [&](int64_t c) { return land[c] != 0; };
        auto off = [&](int64_t c) { return !land[c]; };
        double both = 0, a = 0;
        for (int64_t c = 0; c < m.n; c++)
            if (known[c]) both += dot(v[c], real[c]) * m.area[c], a += m.area[c];
        printf("大陸 %.0f（実際 %.0f） 海 %.0f（実際 %.0f） km/百万年\n", size(mine, on), size(his, on), size(mine, off), size(his, off));
        printf("向きの一致 %.2f（1で完全に一致） 食い違いの大きさ %.2f（実際の速さに対する比）\n", both / a / size(mine, all) / size(his, all), size([&](int64_t c) { return v[c] - real[c]; }, all) / size(his, all));
        for (size_t i = 0; i < code.size(); i++) {
            auto here = [&](int64_t c) { return plate[c] == (int32_t)i; };
            if (const double s = size(mine, here); std::isfinite(s)) printf("  %s  %3.0f（実際 %.0f）\n", code[i].c_str(), s, size(his, here));
        }
    }
};

// 今の地球で、プレートが近づき合っている境界の場所
std::vector<Vec3> converging() {
    const Store d = data();
    const Mesh& m = get_mesh(64);
    const auto p = as_list<int32_t>(d.at("plate"));
    const auto w = spins(d);
    std::vector<uint8_t> sub(NP * NP);
    for (int64_t i = 0; i < d.at("sub").size(); i += 2) {
        const int a = (int)d.at("sub").at(i), b = (int)d.at("sub").at(i + 1);
        sub[a * NP + b] = sub[b * NP + a] = 1;
    }
    auto speed = [&](int64_t c) { return cross(w[p[c]], at(m, c)) * R_KM; };
    std::vector<Vec3> r;
    for (int64_t c = 0; c < m.n; c++)
        for (int k = 0; k < 6; k++) {
            const int64_t q = std::max(m.nb[c * 6 + k], 0);
            if (p[q] == p[c]) continue;
            const Vec3 e = at(m, q) - at(m, c);
            if (dot(speed(c) - speed(q), e / std::max(norm(e), 1e-9)) > 8 || sub[p[c] * NP + p[q]]) {      // 年8mm を超える速さで近づく
                r.push_back(at(m, c));
                break;
            }
        }
    return r;
}

// 川が海へ運んでいた土砂 億トン/年（人間の影響がない時代の見積もり。Syvitski et al. 2005 の表1。川底を転がる分は入っていない）と、およその範囲
struct Load { const char* name; double real; bool (*in)(double la, double lo); };
const Load LOADS[] = {
    {"アジア", 54.5, [](double la, double lo) { return la > 9 && lo > 45 && !(la < 13 && lo < 52); }},
    {"南米", 26.8, [](double la, double lo) { return la < 8 && la > -57 && lo > -82 && lo < -34; }},
    {"北米", 23.5, [](double la, double lo) { return la > 8 && lo < -52; }},
    {"アフリカ", 13.1, [](double la, double lo) { return la > -36 && la < 37 && lo > -19 && lo < 52 && !(lo > 43 && la > 13) && !(la > 31 && lo > 33); }},
    {"欧州", 9.2, [](double la, double lo) { return la > 37 && lo > -12 && lo <= 45; }},
    {"インドネシア", 9.0, [](double la, double lo) { return la > -11 && la < 9 && lo > 95 && lo < 160; }},
    {"豪州", 4.2, [](double la, double lo) { return la < -11 && la > -50 && lo > 110; }},
};
constexpr double ROCK = 2700;                        // 土砂を岩の体積に直すときの密度 kg/m3
constexpr double BELT_KM = 1000;                     // 縮んでいる境界からこの距離までを、造山の続く所（岩が削れやすい）とみなす。自分で決めた値

// 今の地球の地形で、モデルの川（と氷河）が海へ運ぶ土砂 億トン/年。氷床の地域（南極、グリーンランド、アイスランド）を除く。先頭が全体、あとは LOADS の順
std::vector<double> river_load(int f, double dt = 2e5) {
    const Mesh& m = get_mesh(f);
    const auto z = earth_topo(f), zc = earth_topo(64);
    Mask ocean(zc.size());
    std::vector<float> high(zc.size());
    for (size_t c = 0; c < zc.size(); c++) ocean[c] = zc[c] <= 0, high[c] = std::max(zc[c], 0.0f);
    Climate clim(ClimateParams{.f = 64});
    Annual a = coarse_annual(clim, zc, ocean);
    for (float& v : a.p) v = std::max(v, 0.01f);
    std::vector<float> wind(&a.u.data()->x, &a.u.data()->x + a.u.size() * 3), hard(m.n), sed(m.n);
    const auto belt = converging();
    parallel(m.n, [&](int64_t from, int64_t to) {
        for (int64_t c = from; c < to; c++) {
            double d = -1;
            for (auto& x : belt) d = std::max(d, dot(x, at(m, c)));
            const bool near = std::acos(std::clamp(d, -1.0, 1.0)) * R_KM < BELT_KM;
            hard[c] = (float)(1.1 * (0.22 + 0.9 * std::exp(-(near ? 10.0 : 300.0) / 90.0)));       // 地殻変動の計算と同じ式。1.1 は岩ごとのばらつきの平均
            sed[c] = z[c] > 0 && z[c] < 300 ? 1000.0f : 0.0f;
        }
    });
    auto up = [&](const std::vector<float>& v, int w = 1) { return gpu().array(to_mesh(v, 64, f, w)); };
    Surface::In in{.z = gpu().array(z), .sea = 0, .dt = dt, .precip = up(a.p), .tmean = up(a.t), .tz = up(high), .wind = up(wind, 3), .hard = gpu().array(hard), .sed = gpu().array(sed)};
    in.phi = (float)((RHO_M - RHO_C) / RHO_M), in.phi_sea = (float)((RHO_M - RHO_S) / (RHO_M - RHO_W)), in.ice_iters = 24, in.marine_iters = 8, in.wind_iters = 8;
    std::vector<double> r(1 + std::size(LOADS));
    for (int turn = 0; turn < 2; turn++) {                                   // 風や化学的風化の分は、川のない計算との差で除く
        SurfaceParams p;
        if (turn) p.k_river = 1e-14f;
        Surface s(m, p);
        const auto dz = gpu().list<float>(s.step(in).first), area = gpu().list<float>(s.area);
        const auto base = gpu().list<int32_t>(s.base);
        for (int64_t c = 0; c < m.n; c++) {
            const double la = m.lat[c] * (180 / M_PI), lo = m.lon[c] * (180 / M_PI);
            if (base[c] || !(la > -60) || (la > 59 && lo > -73 && lo < -12)) continue;
            const double v = -(double)dz[c] * area[c] / 1000 / dt * ROCK / 100 * (turn ? -1 : 1);      // km3/年 → 億トン/年
            r[0] += v;
            for (size_t i = 0; i < std::size(LOADS); i++) r[i + 1] += LOADS[i].in(la, lo) ? v : 0;
        }
    }
    return r;
}
}  // namespace

int judge_plates(const Job&) {
    EarthPlates E;
    E.print(E.solve());
    const auto q = river_load(256);
    printf("川が海へ運ぶ土砂 %.0f 億t/年（過去5.4億年の平均 50、氷河期の260万年 114、人間の影響の前 140）\n  ", q[0]);
    for (size_t i = 0; i < std::size(LOADS); i++) printf("%s%s %.0f（%.0f）", i ? "、" : "", LOADS[i].name, q[i + 1], LOADS[i].real);
    printf("\n");
    return 0;
}
