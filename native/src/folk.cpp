// 民族: マスごとの割合、同化、移住、大移動、分岐、民族意識。
//
// マスごとに「民族の番号と人口の割合」を4枠で持つ。征服の入植・難民・大移動は、どれも add() 1つで書く。
// 民族は言語を1つ持つ（言葉だけ替わることもある）。言語は系統樹の節 tongue で表す。
//
// 言語の交替にかかる年数は、ガリア（征服から約500年）とエジプト（約300〜400年）を目安にした。
// 近い所への移住 0.3%/年 は、Pinhasi et al. 2005 の移動度（1世代 900〜2200 km²）から。ほかの係数は、ここで決めた値。
//
// 民族の番号は folk_E、割合は folk_X。割合は32ビットの小数なので、式のどこで丸まるかが答えに効く。
#include <map>

#include "graph.h"
#include "life.h"
#include "num.h"
#include "text.h"

namespace {
using Reals = std::vector<double>;

int argmax4(const float* x) { return (int)(std::max_element(x, x + 4) - x); }
void find_dom(State& w) {
    for (int64_t c = 0; c < w.K; c++) w.folk_dom[c] = w.folk_E[c * 4 + argmax4(w.folk_X + c * 4)];
}
double apart(const State& w, int64_t a, int64_t b) {                        // 球の中を通る、まっすぐな距離
    double x = w.pos[a * 3] - w.pos[b * 3], y = w.pos[a * 3 + 1] - w.pos[b * 3 + 1], z = w.pos[a * 3 + 2] - w.pos[b * 3 + 2];
    return std::sqrt(x * x + y * y + z * z);
}

// 新しい民族。親の言葉から枝分かれする
int64_t sprout(State& w, int64_t up, int64_t y) {
    int64_t k = w.folk_count;
    if (k >= FOLKS - 1) return up;
    w.folk_count++;
    w.folk_par_.push_back(w.folk_tongue[up]);
    w.folk_age_.push_back((double)(w.start - y));
    w.folk_tongue[k] = (int32_t)w.folk_par_.size() - 1, w.folk_up[k] = (int32_t)up, w.folk_born[k] = (int32_t)y, w.folk_root[k] = w.folk_root[up];
    w.folk_ident[k] = w.folk_ident[up], w.folk_prest[k] = w.folk_prest[up], w.folk_rider[k] = w.folk_rider[up];
    return k;
}

// 草原のつながり（マス60以上）。広いものは、広さに応じて何度も入れる
std::vector<Ints> belts(const State& w) {
    std::vector<int32_t> a, b, comp;
    for (int64_t c = 0; c < w.K; c++)
        for (int i = 0; i < 6; i++) {
            int64_t j = w.nb[c * 6 + i];
            if (j > c && w.steppe[c] && w.steppe[j]) a.push_back((int32_t)c), b.push_back((int32_t)j);
        }
    components(Graph(w.K, a, b), comp);
    std::map<int32_t, Ints> part;
    for (int64_t c = 0; c < w.K; c++)
        if (w.steppe[c]) part[comp[c]].push_back(c);
    std::vector<Ints> r;
    for (auto& [l, p] : part)
        if (p.size() >= 60) r.insert(r.end(), std::max<int64_t>(1, (int64_t)std::nearbyint(p.size() / 350.0)), p);
    return r;
}

// マス top からの道のり km。6500 km より遠い所は無限大
Reals ride(const State& w, int64_t top) {
    std::vector<int32_t> a, b;
    Reals len;
    for (int64_t c = 0; c < w.K; c++)
        for (int i = 0; i < 6; i++) {
            int64_t j = w.nb[c * 6 + i];
            if (j > c) a.push_back((int32_t)c), b.push_back((int32_t)j), len.push_back(0.5 * (w.walk[c] + w.walk[j]) * 120);
        }
    Reals d = shortest(Graph(w.K, a, b), len, {top}).d;
    for (double& x : d)
        if (x > 6500) x = std::numeric_limits<double>::infinity();
    return d;
}

// 農耕が届いた土地: 農耕民が移り住む
void settle(State& w, int64_t y) {
    const int64_t bp = w.start - y;
    if (!y || w.qat <= 0) return;
    Ints c, j;
    Reals m;
    for (int64_t i = 0; i < w.K; i++) {
        if (!w.ok[i] || !(w.farm[i] < bp + 1) || !(w.farm[i] >= bp)) continue;
        double best = -2, v = w.crop[i] / (w.crop[i] + 0.12f) * w.folk_rng.uniform(0.5, 1.0);
        int64_t from = -1;
        for (int k = 0; k < 6; k++) {
            int64_t q = w.nb[i * 6 + k];
            double f = q >= 0 ? w.farm[q] : -1;
            if (f > best) best = f, from = q;
        }
        if (from >= 0 && best > w.farm[i]) c.push_back(i), j.push_back(from), m.push_back(clip(v, 0, 0.95));
    }
    folk::blend(w, c, j, m);
    for (size_t i = 0; i < c.size(); i++) w.folk_rep[c[i]] = (float)(w.folk_rep[c[i]] + m[i]);
}

// ふだんの移住
void move(State& w) {
    Ints all, c, j;
    Reals m;
    for (int64_t i = 0; i < w.K; i++)
        if (w.folk_rng.random() < 0.10) all.push_back(i);
    for (int64_t i : all) {
        int64_t k = w.nb[i * 6 + w.folk_rng.integers(0, 6)];
        if (k < 0) continue;
        c.push_back(i), j.push_back(k);
        m.push_back(0.03 * (w.folk_dom[i] != w.folk_dom[k] ? 0.3 : 1) * (w.own[i] != w.own[k] ? 0.5 : 1) / std::min(w.walk[i], 4.0) * std::min(w.eco_N[k] / std::max(w.eco_N[i], 1.0), 2.0));
    }
    folk::blend(w, c, j, m);
}

// 同化: 5組に分けて、1年に1組
void melt(State& w, int64_t y) {
    for (int64_t c = 0; c < w.K; c++) {
        if (w.folk_group[c] != y % 5) continue;
        const int64_t s = w.own[c], rul = w.is_state(s) ? w.rul[s] : -2;
        const bool st = w.is_state(s);
        double I = st ? clip(2.0 * w.Ub[s] * (1 - 0.25f * w.rulers_eff[s * 6 + 4]) * std::min((y - w.born[s]) / 60.0 + 0.3, 1.0), 0, 1) : 0;
        float* X = w.folk_X + c * 4;
        const int32_t* E = w.folk_E + c * 4;
        double v[4], p[4], x[4];
        for (int k = 0; k < 4; k++) {
            float a = 0.6f * X[k] + 0.6f * (w.folk_prest[std::max(E[k], 0)] - 0.5f);
            v[k] = E[k] >= 0 ? a + 2.4 * I * (E[k] == rul) : 0;
            p[k] = v[k] * X[k];
        }
        double mean = np_sum(p, 4);
        for (int k = 0; k < 4; k++) {
            int64_t e = std::max(E[k], 0);
            double kin = st ? folk::near(w, e, std::max<int64_t>(rul, 0)) : 0, near = kin >= 0.8 ? 1.8 : kin >= 0.5 ? 1.2 : 0.8;
            float keep = (1 - 0.5f * w.folk_ident[e]) * (1 - 0.35f * w.faith_odd[c]);      // 教えが違う民は、同化しにくい
            double d = 0.010 * 5 * (st ? 1 : 0.4) * near * (v[k] - mean);
            x[k] = X[k] * std::exp(d < 0 ? d * keep : d);
            if (x[k] < 0.004) x[k] = 0;
        }
        double all = np_sum(x, 4);
        for (int k = 0; k < 4; k++) X[k] = (float)(x[k] / all);
    }
}

// 大移動1つ。p: 草原のマス
void invade(State& w, int64_t y, const Ints& p, double weak) {
    Rng& g = w.folk_rng;
    const int64_t K = w.K, top = p[g.integers(p.size())], e = w.folk_dom[top];
    double* N = w.eco_N;
    Reals v;
    for (int64_t c : p) v.push_back(N[c]);
    double H = np_sum(v) * g.uniform(0.2, 0.5) * (1 + (w.M[top] > 0));
    H = clip(H, 4e4, 3e5);
    Reals d = ride(w, top), sc(K);
    for (int64_t c = 0; c < K; c++) {
        if (!std::isfinite(d[c]) || !w.ok[c] || w.own[c] < 0) continue;
        double guard = w.is_state(w.own[c]) ? w.wars_P[w.own[c]] : 0;
        sc[c] = N[c] * std::exp(-d[c] / 1500) / (1 + guard / 15) * std::exp(-0.8f * w.def_[c]);
    }
    if (*std::max_element(sc.begin(), sc.end()) <= 0) return;
    Ints k = np_argsort(K, [&](int64_t c) { return -sc[c]; });
    k.resize(std::min<size_t>(k.size(), 40));
    Reals q, people;
    for (int64_t c : k) q.push_back(sc[c]), people.push_back(N[c]);
    double all = np_sum(q);
    for (double& x : q) x /= all;
    const int64_t t = k[g.choice(q)];
    const int64_t n = (int64_t)clip(H / (0.25 * np_median(people)), 4, 24);

    Ints near, c, hit, win;
    Reals dd;
    for (int64_t i = 0; i < K; i++)
        if (apart(w, i, t) < 0.16 && w.ok[i] && w.own[i] >= 0) near.push_back(i), dd.push_back(apart(w, i, t) * w.rough[i]);
    for (int64_t i : np_argsort(near.size(), [&](int64_t i) { return dd[i]; })) {
        if ((int64_t)c.size() >= n) break;
        c.push_back(near[i]);
        if (w.is_state(w.own[near[i]])) hit.push_back(w.own[near[i]]);
    }
    w.folk_rider[e] = true;
    w.folk_ident[e] = std::max(w.folk_ident[e], 0.7f);
    std::sort(hit.begin(), hit.end());
    hit.erase(std::unique(hit.begin(), hit.end()), hit.end());
    auto has = [](const Ints& v, int64_t x) { return std::find(v.begin(), v.end(), x) != v.end(); };
    for (int64_t s : hit) {                                                 // 守る国が勝てば、追い返される
        double r = H / 1000 * 0.12 * 2.0 / std::max(w.wars_P[s] * 1.0 + 0.5, 0.5) * std::exp(g.normal(0, 0.5));
        if (g.random() < r / (1 + r)) win.push_back(s);
    }
    std::erase_if(c, [&](int64_t i) { return w.own[i] < w.S && !has(win, w.own[i]); });
    std::string hint = "草原の民がまとまって攻め込んだ" + (weak > 0.1 ? "。農耕の国々が乱れていた（不穏な国 " + percent(weak) + "）" : "") + "。時期は乱数";
    nations::event(w, y, "侵入", {.b = hit.empty() ? -1 : hit[0], .cell = t, .val = (double)e, .size = 20 + n * 3, .hint = hint});
    if (c.size() < 4) return;
    for (int64_t i : c) {
        double m = clip(H / (double)c.size() / std::max(N[i], 1.0), 0.05, 0.25);
        folk::add(w, i, e, (float)m);
        w.folk_rep[i] = (float)(w.folk_rep[i] + m);
    }
    for (int64_t i : c) {
        w.M[i] |= (uint16_t)g.integers(0, 1024);
        w.eco_dmg[i] = std::min(w.eco_dmg[i] + 0.3f, 0.8f);
        N[i] *= 0.92;
    }
    int64_t size = 0;
    Ints before, whole;
    for (int64_t s : win) size = std::max(size, w.n[s]), before.push_back(w.uid[s]);
    for (int64_t s : win)
        if (has(c, w.cap[s]) && g.random() < 0.5 && w.n[s] >= 8) whole.push_back(s);
    const int64_t s = nations::create(w, c, y, {.form = KHAN, .how = 0, .rul = e, .leg = 0.6});
    if (s < 0) return;
    for (size_t i = 0; i < win.size(); i++) {
        int64_t o = win[i];
        if (w.alive[o] && w.uid[o] == before[i] && w.n[o] <= 0)
            nations::kill(w, o, y, s);
        else if (w.alive[o] && w.own[w.cap[o]] != o) {
            if (has(whole, o))                                              // 都を奪い、国ごと受けつぐ（征服王朝）
                nations::transfer(w, nations::cells_of(w, o), s, y);
            else {
                w.leg[o] = std::max(w.leg[o] - 0.2, 0.05);
                nations::move_capital(w, o, y, NONE);
            }
        }
    }
    if (!w.alive[s]) return;
    if (w.faith_sf[s] != w.faith_f[top]) faith::set(w, s, w.faith_f[top], y);      // もとの土地の教えを持ちこむ
    w.wars_men[s] = H * 0.2;
    nations::event(w, y, "大移動", {.a = s, .cell = t, .val = (double)e, .size = 40 + n * 4 + size, .hint = hint});
}
}  // namespace

// 言語の系統樹の、一番上の節
void folk::roots(State& w) {
    const Ints& p = w.folk_par_;
    Ints r(p.size());
    for (size_t i = 0; i < r.size(); i++) r[i] = i;
    for (int turn = 0; turn < 60; turn++) {
        bool same = true;
        for (int64_t& x : r)
            if (p[x] >= 0 && p[x] != x) x = p[x], same = false;
        if (same) break;
    }
    for (int64_t k = 0; k < w.folk_count; k++) w.folk_root[k] = (int32_t)r[w.folk_tongue[k] < 0 ? r.size() + w.folk_tongue[k] : w.folk_tongue[k]];
    w.folk_node_root = std::move(r);
}

// マス c に、民族 e を割合 m だけ加える
void folk::add(State& w, int64_t c, int64_t e, float m) {
    int32_t* E = w.folk_E + c * 4;
    float* X = w.folk_X + c * 4;
    int k = (int)(std::find(E, E + 4, e) - E);
    for (int i = 0; i < 4; i++) X[i] *= 1 - m;
    if (k == 4) {                                                           // 枠がなければ、一番少ない民族の枠を空け、その分を一番多い民族に足す
        k = (int)(std::min_element(X, X + 4) - X);
        int big = argmax4(X);
        if (big == k) big = (big + 1) % 4;
        X[big] += X[k];
        X[k] = 0, E[k] = (int32_t)e;
    }
    X[k] += m;
}

// となり j の民族の構成を、割合 m だけ c に混ぜる。同じ c が2つあれば、先のものだけを使う
void folk::blend(State& w, const Ints& c, const Ints& j, const std::vector<double>& m) {
    struct One {
        int64_t c;
        double m;
        int32_t E[4];
        float X[4];
    };
    std::vector<One> all;
    std::vector<uint8_t> seen(w.K);
    auto pure = [&](int64_t i) { return !(*std::max_element(w.folk_X + i * 4, w.folk_X + i * 4 + 4) < 0.97f); };
    for (size_t i = 0; i < c.size(); i++) {                                 // 混ぜる前の、となりの構成を写しておく
        if (seen[c[i]]) continue;
        seen[c[i]] = true;
        if (w.folk_dom[c[i]] == w.folk_dom[j[i]] && pure(c[i]) && pure(j[i])) continue;
        One o{c[i], m[i]};
        std::copy_n(w.folk_E + j[i] * 4, 4, o.E), std::copy_n(w.folk_X + j[i] * 4, 4, o.X);
        all.push_back(o);
    }
    for (const One& o : all) {
        float before = 0;
        for (int q = 0; q < 4; q++) {
            if (o.X[q] > 0.03f && o.E[q] >= 0) add(w, o.c, o.E[q], (float)clip(o.m * o.X[q] / std::max(1 - o.m * before, 0.05), 0, 1));
            before += o.X[q];
        }
    }
}

// 征服した側の民が入り、負けた側の一部が、となりの自分たちの土地へ逃げる
void folk::conquered(State& w, const Ints& c, int64_t to, const Ints&, int64_t, bool war) {
    Rng& g = w.folk_rng;
    const int64_t r = w.rul[to];
    if (r < 0 || c.empty()) return;
    for (int64_t i : c) add(w, i, r, war ? 0.02f : 0.01f), w.folk_rep[i] += 0.02f;
    if (!war) return;
    Ints k;
    for (int64_t i : c) {
        double u = g.random();
        if (w.folk_dom[i] != r && u < 0.5) k.push_back(i);
    }
    std::map<int64_t, int64_t> flee;                                        // 逃げる先 → もとのマス。小さい順。先が同じなら、初めのものだけ
    for (int64_t i : k) {
        int64_t j = w.nb[i * 6 + g.integers(0, 6)];
        if (j >= 0 && w.own[j] != to) flee.try_emplace(j, i);
    }
    for (auto [j, i] : flee) {
        double f = (w.rulers_eff[to * 6 + 4] < -1 ? 0.10 : 0.03) * w.eco_N[i];
        add(w, j, w.folk_dom[i], (float)std::min(f / std::max(w.eco_N[j] + f, 1.0), 0.2));
    }
}

// 多数派か、その言葉が替わったマスを記録する
void folk::majority(State& w, int64_t y) {
    auto& [cell, dom, tongue, rep, wri] = w.folk_log.data;
    size_t old = cell.size();
    for (int64_t c = 0; c < w.K; c++) {
        int32_t e = w.folk_dom[c], t = w.folk_tongue[e < 0 ? FOLKS + e : e];
        if (e == w.folk_was[c] && t == w.folk_wast[c]) continue;
        cell.push_back((int32_t)w.cell[c]), dom.push_back(e), tongue.push_back(t), rep.push_back(std::clamp(w.folk_rep[c], 0.0f, 1.0f));
        wri.push_back((float)(w.is_state(w.own[c]) ? w.wri[w.own[c]] : 0.05));
        w.folk_was[c] = e, w.folk_wast[c] = t, w.folk_rep[c] = 0;
    }
    if (cell.size() > old) w.folk_log.rows.push_back({y, (int64_t)(cell.size() - old)});
}

// 民族意識と威信
void folk::feel(State& w, int64_t y) {
    const int64_t n = w.folk_count;
    std::vector<uint8_t> own(n);
    Reals under(n), tot(n), ub(n);
    for (int64_t s = 0; s < w.S; s++) {
        int64_t r = w.rul[s];
        if (!w.alive[s] || w.n[s] < 3 || r < 0) continue;
        own[r] = true;
        ub[r] = std::max(ub[r], w.Ub[s] * std::min(w.n[s] / 20.0, 1.0));
    }
    for (size_t i = 0; i < w.cs.size(); i++) {
        int64_t c = w.cs[i], e = w.folk_dom[c];
        under[e] += w.eco_N[c] * (near(w, e, w.rul[w.os[i]]) < 0.5);
    }
    for (int64_t c = 0; c < w.K; c++) tot[w.folk_dom[c]] += w.eco_N[c];
    for (int64_t k = 0; k < n; k++) {
        float i = w.folk_ident[k], &prest = w.folk_prest[k];
        double f = under[k] / std::max(tot[k], 1.0);
        w.folk_ident[k] = (float)clip(i + 10 * (0.004f * (1 - i) * own[k] + 0.006f * (1 - i) * f - 0.003f * i), 0.05, 1);
        prest = (float)(0.9f * prest + 0.1 * (0.4 + 0.5 * ub[k] + 0.1 * w.folk_rider[k]));
        if (tot[k] > 0)
            w.folk_dead[k] = 0;
        else if (!w.folk_dead[k])
            w.folk_dead[k] = (int32_t)std::max<int64_t>(y, 1);
    }
    w.folk_size = std::move(tot);
}

// 離れて暮らすうちに、民族が分かれる。1つの国にまとまっている所は分かれにくい
void folk::branch(State& w, int64_t y) {
    Rng& g = w.folk_rng;
    std::vector<Ints> lands(w.folk_count);
    for (int64_t c = 0; c < w.K; c++) lands[w.folk_dom[c]].push_back(c);
    auto state = [&](int64_t c) { return w.is_state(w.own[c]) ? w.own[c] : -1; };
    for (int64_t e = 0; e < (int64_t)lands.size(); e++) {
        const Ints& c = lands[e];
        const int64_t m = c.size();
        if (m < 12) continue;
        Ints count(w.S);
        for (int64_t i : c)
            if (state(i) >= 0) count[state(i)]++;
        double H = (double)*std::max_element(count.begin(), count.end()) / m;
        if (g.random() > 1 - std::exp(-50.0 / 1500 * std::min(m / 30.0, 4.0) * (1 - 0.7 * H))) continue;
        const int64_t k = (int64_t)clip(std::nearbyint(m / 25.0), 2, 5);
        auto gap = [&](int64_t a, int64_t b) { return apart(w, a, b) + 0.06 * (state(a) != state(b)); };
        Ints s{c[g.integers(m)]};
        Reals d(m);
        for (int64_t i = 0; i < m; i++) d[i] = gap(c[i], s[0]);
        while ((int64_t)s.size() < k) {
            s.push_back(c[std::max_element(d.begin(), d.end()) - d.begin()]);
            for (int64_t i = 0; i < m; i++) d[i] = std::min(d[i], gap(c[i], s.back()));
        }
        std::vector<Ints> part(k);
        Reals people(k);
        for (int64_t i : c) {
            double best = 0;
            int64_t lab = -1;
            for (int64_t q = 0; q < k; q++) {
                double v = gap(i, s[q]) + g.normal(0, 0.006);
                if (lab < 0 || v < best) best = v, lab = q;
            }
            part[lab].push_back(i), people[lab] += w.eco_N[i];
        }
        const int64_t big = std::max_element(people.begin(), people.end()) - people.begin();
        bool made = false;
        for (int64_t q = 0; q < k; q++) {
            const Ints& p = part[q];
            if (q == big || p.size() < 4) continue;
            const int64_t f = sprout(w, e, y);
            made = true;
            for (int64_t i : p)
                for (int r = 0; r < 4; r++)
                    if (w.folk_E[i * 4 + r] == e) w.folk_E[i * 4 + r] = (int32_t)f;
            for (int64_t i : p) {                                           // その国の主な民族も、新しい名で呼ばれる
                int64_t t = state(i);
                if (t >= 0 && w.rul[t] == e && near(w, e, f) > 0 && std::find(p.begin(), p.end(), w.cap[t]) != p.end()) w.rul[t] = f;
            }
        }
        if (made) nations::event(w, y, "民族分岐", {.cell = c[0], .val = (double)e, .size = m});
    }
    find_dom(w);
    majority(w, y);
    roots(w);
}

// 少数の支配者が、土地の言葉に替わる（満洲人やフランク人のように）
void folk::court(State& w, int64_t y) {
    Ints a, m;
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s] && w.n[s] >= 3 && y - w.born[s] > 100 && w.folk_dom[w.cap[s]] != w.rul[s] && w.foreign[s] > 0.88) a.push_back(s);
    std::erase_if(a, [&](int64_t s) { return !(w.folk_rng.random() < 0.005 * (1.5 - clip(w.Ub[s], 0, 1))); });
    for (int64_t s : a) m.push_back(w.folk_dom[w.cap[s]]);
    for (size_t i = 0; i < a.size(); i++) {
        const int64_t s = a[i], e = m[i], old = w.rul[s];
        w.rul[s] = e;
        for (int64_t c : nations::cells_of(w, s))
            for (int r = 0; r < 4; r++) {
                if (w.folk_E[c * 4 + r] != old) continue;
                float x = w.folk_X[c * 4 + r];
                w.folk_X[c * 4 + r] = 0;
                add(w, c, e, 0);
                w.folk_X[c * 4 + (std::find(w.folk_E + c * 4, w.folk_E + c * 4 + 4, e) - (w.folk_E + c * 4))] += x;
                break;
            }
        if (w.n[s] >= 8) nations::event(w, y, "宮廷語", {.a = s, .cell = w.cap[s], .val = (double)e});
    }
}

// 草原の民の大移動。乾いた時期に、まとまって農耕地へ攻め込む
void folk::riders(State& w, int64_t y) {
    if (w.start - y > 4000) return;
    const auto belt = belts(w);
    if (belt.empty()) return;
    std::vector<uint8_t> by(w.S);
    for (int64_t c : w.folk_rim)
        if (w.is_state(w.own[c])) by[w.own[c]] = true;
    double all = 0, bad = 0;
    for (int64_t s = 0; s < w.S; s++)
        if (by[s]) all++, bad += w.unrest[s] > 0.6;
    const double weak = all ? bad / all : 0;                                // 農耕の国が乱れた時に、攻め込む（Su et al. 2016 では、乾きとの関係ははっきりしない）
    Ints go;
    for (size_t b = 0; b < belt.size(); b++)
        if (w.folk_rng.random() < 5.0 / 500 * (1 + 3 * weak)) go.push_back(b);
    for (int64_t b : go) invade(w, y, belt[b], weak);
    std::fill_n(w.n, w.S, 0);
    for (int64_t c = 0; c < w.K; c++)
        if (w.is_state(w.own[c])) w.n[w.own[c]]++;
}

void folk::year(State& w, int64_t y) {
    settle(w, y);
    move(w);
    melt(w, y);
    if (y % 5 == 0) find_dom(w), majority(w, y);
    if (y % 10 == 0) feel(w, y);
    if (y % 50 == 0 && y) branch(w, y);
    court(w, y);
    if (y % 5 == 0 && w.on_nomads) riders(w, y);
}
