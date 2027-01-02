// 人口・作柄・疫病・税と国庫・技術・資源・都市。
//
// 単位: 1石 = 1人が1年に食べる穀物。生産 y = 2.1-0.8x 石/人（x = 人口/収容力）。だから人口が増えるほど、1人あたりの余りと税が減る
// （Turchin & Nefedov の構造人口動態の簡単な形）。係数の多くは、次の値に合うように手で決めた。
//   歳入/生産 : 明の最大8.6%、清2.1%（Broadberry, Guan & Li 2021）   軍費/歳入 : カスティーリャ 39〜72%（Drelichman & Voth）
//   世界人口  : HYDE 3.2（Klein Goldewijk et al. 2017）           増加率 0.015/年（Turchin–Korotayev モデル）
//
// 式の中の f の付く数は、32ビットの小数で計算する所。足す順や丸める所を変えると、同じ種でも別の歴史になる。
#include "life.h"
#include "num.h"

namespace {
constexpr int TECHS = 12, GOODS = 7;
enum Tech { COIN = 6, COMPASS = 9 };                                        // 貨幣、羅針盤
enum Place { COPPER, IRON, HORSE, GOLD, PORT, PEOPLE };                     // 技術が生まれやすい場所
struct TechRow {
    int64_t age;                                                            // 地球での年代（年前）
    double speed;                                                           // 広がる速さ
    std::vector<int> need;                                                  // 前提の技術
    Place place;
};
// 青銅器、文字、犂と灌漑、戦車、鉄器、騎馬、貨幣、集約農法、紙と印刷、羅針盤、火薬、品種改良。収容力の倍率は eco_gain にある
const TechRow TECH[TECHS] = {{5000, 0.040, {}, COPPER}, {5000, 0.022, {}, PEOPLE}, {4700, 0.050, {}, PEOPLE}, {3900, 0.080, {0}, HORSE}, {3200, 0.018, {0}, IRON}, {2900, 0.080, {3}, HORSE},
                             {2600, 0.050, {1}, GOLD}, {2200, 0.018, {4}, PEOPLE}, {1400, 0.040, {1}, PEOPLE}, {900, 0.080, {4}, PORT}, {850, 0.090, {4}, PEOPLE}, {900, 0.022, {7}, PEOPLE}};
constexpr double MIL[TECHS] = {0.10, 0, 0, 0.15, 0.20, 0.25, 0, 0, 0, 0, 0.25, 0};

using Reals = std::vector<double>;

int64_t pick(Rng& g, Reals p) {                                             // 重み p で1つ選ぶ
    double t = np_sum(p);
    for (double& x : p) x /= t;
    return g.choice(p);
}

// 発明の起きやすさ。place: 場所の条件も見る
Reals chance(const State& w, int k, bool place) {
    Reals p(w.K);
    for (int64_t c = 0; c < w.K; c++) {
        const float* r = w.eco_res + c * GOODS;
        const bool* t = w.eco_T + c * TECHS;
        double v = w.eco_N[c] * w.ok[c];
        if (!place) v *= !t[k];
        for (int q : TECH[k].need) v *= t[q];
        if (place) switch (TECH[k].place) {
            case COPPER: v *= 0.05f + r[0]; break;
            case IRON: v *= 0.1f + r[2]; break;
            case HORSE: v *= 0.02f + r[5]; break;
            case GOLD: v *= 0.1f + r[3]; break;
            case PORT: v *= w.port_[c]; break;
            case PEOPLE: break;
            }
        p[c] = v;
    }
    return p;
}

void learn(State& w, int k, int64_t y) {
    Rng& g = w.eco_rng;
    const int64_t K = w.K, N = w.N;
    auto T = [&](int64_t c) -> bool& { return w.eco_T[c * TECHS + k]; };
    const TechRow& t = TECH[k];
    if (w.eco_found[k * 2] < 0) {
        bool ready = y >= w.eco_when[k];
        for (int q : t.need) ready = ready && w.eco_found[q * 2] >= 0;
        if (!ready) return;
        Reals p = chance(w, k, true);
        if (!(np_sum(p) > 0)) return;
        int64_t c = pick(g, std::move(p));
        T(c) = true;
        for (int i = 0; i < 6; i++)
            if (w.nb[c * 6 + i] >= 0) T(w.nb[c * 6 + i]) = true;
        w.eco_found[k * 2] = y, w.eco_found[k * 2 + 1] = c;
        int mon = (int)g.integers(12);
        nations::event(w, y, "技術", {.cell = c, .val = (double)k, .size = 300, .mon = mon});
        return;
    }
    bool all = true, any = false;
    for (int64_t c = 0; c < K; c++) all = all && T(c);
    if (g.random() < 5.0 / (t.age >= 4700 ? 500 : 1200) && !all) {          // 別の土地でも、独立に生まれる
        Reals p = chance(w, k, false);
        if (np_sum(p) > 0) T(pick(g, std::move(p))) = true;
    }
    Ints m(K);
    for (int64_t c = 0; c < K; c++)
        for (int i = 0; i < 6; i++) {
            int64_t j = w.nb[c * 6 + i];
            m[c] += j >= 0 && T(j);
        }
    double q = t.place == HORSE ? 1.5 : 1.0;
    for (int64_t c = 0; c < K; c++) {
        double p = 1 - std::pow(1 - t.speed * (w.steppe[c] ? q : 1.0), (double)(5 * m[c])), u = g.random();
        if (u < p && m[c] > 0) T(c) = true;
        any |= T(c);
    }
    if (!N || !any) return;
    Ints ship(N / 40 + 1), by;                                              // 海ごしに
    for (auto& x : ship) x = g.integers(0, N);
    for (int64_t x : ship)
        if (w.SD[x] < 200 + 0.12 * y) by.push_back(x);
    auto cross = [&](const int32_t* from, const int32_t* to) {              // 先に全部を読んでから書く。同じ行き先が2つあれば、後のものが残る
        std::vector<uint8_t> v;
        for (int64_t x : by) v.push_back(T(to[x]) | T(from[x]));
        for (size_t i = 0; i < by.size(); i++) T(to[by[i]]) = v[i];
    };
    cross(w.SI, w.SJ), cross(w.SJ, w.SI);
}

// 国ごとの足し算: bincount(os, v(マス, 国), S)
template <class F> Reals per_state(const State& w, F v) {
    Reals r(w.S);
    for (size_t i = 0; i < w.cs.size(); i++) r[w.os[i]] += v(w.cs[i], w.os[i]);
    return r;
}

// 都市。まわりの人口と、都に集まる税で大きさが決まる
void towns(State& w, int64_t y, const Reals& rev, const std::vector<uint8_t>& farm) {
    const int64_t K = w.K;
    Reals t(K), tax(K);
    for (int64_t c = 0; c < K; c++) {
        double round[6], top = 0;
        for (int i = 0; i < 6; i++) {
            int64_t j = w.nb[c * 6 + i], q = std::max<int64_t>(j, 0);
            round[i] = w.eco_N[q] * (j >= 0 && w.own[q] == w.own[c]);
            double v = w.eco_N[q] * (j >= 0);
            top = i ? std::max(top, v) : v;
        }
        double hin = w.eco_N[c] + np_sum(round, 6);
        t[c] = 0.045 * hin * (w.eco_N[c] >= top ? 1.0 : 0.15) * std::exp(0.25 * w.coast[c] + 0.15 * w.river[c] + 0.3 * w.bigriver[c]) * (0.5 + 0.5 * y / w.start) * farm[c];      // まわりの人を、いくつもの町で数えない
    }
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s]) t[w.cap[s]] += 0.28 * rev[s] * (w.form[s] == EMPIRE ? 1.3 : 1.0), tax[w.cap[s]] += rev[s];
    for (int64_t c = 0; c < K; c++) {
        double v = std::min(t[c], 0.5 * w.eco_N[c] + 0.35 * tax[c]), &town = w.eco_town[c];
        town += (v - town) * (v > town ? 0.10 : 0.12);
    }
}

// 混んだ所から、空いた隣へ人が移る
void spill(State& w) {
    Ints from, to;
    Reals f;
    for (int64_t i = 0; i < w.K; i++) {
        int64_t j = w.nb[i * 6 + w.eco_rng.integers(0, 6)];
        if (j < 0 || !w.ok[i]) continue;
        double v = 0.02 * std::max(w.eco_x[i] - w.eco_x[j], 0.0) * std::min(w.eco_N[i], w.eco_capa[j]) * w.ok[j];
        if (v > 0) from.push_back(i), to.push_back(j), f.push_back(v);
    }
    for (size_t i = 0; i < f.size(); i++) w.eco_N[from[i]] -= f[i];
    for (size_t i = 0; i < f.size(); i++) w.eco_N[to[i]] += f[i];
    for (size_t i = 0; i < f.size(); i++) f[i] /= std::max(w.eco_N[to[i]], 1.0);
    folk::blend(w, to, from, f);
}

// 作柄。波の形の天候と、ときどき来る寒さ
void weather(State& w, int64_t y) {
    Rng& g = w.eco_rng;
    volatile double one = -1.0, two = -2.0;                                 // exp を、ビルドのときでなく動くときに計算させる（ビルドのときの値は、最後の桁が違うことがある）
    double keep = std::exp(one / 60), fresh = std::sqrt(1 - std::exp(two / 60));
    for (int k = 0; k < 24; k++) w.eco_long[k] = w.eco_long[k] * keep + g.normal() * fresh;
    if (g.random() < 1.0 / 160) {
        w.eco_cold = g.uniform(0.08, 0.2);
        int mon = (int)g.integers(12);
        nations::event(w, y, "冷害", {.val = w.eco_cold, .size = 60, .mon = mon});
    }
    w.eco_cold *= 0.6;
    float now[24], slow[24];
    for (float& x : now) x = (float)g.normal();
    for (int k = 0; k < 24; k++) slow[k] = (float)w.eco_long[k];
    Reals a = waves(w.eco_B, w.K, now), b = waves(w.eco_B, w.K, slow);
    for (int64_t c = 0; c < w.K; c++) {
        double h = 1 + 0.13f * w.eco_vary[c] * a[c] + 0.05 * b[c] - w.eco_cold * (0.4 + std::abs(w.pos[c * 3 + 2]));
        w.eco_harvest[c] = std::max(h, 0.0);                                // 寒さと不作が重なっても、収穫は0より下がらない
    }
}
}  // namespace

void economy::skills(State& w, int64_t y) {
    for (int64_t c = 0; c < w.K; c++) {
        double m[TECHS], up = 1;
        for (int k = 0; k < TECHS; k++) m[k] = w.eco_T[c * TECHS + k] * MIL[k], up *= w.eco_T[c * TECHS + k] ? w.eco_gain[k] : 1.0;
        w.eco_mil[c] = (float)np_sum(m, TECHS);
        w.eco_mult[c] = 0.125 * up;                                        // 全部そろうと約1.18
        w.eco_capa[c] = w.ok[c] ? w.cap0[c] * w.eco_mult[c] : w.cap0[c] * (0.25 + 0.35 * y / w.start);      // 農耕に向かない土地も、牧畜などで少しずつ増える
    }
}

// 技術の発明と広まり。5年ごと
void economy::tech(State& w, int64_t y) {
    for (int k = 0; k < TECHS; k++) learn(w, k, y);
    skills(w, y);
}

// 疫病。交易のある都市から始まり、密度の高い所を伝う
void economy::epidemic(State& w, int64_t y) {
    Rng& g = w.eco_rng;
    const int64_t K = w.K, L = w.N;
    double* N = w.eco_N;
    float* sus = w.eco_sus;
    for (int64_t c = 0; c < K; c++) sus[c] += (1 - sus[c]) / 60;            // 免疫のない世代が育つ
    if (!w.eco_plague) {
        bool big = y > 2000 && g.random() < 1.0 / 400;
        if (!big && !(g.random() < 1.0 / 40)) return;
        Reals p(K);
        for (int64_t c = 0; c < K; c++) p[c] = w.eco_town[c] * w.port_[c] + 1e-6;
        int64_t c = pick(g, std::move(p));
        double m0 = (big ? 0.30 : 0.10) * std::exp(g.normal(0, 0.25));
        w.eco_plague = Plague{big, m0, y, c, 0.0, np_sum(N, K), big ? 99 : 3};
        std::fill_n(w.eco_sick, K, false);
        w.eco_sick[c] = true;
        for (int64_t i = 0; i < K; i++) sus[i] = std::min(sus[i], 1.0f);
    }
    Plague& p = *w.eco_plague;
    Reals dens(K);
    for (int64_t c = 0; c < K; c++) dens[c] = N[c] / w.area[c];
    std::vector<uint8_t> fresh(K), hit;
    for (int turn = 0; turn < 5; turn++) {
        bool some = false;
        for (int64_t c = 0; c < K; c++) {
            bool near = false;
            for (int i = 0; i < 6; i++) near = near || w.nb[c * 6 + i] >= 0 && w.eco_sick[w.nb[c * 6 + i]];
            double u = g.random();
            fresh[c] = near && !w.eco_sick[c] && u < 0.5f * sus[c] * std::min(1.0, dens[c] / 2.0);
        }
        if (L) {                                                            // 船で
            Ints q(L / 60 + 1);
            for (auto& x : q) x = g.integers(0, L);
            hit.clear();
            for (int64_t x : q) {
                int64_t a = w.SI[x], b = w.SJ[x];
                double u = g.random();
                hit.push_back(fresh[b] | (w.eco_sick[a] && u < 0.3f * sus[b] * std::min(1.0, dens[b] / 2.0)));
            }
            for (size_t i = 0; i < q.size(); i++) fresh[w.SJ[q[i]]] = hit[i];
        }
        for (int64_t c = 0; c < K; c++) some = some || fresh[c] || w.eco_sick[c];
        if (!some) break;
        Reals dead;
        std::vector<uint8_t> shaken(w.S);
        for (int64_t c = 0; c < K; c++) {
            if (!fresh[c]) continue;
            double r = p.m0 * sus[c] * (0.5 + 0.5 * std::min(1.0, dens[c] / 5));
            dead.push_back(N[c] * r);
            N[c] *= 1 - r;
            w.eco_town[c] *= 1 - 1.3 * std::min(r, .6);
            if (w.is_state(w.own[c])) shaken[w.own[c]] = true;
            w.eco_sick[c] = true, sus[c] = 0.15f;
        }
        p.dead += np_sum(dead);
        for (int64_t s = 0; s < w.S; s++)
            if (shaken[s]) w.unrest[s] += 0.05;
        for (int64_t c = 0; c < K; c++) w.eco_fresh[c] = fresh[c];
    }
    p.left--;
    if (p.left > 0 && std::any_of(w.eco_fresh, w.eco_fresh + K, [](bool x) { return x; })) return;
    Plague was = p;
    double r = was.dead / was.all;
    if (r > 0.004) {
        int mon = (int)g.integers(12);
        nations::event(w, y, "疫病", {.cell = was.c, .val = was.dead, .size = (int64_t)(20 + 2000 * r), .mon = mon});
    }
    w.eco_plague.reset();
    std::fill_n(w.eco_sick, K, false);
}

// 武器の材料と馬: 自分の土地にあるか、交易や同盟の相手から来るか
void economy::supply(State& w, int64_t y) {
    if (y % 5) return;
    const int64_t S = w.S;
    std::vector<std::pair<int64_t, int64_t>> trade;
    for (size_t i = 0; i < w.wars_pa.size(); i++) {
        int64_t a = w.wars_pa[i], b = w.wars_pb[i], k = a * S + b;
        if (w.wars_trd[k] > 0.3f || w.wars_ally[k]) trade.push_back({a, b});
    }
    auto own = [&](int k) { return per_state(w, [&](int64_t c, int64_t) { return (double)w.eco_res[c * GOODS + k]; }); };
    Reals a = own(0), tin = own(1);
    for (int64_t s = 0; s < S; s++) a[s] = a[s] > 0 && tin[s] > 0;          // 青銅には、銅と錫が要る
    const Reals have[3] = {a, own(2), own(5)};
    for (int n = 0; n < 3; n++) {
        const Reals& v = have[n];
        std::vector<uint8_t> far(S);
        for (auto [i, j] : trade) {
            if (v[j] > 0) far[i] = true;
            if (v[i] > 0) far[j] = true;
        }
        for (int64_t s = 0; s < S; s++) w.eco_has[s * 3 + n] = v[s] > 0 ? 1.0 : far[s] ? 0.8 : 0.45;
    }
}

// 国ができた時の、国庫など
void economy::start(State& w, int64_t s, int64_t parent, const Ints& c) {
    Reals v;
    for (int64_t i : c) v.push_back(w.eco_N[i]);
    double n = np_sum(v);
    if (parent >= 0) {
        double k = std::min(n / std::max(w.pop_[parent], 1.0), 1.0);
        w.eco_gold[s] = w.eco_gold[parent] * k * 0.6;
        w.eco_gold[parent] *= 1 - k;
        w.eco_tau[s] = 0.25, w.eco_coin[s] = w.eco_coin[parent], w.eco_elite[s] = w.eco_elite[parent] * 0.85, w.eco_rev[s] = w.eco_rev[parent] * k;
        w.eco_elite[parent] *= 0.85;
    } else
        w.eco_gold[s] = 0.03 * n, w.eco_tau[s] = 0.25, w.eco_coin[s] = 0.95, w.eco_elite[s] = 0.8, w.eco_rev[s] = 0.04 * n;
    w.eco_paid[s] = 1, w.eco_fd[s] = 0, w.eco_out[s] = 0, w.eco_broke[s] = 0;
}

// 国ごとの軍事技術。材料がない国は、その技術を使いきれない
std::vector<double> economy::arms(const State& w) {
    Reals r(w.S);
    for (int64_t s = 0; s < w.S; s++) {
        const bool* T = w.eco_T + std::max<int64_t>(w.cap[s], 0) * TECHS;
        const double* h = w.eco_has + s * 3;
        auto t = [&](int k) { return T[k] * MIL[k]; };
        r[s] = t(0) * h[0] + t(3) * h[2] + t(4) * h[1] + t(5) * h[2] + t(10) * h[1];
    }
    return r;
}

void economy::year(State& w, int64_t y) {
    const int64_t K = w.K, S = w.S;
    if (y % 5 == 0 && y) tech(w, y);
    weather(w, y);

    // 人口
    double *N = w.eco_N, *h = w.eco_harvest, *x = w.eco_x;
    std::vector<uint8_t> farm(K);
    Reals store(K), die(K);
    for (size_t i = 0; i < w.cs.size(); i++) {
        int64_t s = w.os[i];
        store[w.cs[i]] = 0.08 * std::min(w.eco_gold[s] / std::max(w.eco_rev[s], 1.0), 1.0);
    }
    for (int64_t c = 0; c < K; c++) {
        farm[c] = w.ok[c] && w.farm[c] >= w.start - y;
        double cap = farm[c] || !w.ok[c] ? w.eco_capa[c] * (1 - 0.5f * w.eco_dmg[c]) : 0.05f * w.area[c];
        x[c] = N[c] / std::max(cap, 1.0);
        double lack = std::max(x[c] - h[c] - 0.05 - store[c] - 0.05 * w.port_[c], 0.0) * farm[c];
        die[c] = std::min(0.4 * lack, 0.3);
        w.eco_ratio[c] = std::min((h[c] + 0.05 + store[c] + 0.05 * w.port_[c]) / std::max(x[c], 0.3), 2.0) * (farm[c] ? 1.0 : 0.6);      // 1年の食べ物が、住む人の何年ぶんか
        N[c] *= (1 + (x[c] < 1 ? 0.013 * (1 - x[c]) : 0.03 * (1 - x[c]))) * (1 - die[c]);
        w.eco_dmg[c] *= 0.95f;
    }
    for (size_t i = 0; i < w.cs.size(); i++) {                              // 内乱のあいだは、人が減り、土地が荒れる
        int64_t c = w.cs[i];
        if (w.civ[w.os[i]] <= 0) continue;
        N[c] *= 0.985;
        w.eco_dmg[c] = std::min(w.eco_dmg[c] + 0.05f, 0.8f);
    }
    epidemic(w, y);

    // 国ごと: 飢饉
    Ints A;
    for (int64_t s = 0; s < S; s++)
        if (w.alive[s]) A.push_back(s);
    Reals pop = per_state(w, [&](int64_t c, int64_t) { return N[c]; }), dead = per_state(w, [&](int64_t c, int64_t) { return N[c] * die[c]; });
    for (int64_t s = 0; s < S; s++) w.pop_[s] = pop[s] = std::max(pop[s], 1.0), dead[s] /= pop[s];
    for (int64_t s : A) {
        if (!(dead[s] > 0.035) || w.n[s] < 8) continue;
        int mon = season::hungry(w, w.cap[s]);
        w.later(s, ACT_famine, {(double)s, dead[s]}, mon);
    }

    // 税
    const size_t n = w.cs.size();
    w.eco_eff.resize(n);
    Reals per(n), land(S), trade(S), mine(S), rev(S), load(S), count(S), money(S), xs(S);
    for (size_t i = 0; i < n; i++) {
        int64_t c = w.cs[i], s = w.os[i];
        per[i] = std::max(2.1 - 0.8 * clip(x[c], 0, 1.4), 0.9);
        double surplus = std::max(per[i] - 1, 0.05), D = 800 + 500 * w.wri[s] + 700 * w.bur[s];
        double near = w.port_[c] && w.port_[w.cap[s] < 0 ? K - 1 : w.cap[s]] ? 0.45 : 1.0;
        double eff = w.eco_eff[i] = std::exp(-w.way[c] * near / D) * (1 - 0.3 * w.alien[i]) * (w.occ[c] < 0);
        land[s] += eff * N[c] * surplus * h[c] * (1 - 0.6f * w.eco_dmg[c]);
        const float* r = w.eco_res + c * GOODS;
        float goods = r[0] * 0.4f + r[1] * 2.0f + r[4] * 0.8f + r[6] * 1.5f;
        double tr = (w.eco_T[c * TECHS + COMPASS] ? 1.6 : 1.0) * (w.eco_T[c * TECHS + COIN] ? 1.4 : 1.0) * (0.6 + 0.8 * y / w.start);
        trade[s] += (0.020 * w.eco_town[c] * (1 + 1.0 * w.port_[c]) * (1 + 0.25 * w.roads_hub[c]) + 1500 * goods) * tr;
        mine[s] += 9000.0f * r[3] * (float)(0.4 + 0.6 * y / w.start);
        load[s] += N[c] * (w.alien[i] ? 0.4 : 1.0);                         // 異民族の土地は、兵も役人も少なくすませる
        money[s] += per[i], count[s]++;
        xs[s] += x[c] * N[c];
    }
    for (int64_t s = 0; s < S; s++) {
        float adm = w.rulers_eff[s * 6];
        land[s] = land[s] * w.eco_tau[s] * (1 + 0.12f * adm) * (0.75 + 0.25 * w.bur[s]) * (1 - 0.2 * clip(w.eco_elite[s] - 1, 0, 2)) * (w.civ[s] > 0 ? 0.6 : 1.0) * F_TAX[w.form[s]] * (w.con[s] ? 1.1 : 1.0) *
                  (0.65 + 0.35 * w.unions_force[s]);
        trade[s] = trade[s] * (0.5 + 0.5 * w.eco_coin[s]) * (1 + 0.5 * is_in(w.form[s], {REPUBLIC, USA})) * (1 + 0.5 * w.wars_tradesum[s]);
        rev[s] = land[s] + trade[s] + mine[s];
        if (w.alive[s]) w.eco_rev[s] = rev[s];
        w.eco_land[s] = land[s], w.eco_trade[s] = trade[s], w.eco_mine[s] = mine[s];
    }
    supply(w, y);

    // 支出
    Reals out(S), owe(S);
    for (int64_t s = 0; s < S; s++) {
        float adm = w.rulers_eff[s * 6], lux = w.rulers_eff[s * 6 + 5];
        double army = w.eco_army[s] = 5.0 * w.wars_men[s] * (w.atwar[s] ? 1.2 : 1.0);
        double all = w.eco_load[s] = std::max(load[s], 1.0);
        double rule = (0.007 * all + 0.12 * rev[s]) * std::max(1 + 0.22 * std::log2(std::max<int64_t>(w.n[s], 1) / 8.0), 0.6) * (1 - 0.1f * std::clamp(adm, -2.0f, 2.0f));
        double court = (0.005 * all + 0.15 * rev[s]) * (1 + 0.35f * std::clamp(lux, -2.0f, 2.0f));
        out[s] = army + rule + court;
        if (w.alive[s]) w.eco_out[s] = out[s];
        double gold = w.eco_gold[s] + (w.alive[s] ? rev[s] - out[s] + w.wars_flow[s] : 0);
        w.eco_pay[s] += w.wars_flow[s];
        w.wars_flow[s] = 0;
        double lack = std::max(-gold, 0.0);
        double mint = 0.12 * pop[s] * (money[s] / std::max(count[s], 1.0));      // 足りない年: 貨幣の質を落とす
        bool coin = w.eco_T[std::max<int64_t>(w.cap[s], 0) * TECHS + COIN] && w.alive[s];
        double d = coin && lack > 0 ? std::min(0.06 * w.eco_coin[s], lack / std::max(mint, 1.0)) : 0;
        w.eco_coin[s] -= d;
        if (lack > 0) gold = std::min(-lack + d * mint, 0.0);
        owe[s] = lack = std::max(-gold, 0.0);
        w.eco_paid[s] = (w.alive[s] ? clip(1 - lack / std::max(army, 1.0), 0.2, 1) : 1.0) * (w.eco_coin[s] < 0.4 ? 0.9 : 1);
        w.eco_gold[s] = std::max(gold, 0.0);
        w.eco_fd[s] += (clip(1 - w.eco_paid[s], 0, 1) * 1.6 - w.eco_fd[s]) / 6;
        w.eco_fd[s] = clip(w.eco_fd[s], 0, 1);
        w.eco_broke[s] = lack > 0.25 * rev[s] ? w.eco_broke[s] + 1 : 0;
    }
    for (int64_t s : A)
        if (w.eco_broke[s] == 4 && w.n[s] >= 5) {
            w.later(s, ACT_bankrupt, {(double)s});
            w.leg[s] = std::max(w.leg[s] - 0.05, 0.05);
        }
    for (int64_t s = 0; s < S; s++) {
        double &gold = w.eco_gold[s], &coin = w.eco_coin[s], &tau = w.eco_tau[s], &elite = w.eco_elite[s];
        tau = clip(tau + (rev[s] < out[s] ? 0.006 : gold > 1.5 * rev[s] ? -0.006 : 0), 0.15, 0.42);
        bool rich = gold > 3 * rev[s];                                      // 余りは、造営と制度の整備に使う
        w.leg[s] += rich && w.alive[s] ? 0.01 : 0;
        if (rich) gold = 3 * rev[s];
        if (w.alive[s] && coin < 0.6 && gold > rev[s]) coin = std::min(coin + 0.05, 0.95);
        // 貴族の過剰と不穏
        double crowd = xs[s] / pop[s];
        double e = (elite * (1 + 0.016 * (crowd - 0.6)) - 0.002 * (elite - 0.7)) * (w.civ[s] > 0 ? 0.95 : 1.0) * np_pow((double)std::max<int64_t>(w.last_n[s], 1) / std::max<int64_t>(w.n[s], 1), 0.3);
        elite = clip(e, 0.5, 3);
        double goal = 0.35 * clip((crowd - 0.8) / 0.2, 0, 1.5) + 0.35 * clip(elite - 1, 0, 2) + 0.5 * w.eco_fd[s] + 0.15 * (tau / 0.25 - 1) + 0.15 * (0.95 - coin) - 0.3 * (w.leg[s] - 0.5) + 0.15 * w.faith_rift[s] + 4 * dead[s];
        w.unrest[s] += (clip(goal, 0, 2) - w.unrest[s]) / 5;
    }

    if (y % 5 == 0) towns(w, y, rev, farm);
    if (y % 5 == 2) spill(w);
    if (y % 10) return;
    Reals ruled(K), held;                                                   // 10年ごとの、世界人口、最大都市、国の数など
    int64_t realms = 0;
    for (int64_t c = 0; c < K; c++) {
        ruled[c] = N[c] * (w.own[c] < S) * (w.own[c] >= 0);
        if (w.own[c] >= 0) held.push_back(N[c]);
    }
    for (int64_t s = 0; s < S; s++) realms += w.alive[s] && w.n[s] >= 5;
    w.eco_world.add({y, np_sum(N, K), *std::max_element(w.eco_town, w.eco_town + K), realms, (int64_t)w.wars_id.size(), np_sum(ruled) / std::max(np_sum(held), 1.0)});
}
