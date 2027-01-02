// 街道: 国が都と町を結ぶ道を造り、手入れをし、国が滅びると荒れる。
//
// 道は、となり合うマスの組（W.EI, W.EJ）ごとに、手入れの具合 q（0〜1）で持つ。0 は道がない。
//   造る      5年ごとに、都から国の中の全部のマスへの一番早い道を求め、大きな町、遠い地方、交易の相手へ続く所から、国庫の余りで造る
//   手入れ    毎年、使っている道に費用を払う。払えない国、内乱の国、国のない土地の道は、少しずつ荒れる。戦場になった所は早く荒れる
//   効き目    税の集まりやすさ、治められる距離、兵の届く距離、行軍、補給、町の交易（それぞれの計算が、ここの値を読む）
// 道のない所の計算は、道を入れる前と同じになる（roads_ease と roads_hub と roads_fast は、道があるときだけ1や0から動く）。
//
// 目安にした数字: 街道の密度は、ローマ帝国の幹線 約8万km（Dalgaard et al. 2022、ORBIS も約8万5千km）。領土を約500万km2とすると、1マス（約1.2万km2）あたり約200km。
// 費用、荒れる速さ、速くなる割合は、ここで決めた値（出典なし）。
#include <map>
#include <numeric>

#include "graph.h"
#include "num.h"
#include "parts.h"

namespace {
// 手入れのよい道で移動の時間が減る割合は roads_gain（begin.cpp）
constexpr double KEEP = 0.03;                     // 1年の手入れの費用（造る費用に対する割合）
constexpr double ROT = 0.008;                     // 手入れをしない道が、1年に荒れる量（約110年で消える）
constexpr double GONE = 0.10;                     // これより荒れたら、道でなくなる
constexpr double GOOD = 0.55, POOR = 0.40;        // 街道とみなす、荒れた道とみなす境目（行き来のたびに変わらないよう、幅を持たせる）
constexpr double LONG = 600;                      // この長さ（km）から、街道が開いたことを年表に書く

bool state_of(const State& w, int64_t o) { return w.is_state(o); }

void spend(State& w, const std::vector<double>& x) {
    for (int64_t s = 0; s < w.S; s++) {
        w.eco_gold[s] = std::max(w.eco_gold[s] - x[s], 0.0);
        w.eco_out[s] += x[s];
    }
}

// 手入れと荒れ
void upkeep(State& w) {
    std::vector<int64_t> e;
    for (int64_t i = 0; i < w.E; i++)
        if (w.roads_q[i] > 0) e.push_back(i);
    if (e.empty()) return;
    std::vector<double> na(w.S), nb(w.S), pay(w.S), due(w.S);
    for (int64_t i : e) {
        double use = w.roads_keep[i] * KEEP * w.roads_cost[i] * 0.5;
        int64_t a = w.own[w.EI[i]], b = w.own[w.EJ[i]];
        if (state_of(w, a)) na[a] += use;
        if (state_of(w, b)) nb[b] += use;
    }
    for (int64_t s = 0; s < w.S; s++) {
        double need = na[s] + nb[s];
        pay[s] = std::min(0.25 * w.eco_gold[s] / std::max(need, 1e-9), 1.0) * (w.civ[s] == 0) * (w.eco_paid[s] > 0.8) * w.alive[s];
        due[s] = pay[s] * need;
    }
    spend(w, due);
    for (int64_t i : e) {
        int64_t I = w.EI[i], J = w.EJ[i], a = w.own[I], b = w.own[J];
        double care = 0.5 * ((state_of(w, a) ? pay[a] : 0) + (state_of(w, b) ? pay[b] : 0)) * w.roads_keep[i];
        float hurt = 0.03f * std::max(std::max(w.eco_dmg[I], w.eco_dmg[J]) - 0.15f, 0.0f);
        double v = w.roads_q[i] + 0.04 * care - ROT * (1 - care) - hurt;
        w.roads_q[i] = v < GONE ? 0 : std::min(v, 1.0);
    }
}

// 国 s の都からマス c へ、都のほうから順に道をのばす
struct Plan {
    std::vector<int32_t> up;
    std::vector<int64_t> edge;
    std::vector<double> purse;
};

bool trades(const State& w, int64_t s, int64_t c) {
    for (int k = 0; k < 6; k++) {
        int64_t j = w.nb[c * 6 + k];
        if (j < 0) continue;
        int64_t o = w.own[j];
        if (state_of(w, o) && o != s && w.wars_trd[s * w.S + o] > 0.5f) return true;
    }
    return false;
}

void build(State& w, Plan& p, int64_t s, int64_t c, int64_t y) {
    if (!w.roads_work.has(s) || w.roads_work.find(s)->cell != c) w.roads_work[s] = {w.made[s], c, y, 0.0};
    Work& j = w.roads_work[s];
    std::vector<int64_t> path;
    for (int64_t i = c; p.up[i] >= 0; i = p.up[i]) path.push_back(p.edge[i]);
    for (size_t k = path.size(); k--;) {
        int64_t e = path[k];
        double& q = w.roads_q[e];
        if (q >= 0.9) continue;
        double v = w.roads_cost[e] * (1 - q);
        if (p.purse[s] < v && w.roads_rng.random() >= p.purse[s] / v) {       // お金の足りない区間は、足りる割合だけ造れたことにする
            p.purse[s] = 0;
            return;
        }
        p.purse[s] = std::max(p.purse[s] - v, 0.0);
        j.built += w.roads_len[e] * (q < GOOD);
        q = 1, w.roads_keep[e] = true;
    }
    Work done = j;
    w.roads_work.erase(s);
    std::vector<double> len;
    for (int64_t e : path) len.push_back(w.roads_len[e]);
    double km = np_sum(len);
    if (km >= LONG && done.built >= 0.5 * km) {
        double far = w.dist[c] * w.rough[c] / std::max(w.reach[s], 1.0);
        double why = far > 1 ? 0 : trades(w, s, c) ? 1 : 2;
        w.later(s, ACT_road, {(double)s, (double)c, km, (double)(y - done.since), why});
    }
}

// 国ごとに、都からの一番早い道の木を求め、使う道を決め、余ったお金で道をのばす
void plan(State& w, int64_t y) {
    const int64_t K = w.K, S = w.S, E = w.E;
    double* q = w.roads_q;
    std::vector<int64_t> e, caps;
    std::vector<int32_t> a, b;
    bool any = false;
    for (int64_t i = 0; i < E; i++)
        if (state_of(w, w.own[w.EI[i]]) && w.own[w.EI[i]] == w.own[w.EJ[i]]) {
            e.push_back(i), a.push_back(w.EI[i]), b.push_back(w.EJ[i]);
            any |= q[i] > 0;
        }
    for (int64_t s = 0; s < S; s++)
        if (w.alive[s]) caps.push_back(w.cap[s]);
    std::fill_n(w.roads_keep, E, false);
    std::fill_n(w.roads_of, K, -1);
    if (e.empty() || caps.empty()) return;

    Graph net(K, a, b);
    std::vector<double> t(e.size()), t0(e.size());
    for (size_t i = 0; i < e.size(); i++) t0[i] = w.roads_time[e[i]], t[i] = t0[i] * (1 - w.roads_gain * q[e[i]]);
    Paths now = shortest(net, t, caps), bare = any ? shortest(net, t0, caps) : now;
    const auto &D = now.d, &D0 = bare.d;

    Plan p{now.up, std::vector<int64_t>(K, -1), std::vector<double>(S)};
    std::vector<int64_t> k;                                         // 都でない、都と地続きのマス
    std::fill_n(w.roads_ease, K, 1.0);
    for (int64_t c = 0; c < K; c++) {
        int64_t s = w.own[c];
        if (!std::isfinite(D[c]) || !state_of(w, s)) continue;
        w.roads_ease[c] = D0[c] > 0 ? D[c] / std::max(D0[c], 1e-9) : 1;
        w.roads_of[c] = s, w.roads_made[c] = w.made[s];
        if (p.up[c] < 0) continue;
        k.push_back(c);
        for (int i = 0; i < 6; i++)
            if (w.nb[c * 6 + i] == p.up[c]) p.edge[c] = w.roads_eid[c * 6 + i];
        w.roads_keep[p.edge[c]] = q[p.edge[c]] > 0;
    }

    // 人の多い所、遠い地方、交易の相手へ続く所ほど、道を造る値打ちがある
    std::vector<double> worth(K);
    for (int64_t c = 0; c < K; c++) {
        worth[c] = w.eco_town[c] + 0.01 * w.eco_N[c];
        if (w.own[c] < S) worth[c] *= 1 + std::min(w.dist[c] * w.rough[c] / w.reach[std::max(w.own[c], 0)], 2.0);
    }
    std::map<std::pair<int64_t, int64_t>, std::pair<double, int64_t>> gate;      // 国の組ごとの、一番近い国境の道
    for (int64_t i = 0; i < E; i++) {
        int64_t I = w.EI[i], J = w.EJ[i], s = w.own[I], r = w.own[J];
        if (!state_of(w, s) || !state_of(w, r) || s == r || !(w.wars_trd[s * S + r] > 0.5f) || !std::isfinite(D[I] + D[J])) continue;
        double d = D[I] + D[J] + w.roads_time[i] * (1 - w.roads_gain * q[i]);
        auto [it, fresh] = gate.try_emplace(std::minmax(s, r), d, i);
        if (!fresh && d < it->second.first) it->second = {d, i};
    }
    std::vector<int64_t> x;
    for (auto& [key, v] : gate) x.push_back(v.second);
    for (int64_t i : x) worth[w.EI[i]] += 0.2 * w.eco_town[w.cap[w.own[w.EJ[i]]]];
    for (int64_t i : x) worth[w.EJ[i]] += 0.2 * w.eco_town[w.cap[w.own[w.EI[i]]]];
    for (int64_t i : x) w.roads_keep[i] = q[i] > 0;

    // 使えるお金（5年ぶん）
    for (int64_t s = 0; s < S; s++) {
        double gold = w.eco_gold[s], rev = w.eco_rev[s];
        if (w.alive[s] && w.civ[s] == 0 && w.hold[s] >= 10 && w.n[s] >= 4 && w.eco_paid[s] > 0.9 && gold > 0.5 * rev)
            p.purse[s] = std::min(5 * w.roads_share * rev * (0.25 + 0.75 * w.bur[s]) * std::exp(0.15f * w.rulers_eff[s * 6]) * (w.atwar[s] ? 0.5 : 1.0), 0.4 * gold);
    }
    std::vector<double> full = p.purse;
    w.roads_work.keep([&](int64_t s, const Work& j) { return w.made[s] == j.made && w.alive[s] && w.own[j.cell] == s && y - j.since <= 60; });
    for (auto& [s, j] : w.roads_work.items) worth[j.cell] *= 3;     // 造りかけの道を先に仕上げる

    std::vector<double> left(K), l2(K);
    std::vector<int32_t> root(K), jump(K), j2(K);
    for (int64_t c = 0; c < K; c++) root[c] = p.up[c] >= 0 ? p.up[c] : (int32_t)c;
    for (int turn = 0; turn < 4; turn++) {
        std::fill(left.begin(), left.end(), 0.0);
        for (int64_t c : k) {
            int64_t i = p.edge[c];
            left[c] = w.roads_cost[i] * (1 - q[i]) * (q[i] < 0.9);
        }
        jump = root;
        for (int r = 0; r < 8; r++) {                               // 都までの、まだ造っていない分の費用
            for (int64_t c = 0; c < K; c++) l2[c] = left[c] + left[jump[c]], j2[c] = jump[jump[c]];
            left.swap(l2), jump.swap(j2);
        }
        std::vector<std::pair<double, int64_t>> best(S, {0.0, -1});
        bool some = false;
        for (int64_t c : k) {
            int64_t s = w.own[c];
            if (!(left[c] > 0) || !(p.purse[s] > 0) || !(worth[c] > 4000)) continue;
            double v = -worth[c] / (left[c] + 1500);
            if (best[s].second < 0 || v < best[s].first) best[s] = {v, c}, some = true;
        }
        if (!some) break;
        for (int64_t s = 0; s < S; s++)
            if (best[s].second >= 0) build(w, p, s, best[s].second, y);
    }
    std::vector<int64_t> open;
    for (int64_t i : x)
        if (q[i] < 0.9) open.push_back(i);
    for (int64_t i : open) {                                        // 両側の国の道が国境に届いたら、つなぐ
        int64_t I = w.EI[i], J = w.EJ[i], s = w.own[I], r = w.own[J];
        double v = 0.5 * w.roads_cost[i];
        if (left[I] + left[J] <= 0 && p.purse[s] >= v && p.purse[r] >= v) {
            p.purse[s] -= v, p.purse[r] -= v;
            q[i] = 1, w.roads_keep[i] = true;
        }
    }
    for (int64_t s = 0; s < S; s++) full[s] -= std::max(p.purse[s], 0.0);
    spend(w, full);
}

// 段階の変わった道を記録し、ほかの計算が読む値を作り直す
void note(State& w, int64_t y) {
    std::fill_n(w.roads_hub, w.K, 0.0);
    std::vector<double> a(w.S), b(w.S), good, poor;
    auto& [edge, level] = w.roads_log.data;
    size_t old_log = edge.size();
    for (int64_t i = 0; i < w.E; i++) {
        double q = w.roads_q[i];
        int8_t old = w.roads_level[i], v = q <= 0 ? 0 : q >= GOOD ? 2 : q < POOR ? 1 : std::max<int8_t>(old, 1);
        if (v != old) {
            edge.push_back((int32_t)i), level.push_back(v);
            w.roads_level[i] = v;
        }
        int64_t I = w.EI[i], J = w.EJ[i];
        if (q > 0) w.roads_hub[I] = std::max(w.roads_hub[I], q), w.roads_hub[J] = std::max(w.roads_hub[J], q);
        if (v == 1) poor.push_back(w.roads_len[i]);
        if (v != 2) continue;
        good.push_back(w.roads_len[i]);
        if (state_of(w, w.own[I])) a[w.own[I]] += 0.5 * w.roads_len[i];
        if (state_of(w, w.own[J])) b[w.own[J]] += 0.5 * w.roads_len[i];
    }
    if (edge.size() > old_log) w.roads_log.rows.push_back({y, (int64_t)(edge.size() - old_log)});
    for (int64_t s = 0; s < w.S; s++) w.roads_km[s] = a[s] + b[s];
    if (y % 500) return;
    std::vector<float> area;
    std::vector<double> wt(w.K), ez(w.K);
    for (int64_t c = 0; c < w.K; c++) {
        bool in = state_of(w, w.own[c]);
        if (in) area.push_back(w.area[c]);
        wt[c] = std::max(in * w.eco_N[c], 1e-9);
        ez[c] = (in ? w.roads_ease[c] : 1) * wt[c];
    }
    w.roads_stat.add({y, np_sum(good), np_sum(poor), np_sum(w.roads_km, w.S) / std::max(np_sum(area), 1.0f) * 1000, np_sum(ez) / np_sum(wt)});
}
}  // namespace

void roads::year(State& w, int64_t y) {
    upkeep(w);
    if (y % 5 == 0) plan(w, y);
    note(w, y);
}

// 長い街道が開通した。why: 0 遠い地方、1 交易、2 町
void roads::opened(State& w, int64_t s, int64_t c, double km, int64_t n, int64_t why, int64_t y) {
    static const char* WHY[] = {"遠い地方を治め、兵を送るため", "交易の相手の国へ続く道を開くため", "大きな町から税と荷を運ぶため"};
    nations::event(w, y, "街道", {.a = s, .cell = c, .val = km, .hint = std::string(WHY[why]) + (n ? "。" + std::to_string(n) + "年かけて造った" : "。国庫に余りがあった")});
}
