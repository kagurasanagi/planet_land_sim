#include "people.h"

#include <array>
#include <numeric>
#include <queue>
#include <stdexcept>

#include "geology.h"
#include "npz.h"
#include "parts.h"

namespace {
constexpr int FL = 128, FS = 64;                   // 言語の格子（約60km）と、国の格子（約120km。論文のマスは100km）
constexpr double SAIL = 3.0;                       // 船で広がる速さ km/年。ラピタの人々は年7〜9kmほど（約4500kmを500〜600年。Kirch & Hunt 1988）。それより控えめに、自分で決めた値
constexpr float KM2 = (float)(R_KM * R_KM);
//                      海 雨林 季節林 サバ 照葉 落葉 混交 針葉 タイガ 寒混 寒落 低木 暖草 冷草 ツンド 砂漠 半砂 極砂 氷
constexpr double WALK[] = {0, 2.6, 2.0, 1.15, 1.5, 1.4, 1.5, 1.6, 1.9, 1.8, 2.0, 1.2, 1.0, 1.0, 2.2, 3.6, 2.2, 8.0, 40.0};
constexpr int ICE_CAP = 18, BIOMES = 19;

double gap(const Mesh& m, int64_t i, int64_t j) {                // 2点の直線の距離（単位球）
    double d[3];
    for (int k = 0; k < 3; k++) d[k] = m.pos[i * 3 + k] - m.pos[j * 3 + k];
    return std::sqrt(dot3(d, d));
}

// 細かい格子での、農耕の向き（0〜1）と、人口密度（人/km2、産業化より前）
void suitability(Fine& w) {
    const Mesh& m = w.m;
    auto ramp = [](float v, float a, float c) { return std::clamp((v - a) / (c - a), 0.0f, 1.0f); };
    std::vector<float> river(m.n), r;
    parallel(m.n, [&](int64_t from, int64_t to) {
        for (int64_t i = from; i < to; i++)
            if (w.q[i] > 250) river[i] = std::clamp(std::log10(w.q[i] / 250) + 0.5f, 0.0f, 1.0f);
    });
    for (int step = 0; step < 2; step++) {                        // 川のとなりのマスまで水を引ける
        r = river;
        parallel(m.n, [&](int64_t from, int64_t to) {
            for (int64_t i = from * 6; i < to * 6; i++)
                if (m.nb[i] >= 0) r[i / 6] = std::max(r[i / 6], river[m.nb[i]] * 0.6f);
        });
        river.swap(r);
    }
    w.crop.resize(m.n), w.dens.resize(m.n);
    parallel(m.n, [&](int64_t from, int64_t to) {
        for (int64_t i = from; i < to; i++) {
            const int b = w.biome[i];
            float s = 0;
            for (int k = 0; k < 6; k++) s += std::abs((m.nb[i * 6 + k] >= 0 ? w.z[m.nb[i * 6 + k]] : w.z[i]) - w.z[i]) / 6;
            const float heat = ramp(w.bio[4][i], 700, 2200), water = std::max(ramp(w.bio[6][i], 0.22f, 0.6f), river[i] * 0.95f);
            const float leach = 1 - 0.55f * ramp(w.bio[6][i], 0.9f, 0.99f) * ramp(w.bio[0][i], 20, 24);           // 熱帯雨林の土はやせている
            const float crop = b == 0 || b == ICE_CAP || w.lake[i] > 0 ? 0 : (float)((double)(heat * water * std::exp(-s / 160) * leach) * (w.wet[i] ? 0.45 : 1.0) * (w.z[i] > 3500 ? 0.2 : 1.0));
            w.crop[i] = crop;
            const bool grass = b == 3 || b == 11 || b == 12 || b == 13 || b == 16;
            const float wild = 0.02f + 0.10f * w.bio[7][i] / 1000;
            w.dens[i] = b == 0 || b == ICE_CAP || w.lake[i] > 0 ? 0 : (float)((double)(10 * std::pow(crop, 1.2f)) + 0.4 * grass + (double)wild);
        }
    });
}
}  // namespace

Fine::Fine(const Store& s) : m(get_mesh((int)s.at("f").at(0))), drop(s.count("drop") ? s.at("drop").at(0) : 120) {
    auto get = [&]<class T>(const char* k, const T*& p) {
        const Array& a = s.at(k);
        if (a.size() != m.n || a.bytes.size() != m.n * sizeof(T)) throw std::runtime_error(std::string("大きさか型が違います: ") + k);
        p = a.as<T>();
    };
    get("z", z), get("ice", ice), get("q", q), get("lake", lake), get("acc", acc), get("biome", biome), get("wet", wet), get("sea", sea), get("salt", salt), get("rec", rec);
    const Array& b = s.at("bio");
    for (int64_t k = 0; k < b.shape[0]; k++) bio.push_back(b.as<float>() + k * m.n);
    suitability(*this);
}

std::vector<int32_t> parents(int f, int fc) {
    const Mesh &a = get_mesh(f), &b = get_mesh(fc);
    std::vector<F3> p(a.n);
    for (int64_t i = 0; i < a.n; i++) p[i] = {(float)a.pos[i * 3], (float)a.pos[i * 3 + 1], (float)a.pos[i * 3 + 2]};
    auto tri = b.locate(p).tri;                                    // 1つ目が、一番近い点
    std::vector<int32_t> r(a.n);
    parallel(a.n, [&](int64_t from, int64_t to) {                  // 2つのちょうど真ん中の点が多い。GPU の丸めで変わらないように、まわりも見て、同じ近さなら番号の小さいほうに決める
        for (int64_t i = from; i < to; i++) {
            const int64_t c = tri[i * 3];
            int64_t to_ = c;
            double best = dot3(&a.pos[i * 3], &b.pos[c * 3]);
            for (int k = 0; k < 6; k++)
                if (const int64_t q = b.nb[c * 6 + k]; q >= 0) {
                    const double d = dot3(&a.pos[i * 3], &b.pos[q * 3]);
                    if (d > best + 1e-14 || (d > best - 1e-14 && q < to_)) best = std::max(best, d), to_ = q;
                }
            r[i] = (int32_t)to_;
        }
    });
    return r;
}

Land::Land(const Fine& w, int fc) : m(get_mesh(fc)), par(parents(w.m.f, fc)) {
    const int64_t n = m.n, N = w.m.n;
    Reals all(n), on(n);
    for (int64_t i = 0; i < N; i++) all[par[i]]++, on[par[i]] += !w.sea[i];
    auto mean = [&](auto v, const Reals& of, bool dry) {           // dry: 陸の点だけ
        Reals r(n);
        for (int64_t i = 0; i < N; i++)
            if (!dry || !w.sea[i]) r[par[i]] += (double)v(i);
        for (int64_t c = 0; c < n; c++) r[c] /= std::max(of[c], 1.0);
        return r;
    };
    auto lm = [&](auto v) { return mean(v, on, true); };
    landf = mean([&](int64_t i) { return !w.sea[i]; }, all, false);
    elev = lm([&](int64_t i) { return w.z[i]; }), relief = lm([&](int64_t i) { return (double)w.z[i] * w.z[i]; });
    for (int64_t c = 0; c < n; c++) relief[c] = std::sqrt(std::max(relief[c] - elev[c] * elev[c], 0.0));
    for (const float* b : w.bio) bio.push_back(lm([&](int64_t i) { return b[i]; }));
    wet = lm([&](int64_t i) { return w.wet[i]; }), lake = lm([&](int64_t i) { return w.lake[i] > 0; }), ice = lm([&](int64_t i) { return w.ice[i] > 0; });
    crop = lm([&](int64_t i) { return w.crop[i]; }), dens = lm([&](int64_t i) { return w.dens[i]; });
    bridge = mean([&](int64_t i) { return w.z[i] > (float)-w.drop; }, all, false);        // 氷期の陸の割合（陸の橋）
    q.resize(n), area.resize(n), biome.resize(n), land.resize(n), sea_near.resize(n), walk.resize(n);
    std::vector<std::array<int32_t, BIOMES>> cnt(n);
    for (int64_t i = 0; i < N; i++)
        if (!w.sea[i]) q[par[i]] = std::max(q[par[i]], w.lake[i] > 0 ? 0 : w.q[i]), cnt[par[i]][w.biome[i]]++;
    for (int64_t c = 0; c < n; c++) {
        cnt[c][0] = 0;
        auto top = std::max_element(cnt[c].begin(), cnt[c].end());
        biome[c] = top - cnt[c].begin(), land[c] = landf[c] > 0.35 && *top > 0, area[c] = m.area[c] * KM2;
    }
    for (int64_t c = 0; c < n; c++) {
        for (int k = 0; k < 6; k++)
            if (land[c] && !land[std::max(m.nb[c * 6 + k], 0)]) sea_near[c] = 1;
        double v = WALK[biome[c]] * (1 + relief[c] / 300) + 2.5 * wet[c] + 1.5 * lake[c] + 25 * ice[c];          // 1kmあたりの通りにくさ（草原=1）
        if (q[c] > 400 && biome[c] > 0) v = std::min(v, 1.0 + relief[c] / 300);                                    // 川ぞいは通りやすい
        walk[c] = (sea_near[c] ? 0.9 : 1.0) * v;
    }
}

Way way(const Mesh& m, const Reals& cost, const std::function<double(int64_t, int64_t)>& extra) {
    std::vector<int32_t> a, b;
    Reals w;
    for (int64_t i = 0; i < m.n; i++)
        for (int k = 0; k < 6; k++) {
            const int64_t j = m.nb[i * 6 + k];
            if (j <= i) continue;
            double v = gap(m, i, j) * R_KM * 0.5 * (cost[i] + cost[j]);
            if (extra) v *= extra(i, j);
            if (std::isfinite(v)) a.push_back((int32_t)i), b.push_back((int32_t)j), w.push_back(v);
        }
    return {Graph(m.n, a, b), std::move(w)};
}
int parts(const Mesh& m, const Mask& mask, std::vector<int32_t>& label) {
    std::vector<int32_t> a, b;
    for (int64_t i = 0; i < m.n * 6; i++)
        if (m.nb[i] > i / 6 && mask[i / 6] && mask[m.nb[i]]) a.push_back((int32_t)(i / 6)), b.push_back(m.nb[i]);
    return components(Graph(m.n, a, b), label);
}
Mask widen(const Mesh& m, Mask x, int r) {
    for (; r; r--) {
        Mask y = x;
        for (int64_t i = 0; i < m.n * 6; i++)
            if (m.nb[i] >= 0 && x[m.nb[i]]) y[i / 6] = 1;
        x.swap(y);
    }
    return x;
}

// ======================================================================
// 言語の区域
namespace {
struct Areas {
    std::vector<int32_t> lab;                      // 区域の番号（-1 = 対象外）
    Ints up;                                       // 親の区域
    Reals start;                                   // 始まりの年代の順番に使った値
};
// 空き地を埋めて区域に分ける。order の小さいマスから始め、cap() で決めた人口に達するまで、通りやすい隣のマスへ広がる。
// 次の区域は、もう埋まった所のとなりの空き地から始まり、となりの区域の娘になる
template <class Cap> Areas partition(Ints cells, const Reals& order, const Reals& pop, Cap cap, const Land& L, Rng& rng, const Ints* pred) {
    const Mesh& m = L.m;
    Areas r{std::vector<int32_t>(m.n, -1), {}, {}};
    Mask mask(m.n);
    for (int64_t c : cells) mask[c] = 1;
    std::stable_sort(cells.begin(), cells.end(), [&](int64_t a, int64_t b) { return order[a] < order[b]; });
    using Item = std::pair<double, int32_t>;
    for (int64_t s : cells) {
        if (r.lab[s] >= 0) continue;
        int64_t pa = -1;
        for (int k = 0; k < 6 && pa < 0; k++)
            if (int32_t q = m.nb[s * 6 + k]; q >= 0) pa = r.lab[q];
        if (pa < 0 && pred)                                         // 海を渡ってきた場合は、来た道をさかのぼる
            for (int64_t c = s, i = 0; i < 400 && (c = (*pred)[c]) >= 0; i++)
                if (r.lab[c] >= 0) { pa = r.lab[c]; break; }
        const int32_t k = (int32_t)r.up.size();
        r.up.push_back(pa), r.start.push_back(order[s]);
        double left = cap();
        std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
        heap.push({0.0, (int32_t)s});
        while (!heap.empty() && left > 0) {
            auto [d, c] = heap.top();
            heap.pop();
            if (r.lab[c] >= 0) continue;
            r.lab[c] = k, left -= pop[c];
            for (int j = 0; j < 6; j++)
                if (int32_t q = m.nb[(int64_t)c * 6 + j]; q >= 0 && mask[q] && r.lab[q] < 0) heap.push({d + L.walk[c] + L.walk[q] + 0.3 * rng.random(), q});
        }
    }
    return r;
}
// 小さすぎる区域を、となりの区域に入れる（島は残す）
void merge_small(std::vector<int32_t>& lab, int64_t n, const Land& L, int64_t least) {
    std::vector<Ints> cells(n);
    for (int64_t c = 0; c < (int64_t)lab.size(); c++)
        if (lab[c] >= 0) cells[lab[c]].push_back(c);
    Ints size(n);
    for (int64_t k = 0; k < n; k++) size[k] = cells[k].size();
    for (int64_t k : np_argsort(n, [&, old = size](int64_t i) { return old[i]; })) {
        if (!size[k] || size[k] >= least) continue;
        std::map<int32_t, int64_t> near;
        for (int64_t c : cells[k])
            for (int j = 0; j < 6; j++)
                if (int32_t q = L.m.nb[c * 6 + j]; q >= 0 && lab[q] >= 0 && lab[q] != k) near[lab[q]]++;
        if (near.empty()) continue;
        const int32_t j = std::max_element(near.begin(), near.end(), [](auto& a, auto& b) { return a.second < b.second; })->first;
        for (int64_t c : cells[k]) lab[c] = j;
        cells[j].insert(cells[j].end(), cells[k].begin(), cells[k].end());
        size[j] += size[k], size[k] = 0;
    }
}

// ======================================================================
// 細かい格子で境をひく
struct Spread {
    std::vector<int32_t> l;                        // 番号（-1 = 届かない）
    std::vector<float> d;                          // そこまでの手間（km 相当）
};
// 国の格子のマスを、地形にそった形の領域にする。ok: 領域を作るマス。
// マスの中で人の一番集まる所から、通りやすい順に広げる。となりの領域とは、尾根・大河・荒れ地など、行きにくい所でぶつかる
Spread realms(const Fine& w, const Land& S, const Mask& ok, const Reals& cost, uint32_t seed) {
    const Mesh& m = w.m;
    auto gu = m.zeros();
    gpu().run("k_uneven", (uint32_t)m.n, {m.g_pos, gu}, {(int32_t)seed});
    const auto u = gpu().list<float>(gu);
    std::vector<int64_t> core(S.m.n, -1);                          // マスごとに、点の一番高い所
    std::vector<float> best(S.m.n);
    for (int64_t c = 0; c < m.n; c++) {
        const int32_t p = S.par[c];
        if (w.sea[c] || w.biome[c] == ICE_CAP || !ok[p]) continue;
        const float s = std::log(w.dens[c] + 0.02f) + 1.2f * u[c];
        if (core[p] < 0 || s >= best[p]) core[p] = c, best[p] = s;
    }
    std::vector<float> d(m.n, 1e9f), gc(m.n), gz(m.n);
    std::vector<int32_t> l(m.n, -1);
    Rng rng{seed};
    for (int64_t p = 0; p < S.m.n; p++)
        if (core[p] >= 0) d[core[p]] = (float)rng.uniform(0, 40), l[core[p]] = (int32_t)p;       // 広がり始めの差
    parallel(m.n, [&](int64_t from, int64_t to) {
        for (int64_t c = from; c < to; c++) gc[c] = (float)(cost[c] * (double)std::exp(1.3f * u[c])), gz[c] = std::max(w.z[c], 0.0f);
    });
    Gpu& g = gpu();
    auto d0 = g.array(d), l0 = g.array(l), d1 = m.zeros(), l1 = m.zeros(), bc = g.array(gc), bz = g.array(gz);
    for (int i = 0; i < 100; i++) {
        g.run("k_people_spread", (uint32_t)m.n, {bc, bz, m.g_pos, m.g_nb, d0, l0, d1, l1});
        std::swap(d0, d1), std::swap(l0, l1);
    }
    return {g.list<int32_t>(l0), g.list<float>(d0)};
}
}  // namespace

// ======================================================================
People::People(const Fine& w, uint32_t seed_, const Store& geology, const Store& climate, Say say, std::function<void(int64_t)> tick)
    : w(w), L(w, FL), S(w, FS), seed(seed_ % (1u << 31)), rng{(uint64_t)seed_ * 1000 + 17}, say_(std::move(say)), tick_(std::move(tick)) {
    const auto res = resources(geology, S, seed);
    const Hazard risk = hazard(geology, S);
    given_ = {{"res", make_array(res, {S.m.n, 7})}, {"risk", make_array(risk.rate)}, {"shake", make_array(risk.kind)}};
    // 月ごとの気温（℃）と降水量（mm/日）。1月が0番
    const auto p = parents((int)climate.at("f").at(0), FS);
    const int64_t n = S.m.n, nc = p.size();
    Reals cnt(n);
    for (int32_t i : p) cnt[i]++;
    Reals T(12 * n);
    std::vector<float> P(12 * n);
    const float *t = climate.at("T_sl").as<float>(), *r = climate.at("P").as<float>();
    for (int mo = 0; mo < 12; mo++) {
        Reals a(n), b(n);
        for (int64_t i = 0; i < nc; i++) a[p[i]] += t[mo * nc + i], b[p[i]] += r[mo * nc + i];
        for (int64_t c = 0; c < n; c++) T[mo * n + c] = (double)(float)(a[c] / std::max(cnt[c], 1.0)) - 6.0 * std::max(S.elev[c], 0.0) / 1000, P[mo * n + c] = (float)(b[c] / std::max(cnt[c], 1.0));
    }
    given_["T"] = make_array(T, {12, n}), given_["P"] = make_array(P, {12, n});
    std::vector<float> a(w.m.n);
    double good = 0, dry = 0;
    for (int64_t i = 0; i < w.m.n; i++) a[i] = w.dens[i] * w.m.area[i], good += w.crop[i] > .2f ? w.m.area[i] : 0, dry += w.sea[i] ? 0 : w.m.area[i];
    pop_total = (double)np_sum(a) * R_KM * R_KM;
    char s[200];
    snprintf(s, sizeof s, "土地の評価。農耕に向く陸 %.0f%%、人口 %.0f 百万人", good / dry * 100, pop_total / 1e6);
    say_(s);
}

// ---- 1. 拡散 --------------------------------------------------------
void People::disperse() {
    const int64_t n = L.m.n;
    // 出発点: 一番大きい陸のサバンナ
    std::vector<int32_t> comp;
    Reals size(parts(L.m, L.land, comp));
    for (int64_t c = 0; c < n; c++) if (L.land[c]) size[comp[c]] += L.area[c];
    const int64_t big = std::max_element(size.begin(), size.end()) - size.begin();
    Reals s(n), some;
    for (int64_t c = 0; c < n; c++) {
        const int64_t b = L.biome[c];
        if (comp[c] == big && (b == 3 || b == 11 || b == 12) && L.land[c]) s[c] = L.bio[7][c] * (1 - L.wet[c]) * std::exp(-L.relief[c] / 400);
        if (s[c] > 0) some.push_back(s[c]);
    }
    if (some.empty()) throw std::runtime_error("人の始まりに向く、草原のある陸がありません");
    std::sort(some.begin(), some.end());
    const double at = (some.size() - 1) * 0.9, t = at - std::floor(at), lo = some[(size_t)at], hi = some[std::min((size_t)at + 1, some.size() - 1)];
    const double edge = t >= 0.5 ? hi - (hi - lo) * (1 - t) : lo + (hi - lo) * t;                 // 上位1割の境目（numpy の quantile）
    Ints top;
    for (int64_t c = 0; c < n; c++) if (s[c] >= edge) top.push_back(c);
    origin = top[rng.integers(0, top.size())];
    const Mask coast = widen(L.m, L.land, 2);                       // 岸から約120km以内の海
    Reals cost(n), cost2(n);
    for (int64_t c = 0; c < n; c++) cost[c] = L.land[c] ? L.walk[c] : L.bridge[c] > 0.4 ? 1.6 : coast[c] ? 14.0 : 90.0, cost2[c] = L.land[c] ? L.walk[c] * SAIL / 1.8 : 1.0;   // cost2: 陸では、はじめと同じ速さ
    const Way g = way(L.m, cost), g2 = way(L.m, cost2);
    const Paths p = shortest(g.g, g.w, {origin});
    auto t1 = [&](int64_t c) { return 60000 - p.d[c] / 1.8; };      // 草原で年に1.8km。山や砂漠では何分の1かになる
    Ints known;                                                     // 5000年前から、船で遠い島へ
    for (int64_t c = 0; c < n; c++) if (L.land[c] && t1(c) > 5000) known.push_back(c);
    const Paths p2 = shortest(g2.g, g2.w, known);
    pred.assign(n, 0), arrive.assign(n, -1);
    double none = 0, all = 0, late = 0;
    for (int64_t c = 0; c < n; c++) {
        const bool k = L.land[c] && t1(c) > 5000;
        pred[c] = k ? p.up[c] : p2.up[c];
        if (L.land[c] && !(L.ice[c] > 0.6)) arrive[c] = k ? t1(c) : 5000 - p2.d[c] / SAIL;
        if (arrive[c] < 100) arrive[c] = -1;
        if (L.land[c]) all += L.area[c], none += arrive[c] < 0 ? L.area[c] : 0, late += !k && arrive[c] > 0 ? L.area[c] : 0;
    }
    char x[200];
    snprintf(x, sizeof x, "人類の拡散: 無人の陸 %.0f%%、船で広がった陸 %.1f 百万km2", none / all * 100, late / 1e6);
    say_(x);
}

// ---- 2. 農耕 --------------------------------------------------------
void People::farming() {
    const int64_t n = L.m.n;
    Reals s(n), t(n, -1.0), cost(n);
    for (int64_t c = 0; c < n; c++) {
        const double wave = (L.bio[6][c] - 0.55) / 0.22, season = std::exp(-(wave * wave));      // 乾季のある土地に、種の大きい草が多い
        if (L.land[c] && arrive[c] > 9000)
            s[c] = season * clip(L.bio[4][c] / 4000, 0, 1) * L.crop[c] * (0.6 + 0.4 * clip(L.relief[c] / 150, 0, 1)) * (double)(1 + 0.5f * std::clamp(L.q[c] / 1500, 0.0f, 1.0f));
    }
    for (double& v : s) v *= std::exp(rng.normal(0, 0.35));
    farm_src_.assign(n, -1);
    const Reals& temp = L.bio[0];
    const Mask shelf = widen(L.m, L.land, 3);
    for (int64_t c = 0; c < n; c++) cost[c] = L.land[c] ? L.walk[c] * (0.8 + 2.5 * (1 - clip(L.crop[c] / 0.4, 0, 1))) : shelf[c] ? 2.0 : 12.0;
    auto shift = [&](int64_t i, int64_t j) { return 1 + std::abs(temp[i] - temp[j]) / 1.5; };   // 気候が変わると作物を作りかえる時間がかかる
    const Way g = way(L.m, cost, shift);
    double bp = 10500;
    for (int k = 0; k < 9; k++) {
        const int64_t c = std::max_element(s.begin(), s.end()) - s.begin();
        if (s[c] <= 0) break;
        centers.push_back({c, bp});
        for (int64_t i = 0; i < n; i++)
            if (arc_km(&L.m.pos[i * 3], &L.m.pos[c * 3]) < 3500) s[i] = 0;
        const Paths p = shortest(g.g, g.w, {c});
        for (int64_t i = 0; i < n; i++)
            if (const double a = bp - p.d[i] / 1.6; a > t[i]) t[i] = a, farm_src_[i] = k;       // 向いた土地で年に1.6km
        bp -= rng.uniform(300, 1000);
    }
    // 5000年前から、農耕民が作物と家畜を船で運ぶ。海の向こうの陸では、着いた岸からまた歩いて広がる。
    // その土地が農耕を始めるまで待つ分を、1つの出発点（番号 n）から引いた線の長さにして、全部の土地を一度に解く
    std::vector<int32_t> a, b;
    Reals v;
    for (int64_t i = 0; i < n; i++)
        for (int k = 0; k < 6; k++)
            if (const int64_t j = L.m.nb[i * 6 + k]; j > i) {
                const double ci = L.land[i] ? cost[i] / 1.6 : 1 / SAIL, cj = L.land[j] ? cost[j] / 1.6 : 1 / SAIL;
                a.push_back((int32_t)i), b.push_back((int32_t)j), v.push_back(gap(L.m, i, j) * R_KM * 0.5 * (ci + cj) * (L.land[i] && L.land[j] ? shift(i, j) : 1.0));
            }
    bool any = false;
    for (int64_t c = 0; c < n; c++)
        if (L.land[c] && L.crop[c] > 0.06 && arrive[c] > 0 && t[c] > 150) a.push_back((int32_t)n), b.push_back((int32_t)c), v.push_back(5000 - std::min(t[c], 5000.0) + 1e-3), any = true;
    if (any) {
        const Paths p = shortest(Graph(n + 1, a, b), v, {n});
        for (int64_t c : np_argsort(n, [&](int64_t i) { return p.d[i]; }))                       // 近い順に、どの起源の作物かを受けつぐ
            if (std::isfinite(p.d[c]) && p.up[c] != n && 5000 - p.d[c] > t[c]) t[c] = 5000 - p.d[c], farm_src_[c] = farm_src_[p.up[c]];
    }
    farm.assign(n, -1);
    double on = 0, all = 0;
    for (int64_t c = 0; c < n; c++) {
        if (L.land[c] && L.crop[c] > 0.06 && arrive[c] > 0) farm[c] = std::min(t[c], arrive[c]);     // 人より先には着かない
        if (farm[c] < 150) farm[c] = -1;
        if (farm[c] <= 0) farm_src_[c] = -1;
        if (L.land[c]) all += L.area[c], on += farm[c] > 0 ? L.area[c] : 0;
    }
    char x[200];
    snprintf(x, sizeof x, "農耕の起源 %zu か所。農耕民の土地 %.0f%%", centers.size(), on / all * 100);
    say_(x);
}

// ---- 3. 言語の区域 --------------------------------------------------
void People::languages() {
    const int64_t n = L.m.n;
    auto node = [&](int64_t p, double age) { return node_parent.push_back(p), node_age.push_back(age), (int64_t)node_age.size() - 1; };
    lang.assign(n, -1);
    Reals pop(n), order(n), late(n);
    Ints cells;
    for (int64_t c = 0; c < n; c++) {
        pop[c] = 0.35 + 1.3 * L.bio[7][c] / 1500, order[c] = -arrive[c], late[c] = -farm[c];
        if (arrive[c] > 0) cells.push_back(c);
    }
    Areas fam = partition(cells, order, pop, [&] { return rng.lognormal(std::log(1300), 0.8); }, L, rng, &pred);
    merge_small(fam.lab, fam.up.size(), L, 60);
    // 1つの語族の土地を言語に分け、系統樹に加える
    auto fill = [&](const Ints& region, int64_t root, double age, const Reals& by, double cap) {
        Areas a = partition(region, by, pop, [&] { return rng.lognormal(std::log(cap), 0.75); }, L, rng, nullptr);
        const int64_t m = a.up.size();
        merge_small(a.lab, m, L, 6);
        Reals r(m);
        int64_t k = 0;
        for (int64_t i : np_argsort(m, [&](int64_t j) { return a.start[j]; })) r[i] = (double)k++ / m;
        Ints ids;
        for (int64_t i = 0; i < m; i++) {
            const int64_t p = a.up[i] >= 0 ? ids[a.up[i]] : root;
            ids.push_back(node(p, std::min(5000 + (age - 5000) * (1 - r[i]), node_age[p])));
        }
        for (int64_t c : region) lang[c] = ids[a.lab[c]];
    };
    // 5000年前の言語の地図を作る。それより後の広がり・分岐・交替は、国の計算（folk.cpp）の中で起こる
    std::vector<Ints> land(fam.up.size());
    for (int64_t c = 0; c < n; c++) if (fam.lab[c] >= 0) land[fam.lab[c]].push_back(c);
    for (const Ints& reg : land)
        if (!reg.empty()) {
            double far = -1e300;
            for (int64_t c : reg) far = std::max(far, arrive[c]);
            const double a = std::max(std::min(rng.uniform(5500, 10500), far), 5100.0);
            fill(reg, node(-1, a), a, order, 80);
        }
    // 農耕民の語族が広がる。向いた土地ほど置きかわりやすい。残りは農耕だけを取り入れて元の言葉を保つ
    const Reals rough = noise(6);
    for (size_t k = 0; k < centers.size(); k++) {
        const auto [c, bp] = centers[k];
        const double most = 5500 * rng.uniform(0.6, 1.2);
        Mask take(n);
        for (int64_t i = 0; i < n; i++) {
            const double reach = farm_src_[i] == (int64_t)k ? bp - farm[i] : 1e9;
            take[i] = farm[i] >= 5000 && reach < most && L.crop[i] > 0.18 + 0.10 * rough[i] && reach / 9000 + 0.25 * rough[i] < 0.62;
        }
        std::vector<int32_t> comp;
        Ints size(parts(L.m, take, comp));
        for (int32_t i : comp) size[i]++;
        Ints reg;
        for (int64_t i = 0; i < n; i++)
            if (take[i] && (comp[i] == comp[c] || size[comp[i]] > 40)) reg.push_back(i);
        if (reg.size() > 30) {
            const double a = std::max(std::min(bp, 8500.0), 5100.0);
            fill(reg, node(-1, a), a, late, 95);
        }
    }
    std::vector<char> used(node_age.size());
    for (int64_t l : lang) if (l >= 0) used[l] = 1;
    say_("国ができる前の言語 " + std::to_string(std::count(used.begin(), used.end(), 1)));
}

// なめらかな乱数（平均0、標準偏差1）
Reals People::noise(int times) {
    const int64_t n = L.m.n;
    Reals x(n), y(n);
    for (double& v : x) v = rng.normal();
    for (; times; times--) {
        for (int64_t i = 0; i < n; i++) {
            double s = 0;
            for (int k = 0; k < 6; k++) s += x[L.m.nb[i * 6 + k] >= 0 ? L.m.nb[i * 6 + k] : i];
            y[i] = (x[i] + s) / 7;
        }
        x.swap(y);
    }
    const double mean = np_mean(x);
    for (int64_t i = 0; i < n; i++) y[i] = (x[i] - mean) * (x[i] - mean);
    const double sd = std::sqrt(np_mean(y));
    for (double& v : x) v = (v - mean) / sd;
    return x;
}

// ---- 4. 国 ----------------------------------------------------------
void People::inputs() {
    const int64_t n = S.m.n;
    const auto par = parents(FL, FS), sub = [&] {                   // 粗い格子の点は、細かい格子の点にそのまま残っている
        std::vector<int32_t> r = coarse_ids(FL);
        for (int f = FL / 2; f > FS; f /= 2) {
            std::vector<int32_t> s;
            for (int32_t c : coarse_ids(f)) s.push_back(r[c]);
            r.swap(s);
        }
        return r;
    }();
    Reals far(n);
    for (int64_t c = 0; c < n; c++) {
        far[c] = farm[sub[c]];
        for (int k = 0; k < 6; k++)                                 // 細かい格子の1マスだけで決めないように、まわりも見る
            if (int32_t q = L.m.nb[(int64_t)sub[c] * 6 + k]; q >= 0) far[c] = std::max(far[c], farm[q]);
    }
    // 言語の格子（約60km）を、国の格子（約120km）の「民族の割合」に直す。はじめは、言語1つが民族1つ
    Ints u;
    for (int64_t l : lang) if (l >= 0) u.push_back(l);
    std::sort(u.begin(), u.end()), u.erase(std::unique(u.begin(), u.end()), u.end());
    auto no = [&](int64_t l) { return std::lower_bound(u.begin(), u.end(), l) - u.begin(); };
    std::vector<std::map<int64_t, int64_t>> mix(n);
    for (int64_t i = 0; i < L.m.n; i++) if (lang[i] >= 0) mix[par[i]][no(lang[i])]++;
    Ints E(n * 4, -1);
    Reals X(n * 4);
    for (int64_t c = 0; c < n; c++) {
        std::vector<std::pair<int64_t, int64_t>> v(mix[c].begin(), mix[c].end());
        std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second > b.second; });
        for (size_t k = 0; k < std::min<size_t>(v.size(), 4); k++) E[c * 4 + k] = v[k].first, X[c * 4 + k] = (double)v[k].second;
        if (v.empty() && S.land[c] && lang[sub[c]] >= 0) E[c * 4] = no(lang[sub[c]]), X[c * 4] = 1;
    }
    auto put = [&](const char* k, const auto& v) { given_[k] = make_array(v); };
    put("land", S.land), put("crop", S.crop), put("biome", S.biome), put("walk", S.walk), put("relief", S.relief), put("elev", S.elev), put("wet", S.wet), put("sea_near", S.sea_near), put("q", S.q), put("dens", S.dens), put("area", S.area), put("landf", S.landf);
    given_["nb"] = make_array(S.m.nb, {n, 6}), given_["pos"] = make_array(S.m.pos, {n, 3}), given_["E"] = make_array(E, {n, 4}), given_["X"] = make_array(X, {n, 4});
    put("aet", S.bio[6]), put("heat", S.bio[0]), put("farm", far), put("par", node_parent), put("age", node_age), put("tongue", u);
    put("seed", Ints{(int64_t)seed}), put("start", Ints{5000}), put("seats", Ints{768});         // seats: 同時にある国の上限（マス2つ以上）
}
const Store& People::before_states() {
    disperse(), farming(), languages(), inputs();
    return given_;
}
void People::states() {
    inputs();
    st = nations::begin(given_);
    for (int64_t y = 0; y <= st->start; y++) {
        nations::step(*st, y);
        if (tick_ && y % 25 == 0) tick_(y);
        if (y % 500 == 0 && y) {
            int64_t count = 0;
            for (int64_t s = 0; s < st->S; s++) count += st->alive[s] && st->n[s] >= 5;
            char x[200];
            snprintf(x, sizeof x, "  %lld年前: 国 %lld、最大 %lldマス、人口 %.0f 百万人", (long long)(st->start - y), (long long)count, (long long)*std::max_element(st->n, st->n + st->S), std::accumulate(st->eco_N, st->eco_N + st->K, 0.0) / 1e6);
            say_(x);
        }
    }
    nations::close(*st, st->start);
}

// ---- 5. 国境 --------------------------------------------------------
// 細かい格子に、国・民族・言語の境を引く。同じマスの形を、国の歴史の表示にも使う
void People::borders() {
    const State& t = *st;
    const Mesh& m = w.m;
    const int64_t n = S.m.n, N = m.n;
    Reals cost(N);
    for (int64_t i = 0; i < N; i++) cost[i] = w.sea[i] ? 6.0 : WALK[w.biome[i]] + 2.5 * w.wet[i] + (w.q[i] > 1500 ? 10.0 : w.q[i] > 400 ? 3.0 : 0) + 5.0 * (w.lake[i] > 0);
    Mask live(n), ruled(n);                                         // ruled: 一度でも、国か都市国家のあった土地
    for (int64_t k = 0; k < t.K; k++) live[t.cell[k]] = 1;
    auto& [log_cell, log_own, log_mon] = t.log.data;
    for (size_t i = 0; i < log_cell.size(); i++) if (log_own[i] >= 0) ruled[log_cell[i]] = 1;
    Spread a = realms(w, S, live, cost, seed);
    cell.assign(N, -1);
    for (int64_t i = 0; i < N; i++) if (a.d[i] < 700 && !w.sea[i] && w.biome[i] != ICE_CAP) cell[i] = a.l[i];
    // 国のない土地（荒れ地や高い山）も、国のある土地のすぐとなりなら、その国の領土として塗る
    a = realms(w, S, ruled, cost, seed);
    std::map<std::pair<int64_t, int64_t>, int64_t> near;
    Ints size(n);
    for (int64_t i = 0; i < N; i++) {
        if (cell[i] < 0) continue;
        size[cell[i]]++;
        if (a.d[i] < 420 && !ruled[cell[i]]) near[{cell[i], a.l[i]}]++;
    }
    host.assign(n, -1);
    for (int64_t c = 0; c < n; c++) if (ruled[c]) host[c] = c;
    Ints most(n, -1);
    for (auto& [k, v] : near)
        if (v >= most[k.first]) most[k.first] = v, host[k.first] = v > 0.35 * size[k.first] ? k.second : -1;
    for (int64_t k = 0; k < t.K; k++) {                             // 国の計算と同じ決め方にそろえる（armies.cpp の land）
        if (ruled[t.cell[k]]) continue;
        const int64_t h = t.host[k] >= 0 ? t.cell[t.host[k]] : -1;
        host[t.cell[k]] = h >= 0 && ruled[h] ? h : -1;
    }
    // 国の番号をつけ直す（マス2つ以上を国とする）
    for (int64_t s = 0; s < t.S; s++) if (t.alive[s] && t.n[s] >= 2 && t.pop_[s] > 60000) seats.push_back(s);
    std::stable_sort(seats.begin(), seats.end(), [&](int64_t x, int64_t y) { return t.pop_[x] > t.pop_[y]; });
    Ints no(t.S, -1), lab(n, -1), tongue(n, -1);
    for (size_t i = 0; i < seats.size(); i++) keep.push_back(t.uid[seats[i]]), no[seats[i]] = i;
    Reals people(n), crowd(n);
    for (int64_t k = 0; k < t.K; k++) {
        if (t.own[k] >= 0 && t.own[k] < t.S) lab[t.cell[k]] = no[t.own[k]];
        tongue[t.cell[k]] = t.folk_tongue[t.folk_dom[k]], people[t.cell[k]] = t.eco_N[k];
    }
    country.assign(N, -1), lang_fine.assign(N, -1);
    auto& dens = const_cast<Fine&>(w).dens;                          // 人口を、国の計算の結果に合わせる
    for (int64_t i = 0; i < N; i++) {
        const int64_t c = cell[i], h = c >= 0 ? host[c] : -1;
        if (h >= 0) country[i] = (int32_t)lab[h];
        if (c >= 0) lang_fine[i] = (int32_t)tongue[c];
        dens[i] = w.sea[i] ? 0 : dens[i] + 0.01f;
        if (c >= 0) crowd[c] += dens[i] * (m.area[i] * KM2);
    }
    for (int64_t i = 0; i < N; i++) dens[i] = cell[i] >= 0 ? (float)(dens[i] * (people[cell[i]] / std::max(crowd[cell[i]], 1.0))) : 0;
    pop_total = np_sum(t.eco_N, t.K);
}

// ---- 6. 町を置く場所 --------------------------------------------------
// 国の計算のマスごとに、川・港・湖に近く、平らで人の多い点を1つ選ぶ
void People::sites() {
    const Mesh& m = w.m;
    const int64_t N = m.n;
    auto land = [&](int64_t i) { return !w.sea[i] && w.biome[i] != ICE_CAP && w.lake[i] <= 0; };
    coast_.assign(N, 0), shore_.assign(N, 0);
    Reals s(N);
    parallel(N, [&](int64_t from, int64_t to) {
        for (int64_t i = from; i < to; i++) {
            if (!land(i)) continue;
            float rough = 0;
            for (int k = 0; k < 6; k++) {
                const int32_t j = m.nb[i * 6 + k];
                if (j >= 0) coast_[i] |= w.sea[j], shore_[i] |= w.lake[j] > 0;
                rough += std::abs(w.z[std::max(j, 0)] - w.z[i]);
            }
            const float river = std::clamp(std::log10(std::max(w.q[i], 1.0f) / 50), 0.0f, 3.0f);
            s[i] = 0.55f * river + 0.7 * coast_[i] + 0.9 * (coast_[i] && w.q[i] > 200) + 0.35 * shore_[i] - 0.8 * w.wet[i] - rough / 6 / 250 - std::max(w.z[i], 0.0f) / 2500 + 0.3f * std::log(w.dens[i] + 0.05f);
        }
    });
    Ints best(S.m.n, -1);
    for (int64_t i = 0; i < N; i++)
        if (const int64_t c = cell[i]; c >= 0 && land(i) && (best[c] < 0 || s[i] >= s[best[c]])) best[c] = i;
    site.clear();
    for (int64_t k = 0; k < st->K; k++) site.push_back(best[st->cell[k]]);
}
