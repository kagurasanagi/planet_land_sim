// 宗教: 起こり・布教・国教・分派・聖戦のもと。
//
// マスごとに、一番多い宗教を1つだけ持つ（少数派は持たない）。0 は「土地の信仰」（祖先や土地の神々。まとまった教団がない）。
// 3000年前から、文字のある町で新しい教えが起こり、となりの土地・交易の相手・国教を通して広まる。
// 改宗にかかる年数は、国教になった土地でおよそ100〜300年になるように決めた。係数は、すべてここで決めた値（出典なし）。
//
// マスごとの宗教は faith_f、国教は faith_sf（0 は「なし」）。
#include "life.h"
#include "num.h"
#include "text.h"

namespace {
constexpr double EXCL[] = {0.9, 0.35, 0.15};                                // ほかの教えを認めない度合い（唯一の神、多くの神、悟り）
using Reals = std::vector<double>;

Ints count(const State& w) {
    Ints n(CREEDS);
    for (int64_t c = 0; c < w.K; c++) n[w.faith_f[c]]++;
    return n;
}

int64_t found(State& w, int64_t c, int64_t y, int64_t kind, double zeal, int64_t up = -1) {
    int64_t k = w.faith_count++;
    w.faith_kind[k] = kind, w.faith_zeal[k] = zeal, w.faith_excl[k] = EXCL[kind], w.faith_up[k] = up, w.faith_root[k] = up > 0 ? w.faith_root[up] : k;
    w.faith_born[k] = y, w.faith_home[k] = c, w.faith_folk[k] = w.folk_dom[c];
    return k;
}
}  // namespace

void faith::start(State& w, int64_t s, int64_t parent) {
    int64_t k = w.faith_f[w.cap[s]];
    if (parent >= 0 && (w.faith_sf[parent] == k || w.faith_rng.random() < 0.5)) k = w.faith_sf[parent];
    set(w, s, k, w.y);
    w.faith_rift[s] = 0;
}

// 国教を決める
void faith::set(State& w, int64_t s, int64_t k, int64_t y) {
    w.faith_sf[s] = (int16_t)k;
    const int64_t u = w.uid[s];
    auto& log = w.faith_slog;
    if (k || std::any_of(log.end() - std::min<size_t>(log.size(), 400), log.end(), [&](const Three& r) { return r[0] == u; })) log.push_back({u, y, k});
}

// 文字のある大きな町で、教えが起こる。乱れた国で起こりやすい
void faith::rise(State& w, int64_t y) {
    Rng& g = w.faith_rng;
    Reals p(w.K);
    for (int64_t c = 0; c < w.K; c++) {
        double un = w.is_state(w.own[c]) ? w.unrest[w.own[c]] : 0.3;
        p[c] = np_pow(w.eco_town[c], 0.7) * (0.3 + un) * ((w.U[c] & 0b111) > 0) * (w.faith_f[c] > 0 ? 0.35 : 1.0) * (w.own[c] >= 0);
    }
    double all = np_sum(p);
    if (all <= 0) return;
    for (double& x : p) x /= all;
    const int64_t c = g.choice(p), kind = g.choice({0.4, 0.25, 0.35});
    const int64_t k = found(w, c, y, kind, g.uniform(0.5, 1.6));
    w.faith_f[c] = (int16_t)k;
    for (int i = 0; i < 6; i++)
        if (w.nb[c * 6 + i] >= 0) w.faith_f[w.nb[c * 6 + i]] = (int16_t)k;
    const int64_t s = w.is_state(w.own[c]) ? w.own[c] : -1;
    nations::event(w, y, "開教", {.a = s, .cell = c, .val = (double)k, .size = 70});
    if (s >= 0 && (w.cap[s] == c || g.random() < 0.15) && w.n[s] <= 25 && g.random() < 0.5) {      // 教えのもとに、小国がまとまる
        set(w, s, k, y);
        w.leg[s] = std::min(w.leg[s] + 0.2, 0.95);
        w.wars_mom[s] = 1.5;
    }
}

// 大きくなった教えが分かれる
void faith::split(State& w, int64_t y) {
    Rng& g = w.faith_rng;
    const Ints n = count(w);
    const int64_t last = w.faith_count;
    for (int64_t k = 1; k < last; k++) {
        if (n[k] < 250) continue;
        if (w.faith_count >= CREEDS - 1 || y - w.faith_born[k] < 200 || g.random() > 1 - std::exp(-50.0 / 1500 * std::min(n[k] / 700.0, 3.0))) continue;
        Ints s, c, p;
        for (int64_t i = 0; i < w.S; i++)
            if (w.alive[i] && w.faith_sf[i] == k && w.n[i] >= 8) s.push_back(i);
        if (s.size() < 2) continue;
        const double* h = w.pos + w.faith_home[k] * 3;
        Reals d;
        for (int64_t i : s) d.push_back(std::acos(clip(dot3(w.pos + w.cap[i] * 3, h), -1, 1)) + 0.05);
        double all = np_sum(d);
        for (double& x : d) x /= all;
        const int64_t t = s[g.choice(d)];
        for (int64_t i = 0; i < w.K; i++)
            if (w.faith_f[i] == k) c.push_back(i);
        for (int64_t i : c) {
            bool far = dot3(w.pos + i * 3, w.pos + w.cap[t] * 3) > dot3(w.pos + i * 3, h) + 0.01;
            double u = g.random();
            if (far && u < 0.9) p.push_back(i);
        }
        if (p.size() < 25 || p.size() > 0.75 * c.size()) continue;
        const int64_t q = found(w, w.cap[t], y, w.faith_kind[k], clip(w.faith_zeal[k] * g.uniform(0.7, 1.4), 0.4, 1.8), k);
        for (int64_t i : p) w.faith_f[i] = (int16_t)q;
        for (int64_t u : s)
            if (w.faith_f[w.cap[u]] == q && (u == t || g.random() < 0.8)) set(w, u, q, y);
        nations::event(w, y, "分派", {.a = t, .cell = w.cap[t], .val = (double)q, .size = (int64_t)(40 + p.size() / 5.0)});
    }
}

// 5年ぶんの布教
void faith::spread(State& w, int64_t y) {
    Rng& g = w.faith_rng;
    const int64_t K = w.K, S = w.S, N = w.N;
    const int16_t* f = w.faith_f;
    const double *zeal = w.faith_zeal, *excl = w.faith_excl;
    Reals hold(K), own(K);
    Ints sf(K);
    for (int64_t c = 0; c < K; c++) {
        sf[c] = w.is_state(w.own[c]) ? w.faith_sf[w.own[c]] : 0;
        hold[c] = f[c] == 0 ? 1.0 : 0.30 - 0.24 * excl[f[c]];               // いまの教えからの、離れやすさ
        own[c] = sf[c] > 0 && sf[c] == f[c] ? 0.35 : 1.0;                   // 国教の信者は、よその教えに移りにくい
    }
    std::vector<int16_t> now(f, f + K);
    const Ints side = g.permutation(6);                                     // となり3つ。どの向きかは、全部のマスで同じ
    for (int q = 0; q < 3; q++)
        for (int64_t c = 0; c < K; c++) {
            const int64_t b = w.nb[c * 6 + side[q]], k = b >= 0 ? f[b] : 0;
            const bool same = b >= 0 && w.own[b] == w.own[c];
            double p = 0.07 * zeal[k] * hold[c] * own[c] * (same ? 1.0 : 0.45) * (w.is_state(w.own[c]) ? 1.0 : 0.4) * (sf[c] == k ? 1.8 : 1.0) / std::sqrt(std::min(w.walk[c], 4.0)), u = g.random();
            if (k > 0 && k != f[c] && u < p && (w.own[c] >= 0 || w.steppe[c])) now[c] = (int16_t)k;
        }
    for (int64_t c = 0; c < K; c++) {                                       // 国教の布教
        const int64_t s = w.is_state(w.own[c]) ? w.own[c] : 0;
        double p = 0.028 * (0.4 + 1.2 * w.Ub[s]) * (1 - 0.25f * w.rulers_eff[s * 6 + 4]) * (0.5 + excl[sf[c]]) * hold[c], u = g.random();
        if (sf[c] > 0 && f[c] != sf[c] && u < p) now[c] = (int16_t)sf[c];
    }
    // 交易と船
    const size_t pairs = w.wars_pa.size();
    for (int turn = 0; turn < 2; turn++) {
        const auto &A = turn ? w.wars_pb : w.wars_pa, &B = turn ? w.wars_pa : w.wars_pb;
        Ints go;
        for (size_t i = 0; i < pairs; i++) {
            double u = g.random();
            if (w.wars_trd[w.wars_pa[i] * S + w.wars_pb[i]] > 0.5f && w.alive[A[i]] && w.alive[B[i]] && u < 0.012) go.push_back(i);
        }
        for (int64_t i : go) {
            const int64_t a = w.cap[A[i]], b = w.cap[B[i]], k = f[a];
            double u = g.random();
            if (k > 0 && k != f[b] && u < zeal[k] * hold[b] * own[b]) now[b] = (int16_t)k;
        }
    }
    if (N) {
        Ints q(N / 40 + 1);
        for (auto& x : q) x = g.integers(0, N);
        std::erase_if(q, [&](int64_t x) { return !(w.SD[x] < 250 + 0.12 * y); });
        for (int turn = 0; turn < 2; turn++)
            for (int64_t x : q) {
                const int64_t a = turn ? w.SJ[x] : w.SI[x], b = turn ? w.SI[x] : w.SJ[x], k = f[a];
                double u = g.random();
                if (k > 0 && k != f[b] && w.own[b] >= 0 && u < 0.12 * zeal[k] * hold[b] * own[b]) now[b] = (int16_t)k;
            }
    }
    std::copy(now.begin(), now.end(), w.faith_f);
}

// 国教を立てる、替える。食い違いの大きさを数える
void faith::states(State& w, int64_t y) {
    Rng& g = w.faith_rng;
    const int64_t S = w.S;
    Ints cs, os, due, top(S);
    for (size_t i = 0; i < w.cs.size(); i++)
        if (w.own[w.cs[i]] == w.os[i]) cs.push_back(w.cs[i]), os.push_back(w.os[i]);
    for (int64_t s = 0; s < S; s++)
        if (w.alive[s] && w.n[s] >= 2 && (w.hand[s] > w.now() - 1 || (w.uid[s] + y) % 10 == 0)) due.push_back(s);
    if (!due.empty()) {
        Reals share(S * CREEDS);
        for (size_t i = 0; i < cs.size(); i++) share[os[i] * CREEDS + w.faith_f[cs[i]]] += w.eco_N[cs[i]];
        for (int64_t s = 0; s < S; s++) {
            double *r = &share[s * CREEDS], all = std::max(np_sum(r, CREEDS), 1.0);
            for (int k = 0; k < CREEDS; k++) r[k] /= all;
            top[s] = std::max_element(r + 1, r + CREEDS) - r;
        }
        std::erase_if(due, [&](int64_t s) { return top[s] == w.faith_sf[s] || !(share[s * CREEDS + top[s]] > 0.25); });
        for (int64_t s : due) {
            const int64_t t = top[s], now = w.faith_sf[s];
            const double x = share[s * CREEDS + t];
            const bool heir = w.hand[s] > w.now() - 1;
            bool pal = false;
            double p;
            if (!now) {
                for (int64_t q = 0; q < S; q++) pal |= w.wars_ally[s * S + q] && w.faith_sf[q] == t;
                pal |= w.wars_lord[s] >= 0 && w.faith_sf[w.wars_lord[s]] == t;
                p = 0.10 * (1 + 2 * heir + pal) * std::min(x / 0.4, 2.0) * (w.faith_f[w.cap[s]] == t ? 1.5 : 0.6);
            } else
                p = 0.35 * (x > 0.5) * heir * (1.3 - w.faith_excl[now]);
            if (!(g.random() < p)) continue;
            std::string hint = "国民の" + percent(x) + "が信じ";
            if (now)
                hint += "、君主の代替わりを機に改めた";
            else
                hint += std::string("ていた") + (heir ? "。君主の代替わり" : "") + (pal ? "。同盟国や宗主国と同じ教え" : "");
            set(w, s, t, y);
            w.leg[s] = std::min(w.leg[s] + 0.05, 0.95);
            if (w.n[s] >= 8) nations::event(w, y, "国教", {.a = s, .cell = w.cap[s], .val = (double)t, .hint = hint});
        }
    }
    std::fill_n(w.faith_odd, w.K, 0.0f);
    std::fill_n(w.faith_rift, S, 0.0);
    for (size_t i = 0; i < cs.size(); i++) {
        const int64_t c = cs[i], s = os[i], x = w.faith_sf[s], f = w.faith_f[c];
        double v = std::max(w.faith_excl[x], w.faith_excl[f] * 0.7) * (f != x) * (x > 0) * (f == 0 ? 0.35 : 1.0);
        v = v * (w.faith_root[f] == w.faith_root[x] ? 0.7 : 1.0) * std::clamp(1 - 0.25f * w.rulers_eff[s * 6 + 4], 0.4f, 1.6f);
        w.faith_odd[c] = (float)v;
        w.faith_rift[s] += w.eco_N[c] * v;
    }
    for (int64_t s = 0; s < S; s++) w.faith_rift[s] /= std::max(w.pop_[s], 1.0);
}

void faith::year(State& w, int64_t y) {
    if (w.start - y > 3000) return;
    if (w.faith_count < CREEDS - 20 && w.faith_rng.random() < 1.0 / 330) rise(w, y);
    if (w.faith_count == 1) return;
    if (y % 50 == 0) split(w, y);
    if (y % 5 == 0) spread(w, y);
    states(w, y);
    if (y % 5) return;
    auto& [cell, creed] = w.faith_log.data;
    size_t old = cell.size();
    for (int64_t c = 0; c < w.K; c++)
        if (w.faith_f[c] != w.faith_was[c]) cell.push_back((int32_t)w.cell[c]), creed.push_back(w.faith_was[c] = w.faith_f[c]);
    if (cell.size() > old) w.faith_log.rows.push_back({y, (int64_t)(cell.size() - old)});
    const Ints n = count(w);
    for (int64_t k = 1; k < w.faith_count; k++)
        if (!n[k] && !w.faith_dead[k]) w.faith_dead[k] = y;
}
