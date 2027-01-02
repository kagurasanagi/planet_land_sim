// 教皇と教皇領。
//
// 大きな宗教の一部は、いちばん上の聖職者（教皇）と、その座のある聖地を持つ。教皇は聖職者の中から選ばれ、子へは継がれない。
// 王や皇帝が聖地のまわりの土地を寄進すると、教皇領という小さな国ができる。兵は少ないが、同じ宗教の国へ働きかける:
//   即位を認める、君主を破門する、戦争の仲裁をする、聖戦を呼びかける
// 教皇領を失っても、教皇は町に残り、のちに土地を取り戻すことがある。教皇が2人立つこともある。率や重みは、すべてここで決めた値（出典なし）。
#include "crown.h"

namespace {
constexpr double HAS[] = {0.75, 0.15, 0.45};                               // 宗教の種類（唯一の神、多くの神、悟り）ごとの、教皇を持つ割合
}  // namespace

// 番号 u の国の席。なければ -1
int64_t church::slot(const State& w, int64_t u) {
    for (int64_t s = 0; u >= 0 && s < w.S; s++)
        if (w.alive[s] && w.uid[s] == u) return s;
    return -1;
}

void church::rename(State& w, int64_t old, int64_t now) {
    std::replace(w.church_land, w.church_land + CREEDS, old, now);
    std::replace(w.church_rival, w.church_rival + CREEDS, old, now);
}

void church::year(State& w, int64_t y) {
    if (w.faith_count == 1) return;
    std::array<int64_t, CREEDS> n{};
    for (int64_t c = 0; c < w.K; c++) n[w.faith_f[c]]++;
    for (int64_t k = 1; k < w.faith_count; k++) {
        if (w.church_seat[k] < 0) {
            if (!w.church_asked[k] && n[k] >= 90 && y - w.faith_born[k] > 120) {
                w.church_asked[k] = true;
                if (w.church_rng.random() < HAS[w.faith_kind[k]] * (w.faith_up[k] > 0 ? 0.6 : 1)) settle(w, k, y);
            }
        } else if (n[k] < 12)                                              // 信者がいなくなった
            close(w, k, y);
        else
            work(w, k, y);
    }
}

// 教皇の座を、教えの起こった地の近くの、同じ教えの大きな町に置く
void church::settle(State& w, int64_t k, int64_t y) {
    std::vector<bool> cap(w.K);
    for (int64_t s : alive_ones(w)) cap[w.cap[s]] = true;
    double top = 0;
    int64_t c = -1;
    for (int64_t i = 0; i < w.K; i++) {
        double d = arc_km(w.pos + i * 3, w.pos + w.faith_home[k] * 3);
        double v = w.eco_town[i] * (w.faith_f[i] == k) * std::exp(-d / 500) * (cap[i] ? 0.3 : 1.0) * (w.own[i] >= 0);
        if (v > top) c = i, top = v;
    }
    if (c < 0) return;
    w.church_seat[k] = c;
    w.church_log.push_back({k, y, -1, w.cell[c], 0});
    int64_t o = w.own[c];
    nations::event(w, y, "教皇", {.a = o < w.S ? o : -1, .cell = c, .val = (double)k, .size = 40, .hint = "信者が増え、各地の聖職者をまとめる長が選ばれた"});
}

void church::close(State& w, int64_t k, int64_t y) {
    for (auto& r : w.church_log)
        if (r[0] == k && r[2] < 0) r[2] = y;
    w.church_seat[k] = w.church_land[k] = w.church_rival[k] = -1;
}

// 教皇の1年
void church::work(State& w, int64_t k, int64_t y) {
    Rng& g = w.church_rng;
    const int64_t S = w.S, c = w.church_seat[k];
    int64_t p = slot(w, w.church_land[k]);
    if (w.church_land[k] >= 0 && (p < 0 || w.own[c] != p)) {               // 教皇領を失い、町だけが残った
        if (p >= 0) nations::set_form(w, p, THEO, y);
        w.church_land[k] = p = -1;
    }
    const int64_t o = w.own[c];
    Ints flock;
    for (int64_t s : alive_ones(w))
        if (w.faith_sf[s] == k && w.n[s] >= 5 && w.form[s] != PAPAL) flock.push_back(s);
    if (p < 0 && 0 <= o && o < S && w.faith_sf[o] == k && w.n[o] >= 8 && w.civ[o] == 0 && w.occ[c] < 0 && g.random() < 0.012 * (1 + (w.leg[o] > 0.6))) w.later(o, ACT_give, {(double)k, (double)o});
    if (p >= 0 && w.n[p] < 9 && g.random() < 0.010) {                      // 寄進で広がる
        Ints q;
        for (int64_t t : wars::neighbors(w, p))
            if (w.faith_sf[t] == k && w.n[t] >= 15 && !w.wars_war[t * S + p]) q.push_back(t);
        if (!q.empty()) w.later(p, ACT_widen, {(double)k, (double)p, (double)q[g.integers(q.size())]});
    }
    if (flock.empty()) return;
    const double weight = w.church_rival[k] < 0 ? 1.0 : 0.5;               // 教皇が2人いるあいだは、力が弱い
    const int64_t lord = p < 0 && o < S ? o : -1;                          // 教皇の座が、ほかの国の中にあるときの、その国
    // 即位を認める
    for (int64_t s : flock) {
        if (!(w.hand[s] > y - 1 && w.hand[s] <= y) || w.rulers_row[s] < 0 || elected(w.form[s])) continue;
        double like = p >= 0 ? w.wars_fr[s * S + p] : 0.0;
        bool good = g.random() < clip(0.8 + 0.4 * like - 0.25 * (w.rulers_how[s] == 5), 0.1, 0.97);
        w.leg[s] = clip(w.leg[s] + (good ? 0.05 : -0.05) * weight, 0.05, 0.95);
        if (w.form[s] == EMPIRE || (!good && w.n[s] >= 20)) w.later(s, ACT_bless, {(double)k, (double)s, (double)p, (double)good, like});
    }
    // 破門
    for (int64_t s : flock) {
        int64_t row = w.rulers_row[s];
        if (w.n[s] < 12 || row < 0 || w.church_ban.has({w.uid[s], row}) || s == lord) continue;
        bool hit = p >= 0 && w.wars_war[s * S + p] > 0;
        double r = 0.0015 * std::exp(0.5 * (double)w.rulers_ab[s * 6 + 3] - 0.3 * (double)w.rulers_ab[s * 6 + 2]) * (w.form[s] == EMPIRE ? 2 : 1) * (p >= 0 && wars::touch(w, s, p) ? 2 : 1);
        if (g.random() < (hit ? 0.5 : r) * weight) {
            w.church_ban[{w.uid[s], row}] = y;
            w.later(s, ACT_expel, {(double)k, (double)s, (double)row, (double)p, (double)hit});
        }
    }
    // 仲裁
    for (auto& [i, r] : w.wars_id.items) {
        int64_t a = r.A[0], d = r.B[0];
        if (w.faith_sf[a] == k && w.faith_sf[d] == k && w.form[a] != PAPAL && w.form[d] != PAPAL && w.now() - r.y > 2 && std::max(w.n[a], w.n[d]) >= 12 && g.random() < 0.05 * weight)
            w.later(a, ACT_settle_war, {(double)i, (double)r.no, (double)a, (double)d, (double)p});
    }
    // 聖戦の呼びかけ
    if (g.random() < 0.010 * weight * (0.3 + w.faith_excl[k]) && y - w.faith_born[k] > 250) call(w, k, p, flock, y);
    // 2人の教皇
    if (w.church_rival[k] < 0) {
        if (flock.size() >= 6 && g.random() < 0.0022) {
            Ints t;
            auto by = np_argsort(flock.size(), [&](int64_t i) { return -w.wars_P[flock[i]]; });
            for (int i = 0; i < 3; i++)
                if (flock[by[i]] != p && flock[by[i]] != lord) t.push_back(flock[by[i]]);
            if (!t.empty()) {
                int64_t s = t[g.integers(t.size())];
                w.church_rival[k] = w.uid[s], w.church_until[k] = y + 15 + g.exponential(30);
                w.church_log.push_back({k, y, -1, w.cell[w.cap[s]], 1});
                w.later(s, ACT_rival, {(double)s, (double)k});
                for (int64_t f : flock) w.leg[f] = std::max(w.leg[f] - 0.03, 0.05);
            }
        }
    } else if (int64_t s = slot(w, w.church_rival[k]); y >= w.church_until[k] || s < 0) {
        w.church_rival[k] = -1;
        for (auto& r : w.church_log)
            if (r[0] == k && r[4] == 1 && r[2] < 0) r[2] = y;
        w.later(-1, ACT_reunite, {(double)s, (double)c, (double)k});
    }
}

// 教皇が、君主の即位を認める、または認めない。like: 教皇領との仲
void church::bless(State& w, int64_t k, int64_t s, int64_t p, int64_t good, double like, int64_t y) {
    nations::event(w, y, good ? Kind("戴冠") : Kind("不承認"), {.a = s, .b = p, .cell = w.cap[s], .val = (double)k,
        .hint = good ? "皇帝の即位を、教皇が認めた" : w.rulers_how[s] == 5 ? "位を力ずくで奪った" : like < -0.1 ? "教皇領との仲が悪い" : "教皇と意見が合わなかった"});
}

// 国 o が、聖地のまわりを教皇に寄進する
void church::give(State& w, int64_t k, int64_t o, int64_t y) {
    const int64_t S = w.S, c = w.church_seat[k];
    if (w.own[c] != o || w.church_land[k] >= 0 || w.n[o] < 8 || w.occ[c] >= 0) return;
    if (w.cap[o] == c) {                                                   // 都が聖地なら、国のほうが都を移す
        nations::move_capital(w, o, y, -3.0);
        if (w.cap[o] == c) return;
    }
    Ints nb, part{c};
    for (int i = 0; i < 6; i++) {
        int64_t j = w.nb[c * 6 + i];
        if (j >= 0 && w.own[j] == o && j != w.cap[o] && w.occ[j] < 0) nb.push_back(j);
    }
    std::stable_sort(nb.begin(), nb.end(), [&](int64_t a, int64_t b) { return w.eco_N[a] > w.eco_N[b]; });
    const int64_t most = 1 + w.church_rng.integers(0, 3);
    for (int64_t i = 0; i < most && i < (int64_t)nb.size(); i++) part.push_back(nb[i]);
    if (part.size() < 2 || w.free.empty()) return;
    int64_t t = nations::create(w, part, y, {.parent = o, .form = PAPAL, .how = 4, .cap = c, .leg = 0.8});
    if (t < 0) return;
    faith::set(w, t, k, y);
    w.church_land[k] = w.uid[t];
    w.wars_fr[o * S + t] = w.wars_fr[t * S + o] = 0.6f;
    w.wars_gr[t * S + o] = w.wars_gr[o * S + t] = 0;
    w.wars_truce[o * S + t] = w.wars_truce[t * S + o] = (float)(y + 60);
    w.leg[o] = std::min(w.leg[o] + 0.08, 0.95);
    nations::event(w, y, "寄進", {.a = o, .b = t, .cell = c, .val = (double)k, .size = std::max<int64_t>(w.n[o], 60), .hint = "君主が、信仰と、教皇に即位を認めてもらう見返りのために、聖地のまわりの土地を贈った"});
}

// 国 t が、国境の1マスを教皇領に加える
void church::widen(State& w, int64_t k, int64_t p, int64_t t, int64_t y) {
    if (!w.alive[t] || w.uid[p] != w.church_land[k] || w.n[t] < 12) return;
    int64_t first = -1, best = -1;
    for (int64_t i : nations::cells_of(w, t)) {
        bool by = false;
        for (int j = 0; j < 6; j++) by |= w.nb[i * 6 + j] >= 0 && w.own[w.nb[i * 6 + j]] == p;
        if (i == w.cap[t] || w.occ[i] >= 0 || !by) continue;
        if (first < 0) first = i;
        if (best < 0 || w.eco_N[i] > w.eco_N[best]) best = i;
    }
    if (best < 0) return;
    nations::transfer(w, {best}, p, y, false);
    w.leg[t] = std::min(w.leg[t] + 0.04, 0.95);
    if (w.n[t] >= 20) nations::event(w, y, "寄進", {.a = t, .b = p, .cell = first, .val = (double)k, .size = w.n[t], .hint = "国境の土地を、教皇領に加えた"});
}

// 破門。正統性が下がり、家臣と従う国が離れやすくなる
void church::expel(State& w, int64_t k, int64_t s, int64_t row, int64_t p, int64_t hit, int64_t y) {
    if (w.rulers_row[s] != row) return;
    w.leg[s] = std::max(w.leg[s] - 0.15, 0.05);
    w.unrest[s] += 0.15;
    for (int q = 0; q < 9; q++)
        if (w.court_id[s * 9 + q] >= 0) w.court_loy[s * 9 + q] = std::max(w.court_loy[s * 9 + q] - 0.12f, 0.05f);
    for (int64_t t : wars::neighbors(w, s))
        if (w.faith_sf[t] == k) w.wars_fr[s * w.S + t] = w.wars_fr[t * w.S + s] = std::max(w.wars_fr[s * w.S + t] - 0.15f, -1.0f);
    nations::event(w, y, "破門", {.a = s, .b = p, .cell = w.cap[s], .val = (double)row, .size = std::max<int64_t>(w.n[s], 40),
        .hint = hit ? "教皇領に攻めこんだ" : w.form[s] == EMPIRE ? "聖職者を選ぶ権利をめぐって、教皇と争った" : "教会の土地と税をめぐって、教皇と争った"});
}

// 教皇の仲裁で、戦争 i が終わる。no: 何番目の戦争か
void church::settle_war(State& w, int64_t i, int64_t no, int64_t a, int64_t d, int64_t, int64_t y) {
    const War* r = w.wars_id.find(i);
    if (!r || r->no != no || !w.alive[a] || !w.alive[d]) return;
    const double bs = r->bs;
    nations::event(w, y, "仲裁", {.a = a, .b = d, .cell = w.cap[d], .val = (double)w.faith_sf[a], .size = std::max(w.n[a], w.n[d]), .hint = "どちらも教皇と同じ教えの国だった"});
    wars::finish(w, i, y, clip(0.5 * bs, -0.3, 0.3));
}

// 聖戦の呼びかけ。聖地を持つ、または国境を接する、ちがう教えの国を、いくつかの国が一緒に攻める
void church::call(State& w, int64_t k, int64_t, const Ints& flock, int64_t y) {
    const int64_t S = w.S, home = w.own[w.faith_home[k]];
    auto other = [&](int64_t t) { return w.faith_sf[t] != 0 && w.faith_sf[t] != k; };
    Ints near, foe;
    if (0 <= home && home < S && other(home)) near.push_back(home);
    for (int64_t s : flock)
        for (int64_t t : wars::neighbors(w, s))
            if (other(t) && w.n[t] >= 15) near.push_back(t);
    for (int64_t t : near)
        if (faith::clash(w, k, w.faith_sf[t]) > 0.3 && w.n[t] >= 8) foe.push_back(t);
    if (foe.empty()) return;
    int64_t t = foe[0];
    if (t != home)
        for (int64_t x : foe)
            if (w.n[x] > w.n[t]) t = x;
    std::vector<double> d;
    for (int64_t s : flock) d.push_back(arc_km(w.pos + w.cap[s] * 3, w.pos + w.cap[t] * 3));
    Ints m, go;                                                            // m: 近くて大きい順の、加われる国（flock の中の番号）
    for (int64_t i : np_argsort(flock.size(), [&](int64_t i) { return d[i] - 15 * w.n[flock[i]]; })) {
        int64_t s = flock[i];
        if (w.wars_lord[s] < 0 && !at_war(w, s) && !w.wars_ally[s * S + t] && w.wars_truce[s * S + t] < y && w.civ[s] == 0 && w.wars_lord[t] != s) m.push_back(i);
    }
    for (size_t i = 0; i < m.size() && i < 6; i++)
        if (w.church_rng.random() < 0.7 && d[m[i]] < 3500) go.push_back(flock[m[i]]);
    if (go.size() > 4) go.resize(4);
    if (go.size() < 2) return;
    std::vector<double> v{(double)k, (double)t};
    v.insert(v.end(), go.begin(), go.end());
    w.later(go[0], ACT_crusade, v);
}

void church::march(State& w, int64_t k, const Ints& all, int64_t t, int64_t y) {
    Ints m;
    for (int64_t s : all)
        if (w.alive[s] && w.faith_sf[s] == k && !w.wars_war[s * w.S + t]) m.push_back(s);
    if (m.size() < 2 || !w.alive[t]) return;
    for (int64_t a : m)
        for (int64_t b : m)
            if (w.wars_war[a * w.S + b]) return;
    std::stable_sort(m.begin(), m.end(), [&](int64_t a, int64_t b) { return w.wars_P[a] > w.wars_P[b]; });
    const Ints c = nations::cells_of(w, t);
    const bool held = w.own[w.faith_home[k]] == t;                         // 教えの聖地が、相手の国にあるか
    const double* to = w.pos + (held ? w.faith_home[k] : w.cap[m[0]]) * 3;
    auto by = np_argsort(c.size(), [&](int64_t i) { return -dot3(w.pos + c[i] * 3, to); });
    Ints goal;
    for (size_t i = 0; i < std::max<size_t>(4, c.size() / 3) && i < c.size(); i++) goal.push_back(c[by[i]]);
    nations::event(w, y, "聖戦の呼びかけ", {.a = m[0], .b = t, .cell = goal[0], .val = (double)(1000 * m.size() + k), .size = w.n[m[0]] + w.n[t],
        .hint = held ? "教えの聖地が、ちがう教えの国の手にあった" : "教皇が、ちがう教えの国から信者を守るよう呼びかけた"});
    wars::begin(w, m[0], t, y, "聖戦", goal, "教皇の呼びかけに応えた", Ints(m.begin() + 1, m.end()));
}
