#include "geology.h"

#include <numeric>

#include "npz.h"

namespace {
constexpr double RATE[] = {0, 3.3e-6, 3.3e-6, 2.0e-6, 0.9e-6};     // M7以上の回数 /年。境目の長さ1km、ずれる速さ1mm/年あたり
constexpr double SEA[] = {0, 1.0, 1.0, 0.2, 0.03};                 // 両側が海底のときの倍率（薄く熱い海底では、大きな地震が少ない）
constexpr double LEAST = 6.5, REACH = 250;                         // 数えるマグニチュードの下限、境目から震源になる土地までの距離の上限 km
constexpr int KINDS = 5, RES = 7;
}

Hazard hazard(const Store& D, const Land& L) {
    const Mesh& m = get_mesh((int)D.at("f").at(0));
    const auto p = as_list<int32_t>(D.at("c_plate")), type = as_list<int32_t>(D.at("c_btype")), crust = as_list<int32_t>(D.at("c_kind"));
    const auto w = as_list<double>(D.at("w"));
    Hazard h{Reals(L.m.n), std::vector<int8_t>(L.m.n)};
    Ints land;
    for (int64_t i = 0; i < L.m.n; i++)
        if (L.land[i]) land.push_back(i);
    struct Row { double rate = 0; int kind = 0, n = 0; int64_t to[4]; double share[4]; };
    std::vector<Row> rows(m.n);
    parallel(m.n, [&](int64_t from, int64_t to) {
        for (int64_t c = from; c < to; c++) {
            const double* x = &m.pos[c * 3];
            int cnt = 0;
            double sum = 0;
            bool sea = crust[c] == 0;
            for (int k = 0; k < 6; k++) {
                const int32_t q = m.nb[c * 6 + k];
                if (q < 0 || p[q] == p[c]) continue;
                double d[3], v[3];
                for (int i = 0; i < 3; i++) d[i] = w[p[c] * 3 + i] - w[p[q] * 3 + i];
                v[0] = d[1] * x[2] - d[2] * x[1], v[1] = d[2] * x[0] - d[0] * x[2], v[2] = d[0] * x[1] - d[1] * x[0];
                sum += std::sqrt(dot3(v, v)) * R_KM;                // ずれる速さ km/100万年 = mm/年
                cnt++;
                if (crust[q] != 0) sea = false;
            }
            if (!cnt) continue;
            constexpr int KIND[] = {0, 1, 1, 2, 4, 3};
            Row& r = rows[c];
            r.kind = KIND[type[c]];
            r.rate = RATE[r.kind] * (sea ? SEA[r.kind] : 1.0) * (sum / cnt) * m.dx_km / 2;       // 境目の両側のマスを数えるので、長さは半分ずつ
            if (r.rate <= 0) continue;
            double near[4] = {9, 9, 9, 9};
            for (int64_t j : land) {                                // 一番近い4つの陸
                double d[3], v;
                for (int i = 0; i < 3; i++) d[i] = L.m.pos[j * 3 + i] - x[i];
                if ((v = dot3(d, d)) >= near[3]) continue;
                int k = std::min(r.n, 3);
                for (; k > 0 && near[k - 1] > v; k--) near[k] = near[k - 1], r.to[k] = r.to[k - 1];
                near[k] = v, r.to[k] = j, r.n = std::min(r.n + 1, 4);
            }
            double all = 0, most = 0;
            for (int k = 0; k < r.n; k++) {
                const double d = std::sqrt(near[k]) * R_KM;         // 沈み込む面は、陸の下へ斜めに続く
                r.share[k] = d < REACH ? std::exp(-std::max(d - (r.kind == 1 ? 120 : 0), 0.0) / 80) : 0;
                all += r.share[k], most = std::max(most, r.share[k]);
            }
            for (int k = 0; k < r.n; k++) r.share[k] = r.share[k] / std::max(all, 1e-9) * most;
        }
    });
    Reals by(L.m.n * KINDS);
    for (int k = 0; k < 4; k++)
        for (const Row& r : rows)
            if (k < r.n) {
                const double v = r.rate * r.share[k] * std::pow(10, 7 - LEAST);
                h.rate[r.to[k]] += v, by[r.to[k] * KINDS + r.kind] += v;
            }
    for (int64_t c = 0; c < L.m.n; c++)
        if (h.rate[c] > 0) h.kind[c] = (int8_t)(std::max_element(&by[c * KINDS], &by[c * KINDS] + KINDS) - &by[c * KINDS]);
    return h;
}

// 銅・錫・金銀は造山帯、鉄は古い地殻、塩は乾いた土地に多い。割合は、ここで決めた値
std::vector<float> resources(const Store& D, const Land& L, uint32_t seed) {
    const int64_t n = L.m.n;
    const auto p = parents((int)D.at("f").at(0), L.m.f);
    Reals cnt(n);
    for (int32_t i : p) cnt[i]++;
    auto mean = [&](const char* k) {
        const Array& a = D.at(k);
        Reals r(n);
        for (size_t i = 0; i < p.size(); i++) r[p[i]] += a.at(i);
        for (int64_t i = 0; i < n; i++) r[i] /= std::max(cnt[i], 1.0);
        return r;
    };
    const Reals orog = mean("c_orog"), t = mean("orogt"), hc = mean("c_hc"), age = mean("c_age");
    Rng g{seed, 6};
    std::vector<float> r(n * RES);
    for (int64_t i = 0; i < n; i++) {
        double u[RES];
        for (double& v : u) v = g.random();
        if (!L.land[i]) continue;
        const double belt = clip(orog[i] / 0.4, 0, 1), dry = clip(1 - L.bio[6][i] / 0.4, 0, 1);
        const int64_t b = L.biome[i];
        const bool has[RES] = {
            u[0] < 0.04 + 0.25 * belt * std::exp(-t[i] / 400),
            u[1] < 0.004 + 0.06 * belt * (hc[i] > 38) * (t[i] > 60),
            u[2] < 0.20 + 0.20 * (age[i] > 900),
            u[3] < 0.012 + 0.09 * belt,
            u[4] < 0.04 + 0.20 * dry + 0.06 * L.sea_near[i] * dry,
            (b == 11 || b == 12 || b == 13 || b == 16) && L.crop[i] < 0.25,
            L.bio[0][i] > 24 && L.bio[6][i] > 0.8 && u[6] < 0.5,
        };
        for (int k = 0; k < RES; k++) r[i * RES + k] = has[k];
    }
    return r;
}
