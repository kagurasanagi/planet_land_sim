// 国どうしの関係・外交の方針・戦争・講和・同盟・朝貢。
//
// 合わせた数字: 列強が戦争をしている年の割合 約48%、長さの平均 約3.4年（Woods & Baltzly 1915）、始めた側の勝ち 約55%（Lindley & Schildkraut）、
// 同盟が守られる割合 約75%（Leeds 2003）、1年に切れる割合 約7%（Jackson & Nei）。重みの多くは、ここで決めた値。
// 宣戦には大義がいる。国境・征服・資源・朝貢の戦争は、先に何年かかけて口実を整える（正当化）。しくみは歴史戦略ゲーム（Hearts of Iron IV の正当化、
// Europa Universalis IV の請求権、Victoria 3 の開戦前の譲歩）を参考にした。年数や率は、ここで決めた値。
// 戦争で取ったマスは「占領」で、持ち主が変わるのは講和の時。だから国境は毎年ちらつかず、何年に誰がどこを得たかが残る。
// 時刻はすべて年の小数（1か月 = 1/12）。小さな戦争は3か月ぶんをまとめて引いて月を割りあて、口実づくりは毎月進める。1年ぶんの率は、1年ずつ計算していたときと同じ。
//
// この部品は前半（仲と恨み、方針、婚姻、主従、同盟、宣戦と口実づくり）。戦いと占領、講和と割譲は wars_battle.cpp。
// 仲や恨みの表（wars_fr など）は32ビットの小数。0.2f のような32ビットの数との計算は32ビットで、64ビットの値（国力、正統性など）がまざった所からは64ビットで計算する。
#include "wars.h"

#include <array>
#include <format>
#include <set>

#include "pyset.h"

namespace {
constexpr int LAPSE = 0, BREAK = 1, ABSORB = 2, LOOSE = 3;          // 主従の終わり方: 離れる、戦って離れる、主君の国に入る、同君連合が解ける
constexpr int CLAIM = 25;                                           // 整えた口実が通用する年数

template <class T> T sig(T x) { return 1 / (1 + std::exp(-std::min(std::max(x, (T)-30), (T)30))); }
bool just(const std::string& cb) { return cb == "奪回" || cb == "同胞" || cb == "聖戦" || cb == "継承"; }      // はじめから大義のある目的
float eff(const State& w, int64_t s, int k) { return w.rulers_eff[s * 6 + k]; }
double gumbel(Rng& g, double scale) {
    double u = 1 - g.random();
    return u < 1 ? 0.0 - scale * std::log(-std::log(u)) : gumbel(g, scale);
}
int64_t allies(const State& w, int64_t s) {
    int64_t n = 0;
    for (int64_t t = 0; t < w.S; t++) n += w.wars_ally[s * w.S + t];
    return n;
}
// 同盟の組。前半に1つめの国、後半に2つめの国
void count_pairs(State& w) {
    Ints i, j;
    for (int64_t s = 0; s < w.S; s++)
        for (int64_t t = 0; t < w.S; t++)
            if (w.wars_ally[s * w.S + t]) i.push_back(s), j.push_back(t);
    i.insert(i.end(), j.begin(), j.end());
    w.wars_pairs = i;
}
double gap(const State& w, int64_t c, int64_t d) {                  // 2つのマスの、まっすぐの距離（球の半径が1）
    const double *p = w.pos + c * 3, *q = w.pos + d * 3;
    double x = p[0] - q[0], y = p[1] - q[1], z = p[2] - q[2];
    return std::sqrt(x * x + y * y + z * z);
}
double quantile(std::vector<double> v, double q) {                  // numpy の quantile
    std::sort(v.begin(), v.end());
    double at = (v.size() - 1) * q, t = at - std::floor(at);
    size_t i = (size_t)at;
    double a = v[i], b = v[std::min(i + 1, v.size() - 1)], d = b - a;
    return t >= 0.5 ? b - d * (1 - t) : a + d * t;
}
}  // namespace

int64_t wars::cbi(const std::string& cb) { return std::find(std::begin(CB), std::end(CB), cb) - std::begin(CB); }
std::string wars::span(double t) {
    int64_t n = std::max((int64_t)std::nearbyint(t * 12), (int64_t)1);
    return (n >= 12 ? std::to_string(n / 12) + "年" : "") + (n % 12 ? std::to_string(n % 12) + "か月" : "");
}
double wars::reachto(const State& w, int64_t s, int64_t c) {
    int64_t cap = w.cap[s] < 0 ? w.cap[s] + w.K : w.cap[s];
    double d = arc_km(w.pos + cap * 3, w.pos + c * 3) * roads::cut(w, s, c);
    return std::max(0.1, std::exp(-d / (w.wars_D[s] * (w.port_[c] ? 1.35 : 1.0))));
}
bool wars::fights(const State& w, int64_t s) {
    return std::any_of(w.wars_war + s * w.S, w.wars_war + (s + 1) * w.S, [](int16_t x) { return x != 0; });
}

// ---- 国の出入り --------------------------------------------------------------
void wars::start(State& w, int64_t s, int64_t parent, int64_t y) {
    const int64_t S = w.S;
    for (int64_t t = 0; t < S; t++) both(w, w.wars_fr, s, t, -0.1f), both(w, w.wars_gr, s, t, 0);
    w.wars_lord[s] = -1, w.wars_stance[s] = 3, w.wars_mom[s] = 0, w.wars_foe[s] = -1, w.wars_old_n[s] = w.n[s];
    w.wars_men[s] = 0.006 * w.pop_[s];
    if (parent >= 0) {
        both(w, w.wars_fr, s, parent, -0.3f);
        w.wars_gr[parent * S + s] = 0.4f;
    }
}

void wars::end_state(State& w, int64_t s, int64_t y) {
    const int64_t S = w.S;
    std::set<int64_t> in(w.wars_war + s * S, w.wars_war + (s + 1) * S);
    in.erase(0);
    for (int64_t k : PySet(in).list()) {                            // 戦争を終える順は、PySet の並び
        War* r = w.wars_id.find(k);
        if (!r) continue;
        if (r->A[0] == s || r->B[0] == s)
            finish(w, k, y, 0.0, s);
        else
            leave(w, k, s);
    }
    for (int64_t t = 0; t < S; t++) w.wars_war[s * S + t] = w.wars_war[t * S + s] = 0;
    for (int64_t t = 0; t < S; t++)
        if (w.wars_ally[s * S + t]) pact(w, 0, s, t, y, false);
    for (int64_t t = 0; t < S; t++) {
        w.wars_ally[s * S + t] = w.wars_ally[t * S + s] = false;
        both(w, w.wars_truce, s, t, -1), both(w, w.wars_kin, s, t, 0), both(w, w.wars_trd, s, t, 0);
    }
    if (w.wars_lord[s] >= 0) unbind(w, s, y);
    for (int64_t t = 0; t < S; t++)
        if (w.wars_lord[t] == s) unbind(w, t, y);
    w.wars_men[s] = w.wars_P[s] = w.wars_F[s] = 0;
    std::replace(w.wars_foe, w.wars_foe + S, s, (int64_t)-1);
    std::erase_if(w.wars_pay, [&](const Pay& p) { return p.s0 == s || p.s1 == s; });
}

// 盟約や従属の、期間の記録。kind: 0 同盟、ほかは lordk の番号
void wars::pact(State& w, int64_t kind, int64_t a, int64_t b, int64_t y, bool on) {
    Three k = {kind, w.uid[a], w.uid[b]};
    if (kind == 0 && k[1] > k[2]) std::swap(k[1], k[2]);
    if (on) {
        if (!w.wars_open.has(k)) w.wars_open[k] = w.now();
    } else if (double* from = w.wars_open.find(k)) {
        w.wars_pacts.add({k[0], k[1], k[2], *from, w.now()});
        w.wars_open.erase(k);
    }
}

// 国の番号が替わったとき、続いている戦争・盟約・貢納・失地の記録を引き継ぐ
void wars::rename(State& w, int64_t old, int64_t now, int64_t y) {
    auto fix = [&](int64_t& v) { if (v == old) v = now; };
    for (auto& [k, r] : w.wars_id.items) fix(r.ua), fix(r.ud);
    std::vector<Three> mine;
    for (auto& [k, from] : w.wars_open.items)
        if (k[1] == old || k[2] == old) mine.push_back(k);
    for (Three k : mine) {
        w.wars_pacts.add({k[0], k[1], k[2], *w.wars_open.find(k), w.now()});
        w.wars_open.erase(k);
        fix(k[1]), fix(k[2]);
        if (k[0] == 0 && k[1] > k[2]) std::swap(k[1], k[2]);
        w.wars_open[k] = w.now();
    }
    for (Pay& p : w.wars_pay) fix(p.u0), fix(p.u1);
    for (Captive& p : w.armies_taken) fix(p.u0), fix(p.u1);
    std::replace(w.wars_lost, w.wars_lost + w.K, old, now);
    for (auto& [a, p] : w.wars_plot.items) fix(p.ua), fix(p.ud);
    Dict<Two, double> claim;
    for (auto [k, z] : w.wars_claim.items) fix(k[0]), fix(k[1]), claim[k] = z;
    w.wars_claim = claim;
}

// 従属: 1 朝貢、2 属国、3 同君連合、4 封土（主君から任された領地）
void wars::bind(State& w, int64_t s, int64_t lord, int64_t kind, int64_t y) {
    const int64_t S = w.S;
    int64_t* of = w.wars_lord;
    if (of[lord] >= 0) lord = of[lord];
    if (lord == s || w.wars_war[s * S + lord]) return;
    Ints under;
    for (int64_t t = 0; t < S; t++)
        if (of[t] == s) under.push_back(t);
    for (int64_t t : under) {                                       // 入れ子は1段まで
        unbind(w, t, y);
        if (t != lord && !w.wars_war[t * S + lord] && of[lord] < 0) {
            of[t] = lord, w.wars_lordk[t] = 1, w.wars_lsince[t] = w.now();
            pact(w, 1, t, lord, y, true);
        }
    }
    if (of[s] >= 0) unbind(w, s, y);
    if (w.wars_ally[s * S + lord]) {
        pact(w, 0, s, lord, y, false);
        w.wars_ally[s * S + lord] = w.wars_ally[lord * S + s] = false;
    }
    of[s] = lord, w.wars_lordk[s] = kind, w.wars_lsince[s] = w.now();
    pact(w, kind, s, lord, y, true);
}

void wars::unbind(State& w, int64_t s, int64_t y) {
    int64_t l = w.wars_lord[s];
    if (l >= 0) pact(w, w.wars_lordk[s], s, l, y, false);
    w.wars_lord[s] = -1, w.wars_lordk[s] = 0;
}

// ---- 1年 ------------------------------------------------------------------
void wars::year(State& w, int64_t y) {
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    Ints a;
    for (int64_t s = 0; s < S; s++)
        if (w.alive[s]) a.push_back(s);

    // 隣り合う国の組と、街道が国境をこえているか
    auto pair = [&](int32_t i, int32_t j) -> int64_t {              // 小さい席 × S + 大きい席。組でなければ -1
        int64_t x = w.own[i], z = w.own[j];
        return x != z && w.is_state(x) && w.is_state(z) ? std::min(x, z) * S + std::max(x, z) : -1;
    };
    std::vector<std::pair<int64_t, bool>> key;
    for (int64_t e = 0; e < w.E; e++) {
        int64_t k = pair(w.EI[e], w.EJ[e]);
        if (k >= 0) key.push_back({k, !(w.roads_q[e] > 0.4)});      // 街道のある道が、組の先頭に来るように並べる
    }
    std::sort(key.begin(), key.end());
    key.erase(std::unique(key.begin(), key.end(), [](auto& p, auto& q) { return p.first == q.first; }), key.end());
    if (y % 10 == 0 && w.N) {
        std::set<int64_t> sea;
        for (int64_t e = 0; e < w.N; e++) {
            int64_t k = pair(w.SI[e], w.SJ[e]);
            if (k >= 0 && w.SD[e] < 250 + 0.12 * y) sea.insert(k);
        }
        w.wars_sea.assign(sea.begin(), sea.end());
    }
    size_t land = key.size();
    for (int64_t k : w.wars_sea) {
        auto i = std::lower_bound(key.begin(), key.begin() + land, std::pair{k, false});
        if ((i == key.begin() + land || i->first != k) && w.alive[k / S] && w.alive[k % S]) key.push_back({k, true});
    }
    const size_t n = key.size();
    w.wars_pa.resize(n), w.wars_pb.resize(n);
    for (size_t i = 0; i < n; i++) w.wars_pa[i] = key[i].first / S, w.wars_pb[i] = key[i].first % S;

    // 気持ちの移り変わり
    std::vector<double> f(n);
    for (size_t i = 0; i < n; i++) {
        int64_t p = w.wars_pa[i], q = w.wars_pb[i], pq = p * S + q;
        int64_t cp = w.faith_sf[p], cq = w.faith_sf[q];
        float gr = std::max(w.wars_gr[pq], w.wars_gr[q * S + p]), fr = w.wars_fr[pq];
        double goal = 0.35 * folk::near(w, w.rul[p], w.rul[q]) + 0.20 * faith::near(w, cp, cq) - 0.25 * faith::clash(w, cp, cq) +
                      0.4 * w.wars_ally[pq] + 0.2f * w.wars_trd[pq] + 0.3f * w.wars_kin[pq] - 0.8f * gr -
                      0.15 * (w.wars_war[pq] > 0);
        f[i] = fr + 0.05 * (goal - fr);
        both(w, w.wars_fr, p, q, (float)f[i]);
    }
    if (y % 5 == 0)
        for (int64_t i = 0; i < S * S; i++) w.wars_gr[i] *= 0.918f, w.wars_kin[i] *= 0.905f;      // 恨みの半減期は約40年
    std::vector<double> ta(S), tb(S);
    for (size_t i = 0; i < n; i++) {
        int64_t p = w.wars_pa[i], q = w.wars_pb[i], pq = p * S + q;
        bool peace = w.wars_war[pq] == 0, road = !key[i].second, trader = w.wars_stance[p] == 4 || w.wars_stance[q] == 4;
        float t = w.wars_trd[pq];
        bool up = g.random() < 0.02 * (1 + road) * (1 + 2 * trader) * (1 + f[i]) && peace && t == 0;
        t = (up ? 0.05f : t > 0 ? std::min(t + 0.05f, 1.0f) : 0) * peace;
        both(w, w.wars_trd, p, q, t);
        ta[p] += t, tb[q] += t;
    }
    for (int64_t s = 0; s < S; s++) w.wars_tradesum[s] = std::min(ta[s] + tb[s], 4.0) / 4;

    // 兵と国力
    std::vector<double> rev(S), want(S), arms = economy::arms(w);
    for (int64_t s = 0; s < S; s++) {
        rev[s] = std::max(w.eco_rev[s], 1.0);
        w.wars_tr[s] = clip(w.eco_gold[s] / rev[s], 0, 2);
        w.wars_mil[s] = arms[s];
        double afford = 0.60 * rev[s] / 5.0;
        want[s] = 0.012 * w.pop_[s] * (0.4 + 1.2 * w.Ub[s]) * (w.atwar[s] ? 1.6 : 1.0) *
                  (w.form[s] == KHAN ? 5.0 : w.form[s] == PAPAL ? 0.5 : 1.0) * (0.7 + 0.3 * w.unions_force[s]);      // 州の多い国は、中央に集まる兵が少ない
        want[s] = std::min(want[s], afford * (w.atwar[s] ? 1.5 : 1.0) + 0.1 * w.eco_gold[s] / 5);
    }
    for (int64_t s : a) w.wars_men[s] += 0.2 * (want[s] - w.wars_men[s]);
    for (int64_t s = 0; s < S; s++) {
        double F = w.wars_men[s] / 1000;
        if (F > 50) F = 50 * np_pow(std::max(F, 1.0) / 50, 0.6);
        double q = clip((1 + 0.11f * eff(w, s, 1)) + 0.12 * w.court_arm[s], 0.5, 1.6) * (w.con[s] ? 1.1 : 1.0) * np_pow(w.eco_paid[s], 0.5) * (0.6 + 0.8 * w.leg[s]) * (w.civ[s] > 0 ? 0.55 : 1.0);
        w.wars_F[s] = w.alive[s] ? F * (1 + 1.3 * arms[s]) : 0;
        w.wars_q[s] = q;
        w.wars_P[s] = w.wars_F[s] * q;
        w.wars_D[s] = (850 + (double)(900 * y) / w.start) * (1 + 0.6 * w.wri[s]) * (w.form[s] == KHAN ? 1.5 : 1.0);
    }
    outlook(w, y, a);
    bonds(w, y, a);
    if (y % 5 == 0) leagues(w, y, a);
    declare(w, y);
    for (int64_t s = 0; s < S; s++)
        if (w.atwar[s] && w.armies_field[s] <= 0) w.wars_men[s] *= 0.95;      // 軍を出している国の損害は、軍ごとに数える
    armies::start_year(w, y);
    std::fill_n(w.atwar, S, false);
    for (auto& [k, r] : w.wars_id.items) {
        for (int64_t s : r.A) w.atwar[s] = true;
        for (int64_t s : r.B) w.atwar[s] = true;
    }
    std::erase_if(w.wars_pay, [&](const Pay& p) {                   // 賠償
        if (w.uid[p.s0] != p.u0 || w.uid[p.s1] != p.u1 || y >= p.until) return true;
        double v = std::min(p.v, 0.4 * rev[p.s0]);
        w.wars_flow[p.s0] -= v;
        w.wars_flow[p.s1] += v;
        return false;
    });
    for (int64_t s = 0; s < S; s++) w.wars_mom[s] *= 0.9;
    if (y % 30 == 0) {
        w.wars_grow.resize(S);
        for (int64_t s = 0; s < S; s++) w.wars_grow[s] = (w.n[s] - w.wars_old_n[s]) / std::max(w.wars_old_n[s], 1.0), w.wars_old_n[s] = w.n[s];
    }
}

void wars::month(State& w, int64_t y, int64_t m) {
    if (w.wars_plot.size()) scheme(w, y);
    if (!w.armies_taken.empty()) armies::captives(w);
    if (!w.wars_id.size()) return;
    if (m % 3 == 0) fight(w, y, m);
    armies::month(w, y, m);
    capture(w, m);
    peace(w, y, m);
}

// 脅威と、外交の方針
void wars::outlook(State& w, int64_t y, const Ints& a) {
    const int64_t S = w.S;
    w.wars_A = w.wars_pa, w.wars_B = w.wars_pb;
    w.wars_A.insert(w.wars_A.end(), w.wars_pb.begin(), w.wars_pb.end());
    w.wars_B.insert(w.wars_B.end(), w.wars_pa.begin(), w.wars_pa.end());
    std::vector<double> P(S), opp(S, -1.0);
    for (int64_t s = 0; s < S; s++) P[s] = std::max(w.wars_P[s], 0.05);
    std::fill_n(w.wars_thr, S, -2.0);
    if (!w.wars_A.empty()) std::fill_n(w.wars_foe, S, -1);
    std::vector<double> most(S, -INFINITY);
    for (size_t i = 0; i < w.wars_A.size(); i++) {
        int64_t A = w.wars_A[i], B = w.wars_B[i];
        if (w.wars_ally[A * S + B] || w.wars_lord[A] == B || w.wars_lord[B] == A || w.wars_kin[A * S + B] > 0.4f) continue;
        double r = std::log(P[B] * reachto(w, B, w.cap[A]) / P[A]);
        w.wars_thr[A] = std::max(w.wars_thr[A], r);
        if (r >= most[A]) most[A] = r, w.wars_foe[A] = B;           // 一番こわい隣。同じなら、あとのもの
        opp[A] = std::max(opp[A], clip(std::log(P[A] * reachto(w, A, w.cap[B]) / P[B]), -1, 2));
    }
    for (int64_t s : a) {
        if (!(w.hand[s] >= y - 1 || (w.uid[s] + y) % 5 == 0)) continue;
        float adm = eff(w, s, 0), mil = eff(w, s, 1), dip = eff(w, s, 2), amb = eff(w, s, 3);
        double t = w.wars_tr[s], u = w.unrest[s], th = w.wars_thr[s];
        const double sc[] = {(0.8f * amb + 0.5f * mil) + 0.4 * t + 0.35 * opp[s] + 0.4 * w.wars_mom[s] - 0.8 * u - 0.35,
                             0.5f * dip + 1.0 * th - 0.3f * amb + 0.2,
                             1.5 * (th - 1.0) - 0.8f * amb + 0.4f * dip,
                             0.7f * adm + 1.5 * u - 0.4 * t - 0.3f * amb + 0.6,
                             0.5f * dip + 0.8 * w.port[s] + 0.6 * w.wars_tradesum[s] - 0.3f * mil - 0.1};
        double best = -INFINITY;
        for (int k = 0; k < 5; k++) {
            double v = sc[k] + gumbel(w.wars_rng, 0.3);
            if (v > best) best = v, w.wars_stance[s] = k;
        }
    }
}

// 婚姻、朝貢と属国の移り変わり
void wars::bonds(State& w, int64_t y, const Ints& a) {
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    for (size_t i = 0; i < w.wars_pa.size(); i++) {
        int64_t s = w.wars_pa[i], t = w.wars_pb[i], st = s * S + t;
        double p = 0.012 * (1 + 2 * w.wars_ally[st]) * (1 + 0.3f * std::min(std::max(eff(w, s, 2) + eff(w, t, 2), -2.0f), 2.0f)) *
                   (w.wars_fr[st] > 0) * !elected(w.form[s]) * !elected(w.form[t]) * (w.wars_war[st] == 0);
        if (g.random() < p) {
            both(w, w.wars_kin, s, t, std::min(1.0f, w.wars_kin[st] + 0.5f));
            both(w, w.wars_fr, s, t, w.wars_fr[st] + 0.15f);
        }
    }
    auto P = [&](int64_t s) { return std::max(w.wars_P[s], 0.05); };
    std::vector<std::pair<int64_t, double>> v;
    for (int64_t s = 0; s < S; s++)
        if (int64_t l = w.wars_lord[s]; w.alive[s] && l >= 0) v.push_back({s, std::log(P(l) * reachto(w, l, std::max<int64_t>(w.cap[s], 0)) / P(s))});
    for (auto [s, x] : v) {
        int64_t l = w.wars_lord[s], k = w.wars_lordk[s];
        if (l < 0) continue;
        if (!w.alive[l]) {
            unbind(w, s, y);
            continue;
        }
        const double share[] = {0, 0.04, 0.10, 0.05, 0.10};
        w.wars_flow[s] -= share[k] * w.eco_rev[s];
        w.wars_flow[l] += share[k] * w.eco_rev[s];
        double r = g.random(), age = y - w.wars_lsince[s];
        int act = -1;
        if (k == 1 && r < 0.015 + 0.10 * (x < 0.4))
            act = LAPSE;
        else if (k == 2 && r < 0.006 + 0.10 * (x < 0.2) + 0.05 * (w.civ[l] > 0))
            act = BREAK;
        else if (k == 2 && age > 30 && g.random() < 0.012 * (1 + folk::near(w, w.rul[s], w.rul[l])) && w.n[l] > w.n[s] && touch(w, l, s))
            act = ABSORB;
        else if (k == 3) {
            if (w.hand[s] >= y - 1 && g.random() < 0.08) act = LOOSE;
        } else if (k == 4) {                                        // 封土
            if (r < 0.003 + 0.06 * (x < 0) + 0.05 * (w.civ[l] > 0) * (x < 1) + 0.03 * (w.leg[l] < 0.3))
                act = g.random() < 0.6 ? BREAK : LAPSE;
            else if (age > 25 && g.random() < 0.004 * (1 + 2 * w.bur[l]) * (w.leg[l] > 0.5) && touch(w, l, s))
                act = ABSORB;
        }
        if (act >= 0) w.later(s, ACT_tie, {(double)s, (double)l, (double)k, x, (double)act});
    }
    for (int64_t s : a)                                             // 恭順の国が、強い隣に使いを出す
        if (w.wars_stance[s] == 2 && w.wars_lord[s] < 0 && w.wars_foe[s] >= 0 && w.alive[s] && g.random() < 0.10) w.later(s, ACT_submit, {(double)s, (double)w.wars_foe[s]});
}

// 主従の終わり。決まったときと同じ主従のままなら起きる。k: 主従の種類、x: 国力の比の対数
void wars::tie(State& w, int64_t s, int64_t l, int64_t k, double x, int64_t what, int64_t y) {
    if (w.wars_lord[s] != l || w.wars_lordk[s] != k || !w.alive[l]) return;
    double age = w.now() - w.wars_lsince[s];
    unbind(w, s, y);
    if (what == LAPSE) {
        float& gr = w.wars_gr[l * w.S + s];
        gr = std::min(gr + 0.3f, 1.0f);
        if (w.n[l] >= 12) nations::event(w, y, "離脱", {.a = s, .b = l, .cell = w.cap[s], .val = 1, .hint = x < 0.4 ? "宗主国の力が弱まった" : "目立った条件はなく、偶然"});
    } else if (what == BREAK) {
        nations::event(w, y, "離脱", {.a = s, .b = l, .cell = w.cap[s], .val = 2, .hint = w.civ[l] > 0 ? "宗主国の内乱の隙" : x < 0.2 ? "宗主国の力が弱まった" : "目立った条件はなく、偶然"});
        begin(w, l, s, y, "独立", nations::cells_of(w, s));
    } else if (what == ABSORB) {
        std::string hint = k != 4 ? std::format("属国になって{:.0f}年たち、宗主国に組みこまれた", age) : std::format("領地を任されて{:.0f}年たち、主君が直接治めるようにした", age);
        nations::event(w, y, "併合", {.a = l, .b = s, .cell = w.cap[s], .hint = hint});
        nations::transfer(w, nations::cells_of(w, s), l, y, false);
    }
}

void wars::submit(State& w, int64_t s, int64_t l, int64_t y) {
    if (!w.alive[l] || w.wars_war[s * w.S + l] || w.wars_lord[l] >= 0 || w.wars_lord[s] >= 0) return;
    int64_t kind = folk::near(w, w.rul[s], w.rul[l]) > 0.5 && w.n[s] <= 12 && w.wars_rng.random() < 0.5 ? 2 : 1;
    bind(w, s, l, kind, y);
    if (w.wars_lord[s] == l && std::max(w.n[l], w.n[s]) >= 12)
        nations::event(w, y, kind == 1 ? Kind("朝貢") : Kind("属国"), {.a = s, .b = l, .cell = w.cap[s], .hint = "強い隣国をおそれ、みずから従った"});
}

// 同じ相手をこわがる国どうしの同盟と、覇者に対する連合
void wars::leagues(State& w, int64_t y, const Ints& a) {
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    const int64_t* foe = w.wars_foe;
    for (int64_t i = 0; i < S; i++)
        for (int64_t j = i + 1; j < S; j++) {
            if (!w.wars_ally[i * S + j]) continue;
            bool same = foe[i] == foe[j] && foe[i] >= 0;
            double p = (w.wars_fr[i * S + j] < -0.2f ? 0.25 : same ? 0.05 : 0.07) + 0.05 * (w.hand[i] > y - 5 || w.hand[j] > y - 5);
            if (g.random() < 1 - np_pow(1 - p, 5)) w.later(i, ACT_part_ways, {(double)i, (double)j});
        }
    Ints k, s, t;
    std::vector<double> luck;
    for (int64_t x : a)
        if (w.wars_thr[x] > 0.1 && foe[x] >= 0 && allies(w, x) < 3 && w.wars_lord[x] < 0 && w.alive[x]) k.push_back(x);
    for (size_t i = 0; i < k.size(); i++) luck.push_back(g.random());
    Ints o = np_argsort(k.size(), [&](int64_t i) { return std::pair{foe[k[i]], luck[i]}; });      // こわい相手ごとに、でたらめな順に並べる
    for (size_t i = 0; i + 1 < o.size(); i++) {
        int64_t p = k[o[i]], q = k[o[i + 1]];
        if (foe[p] == foe[q] && !w.wars_ally[p * S + q] && w.wars_war[p * S + q] == 0 && gap(w, w.cap[p], w.cap[q]) < 0.55) s.push_back(p), t.push_back(q);
    }
    for (size_t i = 0; i < s.size(); i++) {
        int64_t p = s[i], q = t[i];
        double v = (1.5f * w.wars_fr[p * S + q] + 0.25f * (eff(w, p, 2) + eff(w, q, 2))) + 0.5 * std::min(w.wars_thr[p], w.wars_thr[q]);
        if (g.random() < 5 * 0.10 * sig(v) * (w.wars_stance[p] == 1 || w.wars_stance[q] == 1 ? 2 : 1)) w.later(p, ACT_befriend, {(double)p, (double)q});
    }
    // 連合: まわりの国を全部合わせた力の3割を超え、30年で15%以上広がった国に対して
    if (w.wars_grow.empty()) return;
    const double* P = w.wars_P;
    std::vector<double> tot(S);
    for (size_t i = 0; i < w.wars_A.size(); i++) tot[w.wars_A[i]] += P[w.wars_B[i]];
    for (int64_t h : a)
        if (P[h] > 0.3 * (P[h] + tot[h]) && w.wars_grow[h] > 0.15 && w.n[h] >= 25 && w.alive[h] && g.random() < 0.25) w.later(h, ACT_coalition, {(double)h});
}

void wars::part_ways(State& w, int64_t a, int64_t b, int64_t y) {
    bool &ab = w.wars_ally[a * w.S + b], &ba = w.wars_ally[b * w.S + a];
    if (!ab) return;
    ab = ba = false;
    pact(w, 0, a, b, y, false);
}

void wars::befriend(State& w, int64_t a, int64_t b, int64_t y, const std::string& hint, int64_t least) {
    bool &ab = w.wars_ally[a * w.S + b], &ba = w.wars_ally[b * w.S + a];
    if (!w.alive[b] || w.wars_war[a * w.S + b] || ab || w.wars_lord[a] >= 0 || w.wars_lord[b] >= 0) return;
    ab = ba = true;
    both(w, w.wars_fr, a, b, std::max(w.wars_fr[a * w.S + b], 0.2f));
    pact(w, 0, a, b, y, true);
    if (std::min(w.n[a], w.n[b]) >= least) nations::event(w, y, "同盟", {.a = a, .b = b, .cell = w.cap[a], .hint = hint});
}

// 覇者 h に対する連合
void wars::coalition(State& w, int64_t h, int64_t y) {
    const int64_t S = w.S;
    const double* P = w.wars_P;
    Ints near_by = neighbors(w, h), all = near_by, m;
    PySet friends;                                                  // 国境を接する国の、同盟国
    for (int64_t s : near_by)
        for (int64_t t = 0; t < S; t++)
            if (w.wars_ally[s * S + t]) friends.add(t);
    for (int64_t t : friends.list())
        if (t != h && std::find(near_by.begin(), near_by.end(), t) == near_by.end()) all.push_back(t);
    for (int64_t t : all) {
        int64_t th = t * S + h;
        if (w.wars_lord[t] >= 0 || w.wars_ally[th] || w.wars_war[th] || !(w.wars_truce[th] < (float)w.now())) continue;
        float v = 0.3f + 0.5f * eff(w, t, 2) + 0.8f * w.wars_gr[th];
        double fear = std::log(P[h] / std::max(P[t], 0.05)) - 1, u = w.wars_rng.random();
        if (fear > 0 ? u < sig(v - 0.8 * fear) : (float)u < sig(v)) m.push_back(t);      // 引くものがなければ、32ビットのまま
    }
    double sum = 0;
    for (int64_t t : m) sum += P[t];
    if (m.size() < 2 || sum < 0.6 * P[h]) return;
    std::stable_sort(m.begin(), m.end(), [&](int64_t s, int64_t t) { return P[s] > P[t]; });
    Ints c;
    for (int64_t x : nations::cells_of(w, h))
        if (w.since[x] > y - 40 && x != w.cap[h]) c.push_back(x);
    if (c.empty()) return;
    int64_t k = begin(w, m[0], h, y, "連合", c, "", Ints(m.begin() + 1, m.end()));
    if (k) nations::event(w, y, "連合", {.a = m[0], .b = h, .cell = w.cap[h], .val = (double)w.wars_id.find(k)->A.size()});
}

// ---- 宣戦 ------------------------------------------------------------------
void wars::declare(State& w, int64_t y) {
    const int64_t S = w.S;
    const Ints &A = w.wars_A, &B = w.wars_B;
    const size_t n = A.size();
    if (!n) return;
    std::vector<double> P(S), hs(S), want(S), r(n), u(n);
    for (int64_t s = 0; s < S; s++) P[s] = std::max(w.wars_P[s], 0.05);
    if (y % 5 == 0) count_pairs(w);                                 // 同盟の組は5年ごとに数え直す。その前の年は、同盟がまだない
    for (size_t i = 0, k = w.wars_pairs.size() / 2; i < k; i++) {
        int64_t s = w.wars_pairs[i], t = w.wars_pairs[i + k];
        hs[s] += P[t] * w.wars_ally[s * S + t];
    }
    for (int64_t c : w.cs) {
        const float* q = w.eco_res + c * 7;
        want[std::max(w.own[c], 0)] += q[0] + q[1] + q[3] + q[4];
    }
    w.wars_odds.clear();
    for (size_t i = 0; i < n; i++) {
        int64_t a = A[i], b = B[i], lo = w.wars_lord[b];
        r[i] = P[a] * reachto(w, a, w.cap[b]) / (P[b] + 0.5 * hs[b] + (lo >= 0 ? P[lo] * 0.7 : 0));
        w.wars_odds[{a, b}] = r[i];
    }
    const double ST[] = {0.7, 0, -1.5, -1.0, -0.6};
    Ints k;
    for (size_t i = 0; i < n; i++) {
        int64_t a = A[i], b = B[i], ab = a * S + b, la = w.wars_lord[a], lb = w.wars_lord[b], fa = w.faith_sf[a], fb = w.faith_sf[b];
        u[i] = w.par_war + 1.1 * clip(std::log(r[i]), -2, 2) + 0.6 * std::log(std::max<int64_t>(w.n[a], 1) / 10.0) + 0.8f * eff(w, a, 3) + ST[w.wars_stance[a]] +
               0.3 * w.wars_mom[a] + 1.0f * w.wars_gr[ab] -
               1.5f * w.wars_fr[ab] - 1.5f * w.wars_kin[ab] - 0.8f * w.wars_trd[ab] + 0.5 * (w.hand[b] >= y - 2 || w.civ[b] > 0) - 1.0 * (w.eco_fd[a] > 0.2) - 1.2 * w.atwar[a] -
               2.0 * (w.civ[a] > 0) + 0.15 * std::min(want[b], 3.0) + 0.4 * (w.form[a] == KHAN) -
               1.5 * (w.form[a] == PAPAL) - 2.5 * (w.form[b] == PAPAL && fa == fb) + 1.0 * w.unions_heir.has({w.uid[a], w.uid[b]}) +
               0.4 * faith::clash(w, fa, fb) * std::min(std::max(1 - 0.4f * eff(w, a, 4), 0.0f), 2.0f);
        bool ban = w.n[a] <= 3 || (w.n[b] <= 3 && lb < 0 && hs[b] == 0) || w.wars_war[ab] > 0 || w.wars_truce[ab] >= (float)y ||
                   w.wars_ally[ab] || la == b || lb == a || (la >= 0 && (la == lb || w.wars_lordk[a] >= 2));
        if (w.wars_rng.random() < sig(u[i]) && !ban) k.push_back(i);
    }
    std::set<int64_t> done;
    for (int64_t o : np_argsort(k.size(), [&](int64_t i) { return -u[k[i]]; })) {
        int64_t i = k[o], a = A[i], d = B[i];
        if (done.count(a) || w.wars_plot.has(a) || !w.alive[a] || !w.alive[d] || w.wars_war[a * S + d] || w.wars_ally[a * S + d] || w.wars_lord[d] == a || w.wars_lord[a] == d) continue;
        done.insert(a);
        w.later(a, ACT_aim, {(double)a, (double)d, r[i]});
    }
}

// 戦争を決めた国が、すぐ宣戦するか、先に口実を整えるか
void wars::aim(State& w, int64_t a, int64_t d, int64_t y, double r) {
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    if (w.wars_plot.has(a) || !w.alive[d] || w.wars_war[a * S + d] || w.wars_ally[a * S + d] || w.wars_lord[d] == a || w.wars_lord[a] == d || w.wars_truce[a * S + d] >= (float)w.now()) return;
    auto [cb, goal] = choose(w, a, d, y, r);
    double amb = eff(w, a, 3), dip = eff(w, a, 2);
    const double* claim = w.wars_claim.find({w.uid[a], w.uid[d]});
    if (just(cb)) {
        begin(w, a, d, y, cb, goal, std::string("大義は、") + (cb == "奪回" ? "奪われた土地を取り返すこと" : cb == "同胞" ? "同じ民族の住む土地を取りもどすこと" : cb == "聖戦" ? "教えを守ること" : "婚姻でつながる国の位を継ぐこと"));
    } else if ((claim ? *claim : -1) >= w.now()) {
        begin(w, a, d, y, cb, goal, "前に整えた口実を使った");
    } else if (r > 1.2 && g.random() < clip(0.10 + 0.08 * amb - 0.04 * dip + 0.25 * (w.form[a] == KHAN), 0, 0.5)) {      // 大義のないまま攻める。正統性が下がり、まわりにうらまれる
        if (!begin(w, a, d, y, cb, goal, "大義のないまま攻めこんだ")) return;
        w.leg[a] = std::max(w.leg[a] - 0.06, 0.05);
        for (int64_t t : neighbors(w, a)) {
            if (t == d) continue;
            w.wars_gr[t * S + a] = std::min(w.wars_gr[t * S + a] + 0.10f, 1.0f);
            both(w, w.wars_fr, t, a, std::max(w.wars_fr[a * S + t] - 0.15f, -1.0f));
        }
    } else if (r >= 0.75) {                                         // 勝ち目がなければ、計画も始めない
        double n = 1.6 + 0.6 * (cb == "征服") - 0.5 * (cb == "朝貢") - 0.4 * dip - 0.8 * (double)w.wars_gr[a * S + d] + 0.5 * (w.n[d] > w.n[a]) + g.exponential(0.7);
        w.wars_plot[a] = {d, w.uid[a], w.uid[d], cbi(cb), w.now(), w.now() + std::nearbyint(12 * clip(n, 1, 5)) / 12, false, w.hand[a]};
        if (std::max(w.n[a], w.n[d]) >= 5) nations::event(w, y, "正当化", {.a = a, .b = d, .cell = goal.at(0), .val = (double)cbi(cb)});
    }
}

// 口実づくりの1か月。相手に知られると、仲が悪くなり、相手は味方を探すか、戦わずに従う
void wars::scheme(State& w, int64_t y) {
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    Ints who;
    for (auto& [a, p] : w.wars_plot.items) who.push_back(a);
    std::sort(who.begin(), who.end());
    auto ally = [&](int64_t s, int64_t t) -> bool& { return w.wars_ally[s * S + t]; };
    auto war = [&](int64_t s, int64_t t) { return w.wars_war[s * S + t] != 0; };
    const int64_t* lord = w.wars_lord;
    for (int64_t a : who) {
        Plot p = *w.wars_plot.find(a);
        const int64_t d = p.d;
        if (w.uid[a] != p.ua || w.uid[d] != p.ud || !w.alive[a] || !w.alive[d]) {
            w.wars_plot.erase(a);
            continue;
        }
        const double* odds = w.wars_odds.find({a, d});
        double r = odds ? *odds : 0.0;
        bool fresh = w.hand[a] > p.king;                            // この月に君主が代わったか
        w.wars_plot.find(a)->king = w.hand[a];
        w.wars_flow[a] -= 0.03 / 12 * w.eco_rev[a];                 // 使者、証文、味方の買収
        bool free = lord[a] < 0 && lord[d] < 0;
        std::string drop = ally(a, d) ? "相手と同盟を結んだ"
                           : lord[a] == d || lord[d] == a || (!free && lord[a] == lord[d]) ? "主従の関係になった"
                           : war(a, d)     ? "すでに相手と戦っている"
                           : r <= 0        ? "国境が離れた"
                           : w.civ[a] > 0  ? "国が乱れた"
                           : fresh && eff(w, a, 3) < 0.3f && g.random() < 0.5 ? "君主が代わり、計画を引きつがなかった"
                                                                              : "";
        if (drop.empty() && !p.known && (float)g.random() < part(std::min(std::max(0.40f + 0.12f * eff(w, d, 2), 0.1f), 0.8f), 12)) {
            w.wars_plot.find(a)->known = true;
            both(w, w.wars_fr, a, d, std::min(w.wars_fr[a * S + d], -0.3f));
            w.wars_gr[d * S + a] = std::min(w.wars_gr[d * S + a] + 0.1f, 1.0f);
            both(w, w.wars_trd, a, d, 0);
            if (free && r > 2.0 && g.random() < clip(0.12 + 0.20 * (w.wars_stance[d] == 2) - 0.08f * eff(w, d, 3), 0, 0.5)) {
                bind(w, d, a, 1, y);
                if (lord[d] == a) {
                    if (std::max(w.n[a], w.n[d]) >= 8) nations::event(w, y, "朝貢", {.a = d, .b = a, .cell = w.cap[d], .hint = std::format("戦争の口実を突きつけられ、戦わずに従った。相手の国力は{:.1f}倍", r)});
                    w.wars_plot.erase(a);
                    continue;
                }
            }
            if (lord[d] < 0 && allies(w, d) < 3) {
                Ints m;
                for (int64_t t : neighbors(w, d))
                    if (t != a && w.wars_foe[t] == a && lord[t] < 0 && !ally(t, d) && !war(t, d) && allies(w, t) < 3) m.push_back(t);
                if (!m.empty() && g.random() < 0.35) {
                    int64_t t = *std::max_element(m.begin(), m.end(), [&](int64_t i, int64_t j) { return std::pair{w.wars_fr[i * S + d], i} < std::pair{w.wars_fr[j * S + d], j}; });
                    ally(t, d) = ally(d, t) = true;
                    both(w, w.wars_fr, t, d, std::max(w.wars_fr[t * S + d], 0.2f));
                    pact(w, 0, t, d, y, true);
                    count_pairs(w);
                    if (std::min(w.n[t], w.n[d]) >= 8) nations::event(w, y, "同盟", {.a = d, .b = t, .cell = w.cap[d], .hint = "攻めこむ口実を作っている国に、ともに備えた"});
                }
            }
        }
        if (drop.empty() && w.now() >= p.due - 1e-6) {
            w.wars_claim[{p.ua, p.ud}] = w.now() + CLAIM;
            bool truce = w.wars_truce[a * S + d] >= (float)w.now();
            if (r < 0.6)
                drop = std::format("相手との力の差が縮んだ（国力は相手側の{:.1f}倍）", r);
            else if ((w.atwar[a] || truce) && w.now() < p.due + 5)  // ほかの戦争が終わるのを待つ
                continue;
            else if (truce)
                drop = "休戦の約束が残っていた";
            else {
                auto [cb, goal] = choose(w, a, d, y, r);
                if (!just(cb)) {
                    if (p.cb != RESOURCE || cb == "国境") cb = CB[p.cb];
                    if (cb == "征服") goal = nations::cells_of(w, d);
                }
                begin(w, a, d, y, cb, goal, span(w.now() - p.y) + "かけて口実を整えた");
                w.wars_plot.erase(a);
                continue;
            }
        }
        if (!drop.empty()) {
            if (std::max(w.n[a], w.n[d]) >= 5) nations::event(w, y, "断念", {.a = a, .b = d, .cell = w.cap[a], .hint = drop});
            w.wars_plot.erase(a);
        }
    }
    if (y % 25 == 0 && w.mon == 0) w.wars_claim.keep([&](const Two&, double z) { return z >= y; });
}

// 戦争の目的と、狙う土地
std::pair<std::string, Ints> wars::choose(State& w, int64_t a, int64_t d, int64_t y, double r) {
    Rng& g = w.wars_rng;
    const Ints c = nations::cells_of(w, d);
    const int64_t n = c.size();
    // 国境のマスと、その隣
    std::vector<uint8_t> beside(w.K), near_by(n);
    for (int64_t i : c) {
        const int64_t* nb = w.nb + i * 6;
        if (std::none_of(nb, nb + 6, [&](int64_t j) { return j >= 0 && w.own[j] == a; })) continue;
        beside[i] = 1;
        for (int q = 0; q < 6; q++)
            if (nb[q] >= 0) beside[nb[q]] = 1;
    }
    int64_t count = 0;
    std::vector<double> far(n);
    for (int64_t i = 0; i < n; i++) count += near_by[i] = beside[c[i]], far[i] = gap(w, c[i], w.cap[a]);
    if (!count) {                                                   // 海の向こう
        double half = quantile(far, 0.5) + 1e-9;
        for (int64_t i = 0; i < n; i++) count += near_by[i] = w.coast[c[i]] && far[i] < half;
        if (!count) {
            half = quantile(far, 0.3);
            for (int64_t i = 0; i < n; i++) count += near_by[i] = far[i] <= half;
        }
    }
    Ints mine, kin, close_by;
    std::vector<float> res(n);
    for (int64_t i = 0; i < n; i++) {
        if (!near_by[i]) continue;
        int64_t x = c[i];
        const float* q = w.eco_res + x * 7;
        close_by.push_back(x);
        res[i] = q[0] + q[1] + q[3];
        if (w.wars_lost[x] == w.uid[a] && y - w.wars_lost_y[x] < 120) mine.push_back(x);
        if (w.folk_dom[x] == w.rul[a]) kin.push_back(x);
    }
    double sim = folk::near(w, w.rul[a], w.rul[d]), reach = reachto(w, a, w.cap[d]);
    int64_t k = 2 + (int64_t)(0.18 * w.n[d]) + (int64_t)(2 * std::max(eff(w, a, 3), 0.0f));
    auto top = [&](auto key, int64_t m) {                           // key の小さいほうから m 個
        Ints o = np_argsort(n, key), t;
        for (int64_t i = 0; i < std::min(m, n); i++) t.push_back(c[o[i]]);
        return t;
    };
    if (unions::claims(w, a, d) && g.random() < 0.7) return {"継承", top([&](int64_t i) { return far[i]; }, std::max<int64_t>(3, n / 2))};
    if (!mine.empty() && w.wars_gr[a * w.S + d] > 0.2f) return {"奪回", mine};
    if ((w.n[d] <= 0.25 * w.n[a] && r > 1.5) || (w.wars_stance[a] == 0 && r > 2.2 && reach > 0.35)) return {"征服", c};
    if (g.random() < 0.45 * faith::clash(w, w.faith_sf[a], w.faith_sf[d]) * std::min(std::max(1 - 0.4f * eff(w, a, 4), 0.0f), 2.0f))      // 同じ教えの民がいる土地を先に狙う
        return {"聖戦", top([&](int64_t i) { return -(value(w, c[i]) * near_by[i] * (1 + 1.5 * (near_by[i] && w.faith_f[c[i]] == w.faith_sf[a]))); }, std::min(k + 2, count))};
    if (kin.size() >= 2) return {"同胞", kin};
    if (r > 2 && sim == 0 && reach < 0.35) return {"朝貢", close_by};
    Ints goal = top([&](int64_t i) { return -(value(w, c[i]) * near_by[i] * (1 + 1.0f * res[i])); }, std::min(k, count));
    std::vector<float> rich;
    for (int64_t i = 0; i < n; i++)
        if (std::find(goal.begin(), goal.end(), c[i]) != goal.end()) rich.push_back(res[i]);
    return {np_sum(rich) > 0.8f ? "資源" : "国境", goal};
}
