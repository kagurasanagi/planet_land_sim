// 戦争: 宣戦、味方の参戦、国境の戦いと占領、講和と割譲。planet/wars.py の後半と同じ計算
//
// 組の外の関数（年表、軍、領土の受け渡しなど）を呼ぶと、戦争の一覧（wars_id）が変わることがある。呼んだあとは、番号から取り直す。
#include <format>
#include <map>
#include <set>
#include <string_view>

#include "wars.h"

namespace {
constexpr double EASY[] = {1.3, 0.7, 1.2, 1.1, 1.2, 0.6, 0.5, 0.8, 0.9, 1.2, 0.8};      // 目的ごとの、終わりやすさ

bool has(const Ints& v, int64_t x) { return std::find(v.begin(), v.end(), x) != v.end(); }

// 戦争の両側の国を、表に書く
void link(State& w, int64_t war) {
    const War& r = *w.wars_id.find(war);
    for (int64_t s : r.A) w.wars_side[war * w.S + s] = 1;
    for (int64_t t : r.B) w.wars_side[war * w.S + t] = 2;
    for (int64_t s : r.A)
        for (int64_t t : r.B)
            if (w.wars_war[s * w.S + t] == 0) w.wars_war[s * w.S + t] = w.wars_war[t * w.S + s] = war;
}
void unlink(State& w, int64_t war, int64_t s) {
    for (int64_t t = 0; t < w.S; t++) {
        int16_t &a = w.wars_war[s * w.S + t], &b = w.wars_war[t * w.S + s];
        if (a == war) a = 0;
        if (b == war) b = 0;
    }
}
double total(const State& w, const Ints& c) {
    std::vector<double> v;
    for (int64_t i : c) v.push_back(wars::value(w, i));
    return np_sum(v);
}
void hurt(State& w, const Ints& c, float v) {                       // 同じマスが何度あっても、足すのは1回
    std::vector<float> x;
    for (int64_t i : c) x.push_back(std::min(w.eco_dmg[i] + v, 0.8f));
    for (size_t k = 0; k < c.size(); k++) w.eco_dmg[c[k]] = x[k];
}
// 講和の理由
std::string ended(const State& w, const War& r, double score) {
    std::string t = wars::span(w.now() - r.y) + "戦い、" + (score >= 0.2 ? "攻めた側が優勢" : score <= -0.2 ? "守った側が優勢" : "勝ち負けがつかなかった");
    bool a = r.ea > 0.45, b = r.ed > 0.45;
    return t + (a && b ? "。両国とも戦いに疲れた" : a ? "。攻めた側が戦いに疲れた" : b ? "。守った側が戦いに疲れた" : "");
}
}  // namespace

// ---- 戦争の始まり --------------------------------------------------------------
// 国 a が国 d を攻める。more: 一緒に攻める国。戻り値: 戦争の番号（始まらなければ 0）
int64_t wars::begin(State& w, int64_t a, int64_t d, int64_t y, const std::string& cb, const Ints& goal, const std::string& why, const Ints& more) {
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    auto ally = [&](int64_t s, int64_t t) -> bool& { return w.wars_ally[s * S + t]; };
    auto war = [&](int64_t s, int64_t t) { return w.wars_war[s * S + t] != 0; };
    const int64_t* lord = w.wars_lord;
    auto tied = [&](int64_t s, int64_t t) { return ally(s, t) || lord[s] == t || lord[t] == s; };
    if (a == d || war(a, d) || w.wars_free.empty() || goal.empty()) return 0;
    const int64_t k = w.wars_free.back(), kind = cbi(cb);
    w.wars_free.pop_back();
    if (lord[a] == d) unbind(w, a, y);
    if (lord[d] == a) unbind(w, d, y);
    if (ally(a, d)) {
        ally(a, d) = ally(d, a) = false;
        pact(w, 0, a, d, y, false);
    }
    War now;
    now.no = ++w.wars_count;
    now.A = {a}, now.B = {d}, now.y = w.now(), now.cb = kind, now.goal = goal;
    now.hw = 0.28 * std::exp(g.normal(0, 0.6)) * EASY[kind];
    now.V = total(w, goal), now.VA = total(w, nations::cells_of(w, a)), now.VB = total(w, nations::cells_of(w, d));
    now.za = g.normal(0, 0.45);
    now.zd = g.normal(0, 0.45);
    now.ua = w.uid[a], now.ud = w.uid[d], now.na = w.n[a], now.nd = w.n[d];
    w.wars_id[k] = now;
    auto r = [&]() -> War& { return *w.wars_id.find(k); };
    link(w, k);
    w.wars_gr0 = w.wars_gr[a * S + d], w.wars_fr0 = w.wars_fr[a * S + d];      // 宣戦の理由を書くための、開戦前の恨みと仲
    w.wars_gr[d * S + a] = std::min(w.wars_gr[d * S + a] + 0.2f, 1.0f);
    both(w, w.wars_fr, a, d, std::min(w.wars_fr[a * S + d], -0.4f));
    both(w, w.wars_trd, a, d, 0);
    w.atwar[a] = w.atwar[d] = true;
    const bool civil = kind == CIVIL || kind == FREEDOM;
    if (!civil && std::max(w.n[a], w.n[d]) >= 5) nations::event(w, y, "宣戦", {.a = a, .b = d, .cell = goal[0], .val = (double)kind, .hint = why});

    for (bool defend : {true, false}) {                             // 味方。守る側から先に決める
        const int64_t lead = defend ? d : a, other = defend ? a : d;
        const double p0 = defend ? 0.75 : 0.30;
        std::vector<std::pair<int64_t, double>> m;
        for (int64_t t = 0; t < S; t++)
            if (ally(lead, t)) m.push_back({t, p0});
        for (int64_t t = 0; t < S; t++)
            if (lord[t] == lead && w.wars_lordk[t] >= 2) m.push_back({t, 1.0});
        if (lord[lead] >= 0 && defend && !civil) m.push_back({lord[lead], w.wars_lordk[lead] == 1 ? 0.7 : 0.95});
        for (auto [t, p] : m) {
            if (t == a || t == d || !w.alive[t] || (fights(w, t) && g.random() < 0.5) || tied(t, other)) continue;
            if (civil && p < 1) p = 0.15;
            if (has(r().A, t) || has(r().B, t) || war(t, other)) continue;
            const Ints& foes = defend ? r().A : r().B;
            if (std::any_of(foes.begin(), foes.end(), [&](int64_t e) { return tied(t, e); })) continue;
            if (g.random() < p) {
                (defend ? r().B : r().A).push_back(t);
                link(w, k);
                w.atwar[t] = true;
                if (w.n[t] < 8) continue;
                const int64_t tie = lord[t] == lead ? w.wars_lordk[t] : 0;
                nations::event(w, y, "参戦", {.a = t, .b = lead, .cell = w.cap[t],
                               .hint = ally(t, lead) ? "同盟の約束" : tie == 4 ? "主君への務め" : tie == 3 ? "同じ君主をいただく国" : lord[t] == lead ? "属国のつとめ" : "従う国を守るため"});
            } else if (defend && p == p0 && ally(t, lead)) {        // 見捨てた
                ally(t, lead) = ally(lead, t) = false;
                pact(w, 0, t, lead, y, false);
                both(w, w.wars_fr, t, lead, -0.3f);
            }
        }
    }
    for (int64_t t : more) {                                        // 一緒に攻める国（連合、聖戦）
        const Ints &A = r().A, &B = r().B;
        if (war(t, d) || has(A, t) || has(B, t) ||
            std::any_of(A.begin(), A.end(), [&](int64_t e) { return war(t, e); }) ||
            std::any_of(B.begin(), B.end(), [&](int64_t e) { return tied(t, e); })) continue;
        r().A.push_back(t);
        link(w, k);
        w.atwar[t] = true;
    }
    armies::raise_(w, k);
    return k;
}

// 国 s が、戦争から抜ける
void wars::leave(State& w, int64_t k, int64_t s) {
    War& r = *w.wars_id.find(k);
    std::erase(r.A, s), std::erase(r.B, s);
    armies::leave(w, k, s);
    w.wars_side[k * w.S + s] = 0;
    unlink(w, k, s);
    for (int64_t c = 0; c < w.K; c++)
        if (w.occw[c] == k && (w.occ[c] == s || w.own[c] == s)) w.occ[c] = -1, w.occw[c] = 0;
    w.atwar[s] = fights(w, s);
}

// ---- 戦い ------------------------------------------------------------------
// 小さな戦争の3か月。国境ごとに、進む側と守る側の力から、占領できるかと、その月を決める
void wars::fight(State& w, int64_t y, int64_t m) {
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    auto held = [&](int64_t c) -> int64_t { return w.occ[c] >= 0 ? w.occ[c] : w.own[c]; };
    auto front = [&](int64_t i, int64_t j) {                        // 戦争をしている2国の境か
        int64_t x = held(i), z = held(j);
        return x != z && w.is_state(x) && w.is_state(z) && w.wars_war[x * S + z] > 0;
    };
    Ints I, J, e;
    auto add = [&](const int32_t* a, const int32_t* b) {            // 前半は1つめのマスから、後半は2つめのマスから攻める
        for (int64_t k : e) I.push_back(a[k]), J.push_back(b[k]);
        for (int64_t k : e) I.push_back(b[k]), J.push_back(a[k]);
    };
    for (int64_t k = 0; k < w.E; k++)
        if (front(w.EI[k], w.EJ[k])) e.push_back(k);
    add(w.EI, w.EJ);
    const size_t land = I.size();
    if (w.N) {                                                      // 上陸
        e.clear();
        for (int64_t t = w.N / 32 + 1; t > 0; t--) {
            int64_t k = g.integers(w.N);
            if (w.SD[k] < 250 + 0.12 * y && front(w.SI[k], w.SJ[k])) e.push_back(k);
        }
        add(w.SI, w.SJ);
    }
    // 敵ごとに兵を割りふる
    std::vector<double> P(S), E(S), za(WARS), big(WARS, 1.0);       // E: 相手にしている敵の力の合計
    for (int64_t s = 0; s < S; s++) P[s] = std::max(w.wars_P[s], 0.02);
    auto sum = [&](const Ints& v) {
        std::vector<double> x;
        for (int64_t s : v) x.push_back(P[s]);
        return np_sum(x);
    };
    for (auto& [k, r] : w.wars_id.items) {
        double a = sum(r.A), b = sum(r.B);
        for (int64_t s : r.A) E[s] += b;
        for (int64_t s : r.B) E[s] += a;
        za[k] = r.za - r.zd;
        big[k] = r.big ? 0.2 : 1;                                   // 大きな戦争の土地は、おもに軍が取り合う。国境の小競り合いだけを、ここで計算する
    }
    const size_t n = I.size();
    if (!n) return;
    std::vector<double> luck(n), p(n);
    Ints t(n);
    for (double& x : luck) x = g.normal(0, 0.25);
    for (int64_t& x : t) x = m + g.integers(0, 3);                  // 占領が終わる月。季節で進みやすさが変わる
    for (size_t q = 0; q < n; q++) {
        int64_t i = I[q], j = J[q], a = held(i), d = held(j), k = w.wars_war[a * S + d];
        bool sea = q >= land;
        double att = w.wars_side[k * S + a] == 1 ? 1.0 : -1.0;
        double wa = P[d] / std::max(E[a], P[d]), wd = P[a] / std::max(E[d], P[a]);
        double fa = P[a] * F_ATT[w.form[a]] * wa * reachto(w, a, j) * (sea ? 0.35 : 1.0);
        double fd = P[d] * wd * std::max(reachto(w, d, j), 0.25) * (1 + 0.25 * (w.own[j] == d)) * F_DEF[w.form[d]] * (0.6 + 0.6 * w.armies_home[d]);      // 遠征に兵を出している国は、国境が弱くなる
        double guard = 1 + 0.5f * w.def_[j] * (1 - 0.3 * w.eco_T[i * 12 + 10]) + 0.4 * (w.cap[d] == j);
        double r = fa * std::exp(att * za[k] + luck[q]) / (fd * guard + 0.15), v = np_pow(r, 1.5), f = v / (1 + v);
        p[q] = part(0.30 * std::max(0.0, 2 * f - 1) * (sea ? 0.5 : 1.0) * big[k], 4) * w.ease[t[q] * w.K + j];
    }
    std::vector<std::pair<int64_t, size_t>> win;                    // 同じマスは、先のもの
    for (size_t q = 0; q < n; q++)
        if (g.random() < p[q]) win.push_back({J[q], q});
    std::sort(win.begin(), win.end());
    for (size_t x = 0; x < win.size(); x++) {
        auto [c, q] = win[x];
        if (x && win[x - 1].first == c) continue;
        int64_t a = held(I[q]), d = held(c);
        w.wars_soon[t[q]].push_back({c, a, d, w.wars_war[a * S + d]});
    }
    hurt(w, J, 0.005f);
}

// この月の占領
void wars::capture(State& w, int64_t m) {
    const int64_t S = w.S;
    std::vector<Take> now;
    now.swap(w.wars_soon[m]);
    std::erase_if(now, [&](const Take& t) {
        int64_t h = w.occ[t.cell] >= 0 ? w.occ[t.cell] : w.own[t.cell];
        return h != t.from || w.wars_war[t.by * S + t.from] == 0 || !w.is_state(w.own[t.cell]);
    });
    if (now.empty()) return;
    Ints c;
    std::vector<double> N, town;                                    // 同じマスが何度もあれば、減るのは1回ぶん（最後のもの）
    for (const Take& t : now) {
        int64_t o = w.own[t.cell], a = t.by, ao = a * S + o;
        bool back = o == a || w.wars_ally[ao] || w.wars_lord[a] == o || w.wars_lord[o] == a || w.wars_war[ao] == 0;
        w.occ[t.cell] = back ? -1 : a;
        w.occw[t.cell] = back ? 0 : w.wars_war[ao];
        c.push_back(t.cell);
    }
    hurt(w, c, 0.20f);
    for (int64_t i : c) {
        N.push_back(w.eco_N[i] * (1 - std::min(0.03 * std::exp(w.wars_rng.normal(0, 0.6)), 0.2)));
        town.push_back(w.eco_town[i] * 0.85);
    }
    for (size_t i = 0; i < c.size(); i++) w.eco_N[c[i]] = N[i], w.eco_town[c[i]] = town[i];
}

// ---- 講和 ------------------------------------------------------------------
// 占領した土地の値打ちから勝ち点を出し、講和するかを決める。小さな戦争は、戦争ごとに月をずらして3か月に1度
void wars::peace(State& w, int64_t y, int64_t m) {
    Rng& g = w.wars_rng;
    std::vector<double> lead(3 * WARS);
    for (int64_t c = 0; c < w.K; c++)
        if (w.occ[c] >= 0) lead[w.occw[c] * 3 + w.wars_side[w.occw[c] * w.S + w.occ[c]]] += value(w, c);
    Ints turn;
    for (auto& [k, r] : w.wars_id.items)
        if ((k + m) % 3 == 0) turn.push_back(k);
    for (int64_t k : turn) {
        War* r = w.wars_id.find(k);
        if (!r) continue;
        const int n = 4;
        const int64_t a = r->A[0], d = r->B[0];
        if (w.now() - r->y < 0.5) continue;
        double score = lead[3 * k + 1] / std::max(r->V, 1.0) - lead[3 * k + 2] / std::max(std::min(0.25 * r->VA, 1.2 * r->V), 1.0);
        auto taken = [&](int64_t c) { return w.occ[c] >= 0 && w.occw[c] == k; };
        if (taken(w.cap[d])) score += 0.4;
        if (taken(w.cap[a])) score -= 0.4;
        score = std::min(std::max(score + r->bs, -1.0), 1.0);       // 大きな戦争では、会戦の勝ち負けも講和に効く
        r->ea = std::min(r->ea + (0.08 + 0.10 * (w.eco_fd[a] > 0.2) + 0.05 * (score < 0)) / n, 1.0);
        r->ed = std::min(r->ed + (0.08 + 0.10 * (w.eco_fd[d] > 0.2) + 0.05 * (score > 0)) / n, 1.0);
        if (r->cb == CIVIL && std::abs(score) < 0.35) {             // 内戦は、勝負がつくまで続く。12年たてば、強いほうが治めるか、国が割れる
            if (w.now() - r->y >= 12) finish(w, k, y, g.random() < 0.4 ? 0.0 : w.wars_P[a] >= w.wars_P[d] ? 0.5 : -0.5);
            continue;
        }
        double p = std::min(std::max(r->hw * (0.6 + 1.2 * std::abs(score) + 0.8 * std::max(r->ea, r->ed)), 0.05), 0.95);
        if (std::abs(score) >= 1 || g.random() < part(p, n)) finish(w, k, y, score);
    }
}

// 戦争を終える。score: 攻め手から見た勝ち（-1〜1）。gone: 滅びて抜ける国
void wars::finish(State& w, int64_t k, int64_t y, double score, int64_t gone) {
    using namespace std::literals;
    const int64_t S = w.S;
    Rng& g = w.wars_rng;
    if (!w.wars_id.has(k)) return;
    const War r = *w.wars_id.find(k);
    w.wars_id.erase(k);
    const int64_t a = r.A[0], d = r.B[0], cb = r.cb;
    Ints all = r.A;
    all.insert(all.end(), r.B.begin(), r.B.end());
    std::vector<std::pair<int64_t, int64_t>> held;                  // 占領したマスと、した国
    for (int64_t c = 0; c < w.K; c++)
        if (w.occw[c] == k) held.push_back({c, w.occ[c]}), w.occ[c] = -1, w.occw[c] = 0;
    for (int64_t s : all) unlink(w, k, s);
    std::fill_n(w.wars_side + k * S, S, (int8_t)0);
    for (int64_t s : all) w.atwar[s] = fights(w, s);
    w.wars_free.insert(w.wars_free.begin(), k);
    std::erase_if(held, [&](auto& x) { return x.second < 0 || !w.alive[x.second] || x.second == gone || w.own[x.first] == x.second; });
    w.wars_wlog.add({r.ua, r.ud, r.y, w.now(), cb, score, r.na, r.nd, (int64_t)all.size(), gone >= 0, r.big});
    armies::drop(w, k, w.wars_wlog.size() - 1);
    if (gone >= 0) return;

    int64_t win = score > 0 ? a : d, lose = score > 0 ? d : a;
    const Ints &side = score > 0 ? r.A : r.B, &against = score > 0 ? r.B : r.A;
    const int64_t na = w.n[a], nd = w.n[d], top = std::max(na, nd), ua = w.uid[a], ud = w.uid[d];
    std::map<int64_t, int64_t> gw(held.begin(), held.end());
    Ints got, give;
    for (auto& [c, s] : held)
        if (has(side, s) && has(against, w.own[c])) got.push_back(c);
    auto cap = gw.find(w.cap[lose]);
    const bool hold = cap != gw.end() && has(side, cap->second);
    const float until = (float)(w.now() + (int64_t)(g.integers(5, 16) + 15 * std::abs(score)));
    for (int64_t s : r.A)
        for (int64_t t : r.B) both(w, w.wars_truce, s, t, until);

    std::string_view done = "講和";
    const bool civil = cb == CIVIL || cb == FREEDOM;
    if (civil) {
        if (score > 0.35 && w.alive[a]) {                           // 元の国が勝ち、反乱はおさまる
            give = nations::cells_of(w, d), win = a, lose = d;
            done = cb == FREEDOM ? "鎮圧" : "内乱終結";
        } else if (cb == CIVIL && score < -0.25) {                  // 反乱側が都を取り、国をまるごと受けつぐ
            std::array<double, 6> ab;
            std::copy_n(w.rulers_ab + d * 6, 6, ab.begin());
            const double age = w.rulers_age[d];
            const bool son = w.rulers_son[d];
            nations::event(w, y, "内乱終結", {.a = a, .b = d, .cell = w.cap[a], .val = -1, .hint = "反乱側が都を取った、または優勢のまま決着した"});
            nations::transfer(w, nations::cells_of(w, d), a, y, false);
            if (!w.alive[a]) return;
            if (g.random() < 0.4) {
                if (w.n[a] >= 3 && g.random() < w.par_renew * std::min((y - w.born[a]) / 200.0, 2.0)) nations::renew(w, a, y);      // 国号ごと替わる率（rulers.py の fresh_start）
                rulers::new_dynasty(w, a, y);
            }
            rulers::crown(w, a, y, ab, age, 9, {.son = son});
            w.civ[a] = 0, w.leg[a] = std::max(w.leg[a], 0.45);
            w.eco_elite[a] *= 0.65;
            w.hand[a] = w.now();
            return;
        } else {
            both(w, w.wars_truce, a, d, (float)(w.now() + 25));
            done = "独立承認";
            if (w.alive[a] && w.alive[d]) w.unions_freed.push_back({y, w.uid[d], w.uid[a]});
        }
    } else if (std::abs(score) >= 0.6) {
        give = got;
        if (((cb == CONQUEST && score > 0) || w.n[lose] <= 4) && hold && got.size() >= 0.5 * w.n[lose]) {
            give = nations::cells_of(w, lose);
            done = "併合";
            if (score > 0 && w.n[lose] >= 5 && reachto(w, win, w.cap[lose]) < 0.40 && g.random() < 0.6) {
                give.clear();
                for (int64_t c : got)
                    if (w.own[c] == lose && (int64_t)give.size() < (int64_t)(0.35 * w.n[lose])) give.push_back(c);
                done = "属国";
            }
        } else if (cb == TRIBUTE && score > 0)
            give.clear(), done = "朝貢";
    } else if (std::abs(score) >= 0.2) {
        Ints o = np_argsort(got.size(), [&](int64_t i) { return -(value(w, got[i]) * (1 + has(r.goal, got[i]))); });
        for (int64_t i = 0, m = std::max<int64_t>(1, std::nearbyint(0.55 * got.size())); i < m && i < (int64_t)o.size(); i++) give.push_back(got[o[i]]);
        if (cb == TRIBUTE && score > 0) give.clear(), done = "朝貢";
    }
    if (cb == SUCCESSION && score >= 0.3 && done != "併合" && w.alive[a] && w.alive[d] && w.wars_lord[a] < 0 && (w.wars_lord[d] < 0 || w.wars_lordk[d] == 1))
        give.clear(), done = "合同";                                // 攻めた側の君主が、相手の位も継ぐ
    const bool whole = done == "併合" || done == "鎮圧" || done == "内乱終結";
    if (!whole) {                                                   // 1回に失うのは4割まで。都は残す
        std::map<int64_t, int64_t> lost;
        std::erase_if(give, [&](int64_t c) { return ++lost[w.own[c]] > std::max<int64_t>(1, (int64_t)(0.40 * w.n[w.own[c]])); });
        std::erase_if(give, [&](int64_t c) { return c == w.cap[w.own[c]] && w.n[w.own[c]] > 2; });
    }
    double cut = 0;
    if (!give.empty()) {
        const int64_t size = lose == a ? na : nd;
        cut = give.size() / (double)std::max<int64_t>(size, 1);
        std::vector<double> people;
        for (int64_t c : give) w.wars_lost[c] = w.uid[w.own[c]], w.wars_lost_y[c] = y, people.push_back(w.eco_N[c]);
        double loot = std::min(0.5 * w.eco_gold[lose] * std::min(1.0, cut * 2) + 0.1 * np_sum(people), 3 * w.eco_rev[lose] + 1);
        w.eco_gold[win] += loot;
        w.eco_gold[lose] = std::max(w.eco_gold[lose] - loot, 0.0);
        w.eco_pay[win] += loot;
        w.eco_pay[lose] -= loot;
        const bool merged = done == "併合";
        if (whole && size >= 5 && cb != CIVIL)
            nations::event(w, y, merged ? Kind("併合") : Kind("鎮圧"), {.a = win, .b = lose, .cell = w.cap[lose], .val = w.now() - r.y, .size = top,
                            .hint = merged ? "戦争に勝ち、都と領土の半分以上を占領した" : "もとの国が反乱の土地を取り返した"});
        std::map<int64_t, Ints> to;
        for (int64_t c : give) {
            auto i = gw.find(c);
            int64_t t = merged || i == gw.end() ? win : i->second;
            to[w.alive[t] ? t : win].push_back(c);
        }
        for (auto& [t, c] : to)
            if (w.alive[t]) nations::transfer(w, c, t, y, !civil);
    }
    auto one = [&](int64_t s) { return w.uid[s] == ua || w.uid[s] == ud; };      // 戦争のあいだに、別の国に替わっていないか
    const double years = w.now() - r.y;
    if ((done == "朝貢" || done == "属国") && w.alive[win] && w.alive[lose] && one(win) && one(lose)) {
        bind(w, lose, win, done == "朝貢" ? 1 : 2, y);
        if (top >= 8) nations::event(w, y, done == "朝貢" ? Kind("朝貢") : Kind("属国"), {.a = lose, .b = win, .cell = w.cap[lose], .hint = "戦争に負けて従った"});
    } else if (done == "合同" && w.uid[win] == ua && w.uid[lose] == ud) {
        bind(w, lose, win, 3, y);
        if (w.wars_lord[lose] == win) {
            nations::event(w, y, "合同", {.a = win, .b = lose, .cell = w.cap[lose], .hint = "位を継ぐ権利を言い立てて戦争に勝ち、相手の君主を退けた"});
            rulers::share(w, lose, y);
        }
    } else if (done == "講和" && top >= 5 && w.alive[a] && w.alive[d]) {
        const bool some = !give.empty();
        nations::event(w, y, "講和", {.a = some ? win : a, .b = some ? lose : d, .cell = some ? give[0] : w.cap[d], .val = give.size() + years / 100, .size = top, .hint = ended(w, r, score)});
    } else if (done == "独立承認" && top >= 8 && w.alive[a] && w.alive[d])
        nations::event(w, y, "独立", {.a = d, .b = a, .cell = w.cap[d], .val = -2, .size = top, .hint = span(years) + "戦っても、もとの国が鎮圧できなかった"});
    if (w.alive[win] && w.alive[lose]) {
        if (std::abs(score) >= 0.6 && done == "講和" && !civil) w.wars_pay.push_back({w.uid[lose], lose, w.uid[win], win, 0.12 * w.eco_rev[lose], y + 5});
        float& gr = w.wars_gr[lose * S + win];
        gr = std::min(gr + (float)(3 * cut) + 0.1f, 1.0f);
    }
    if (w.alive[win] && score != 0) {
        w.wars_mom[win] = std::min(w.wars_mom[win] + std::abs(score), 1.5);
        w.leg[win] = std::min(w.leg[win] + 0.05 * std::abs(score), 0.95);
        court::praise(w, win, 0.3 * std::abs(score));
    }
    if (w.alive[lose]) w.leg[lose] = std::max(w.leg[lose] - 0.08 * std::abs(score), 0.05);
    if (civil && w.alive[a]) w.eco_elite[a] *= 0.65;
    for (int64_t s : all)
        if (w.alive[s]) w.atwar[s] = fights(w, s);
}

// 計算の終わり。続いている盟約と戦争を、ここまでとして記録する
void wars::close(State& w, int64_t y) {
    for (auto& [k, from] : w.wars_open.items) w.wars_pacts.add({k[0], k[1], k[2], from, std::max(from, (double)y)});
    w.wars_open.clear();
    std::set<int64_t> on;
    for (auto& [k, r] : w.wars_id.items) on.insert(k);
    for (int64_t k : on) {                                          // いまも続いている戦争。終わりは計算の最後の月にしておく
        const War& r = *w.wars_id.find(k);
        w.wars_wlog.add({r.ua, r.ud, r.y, w.now(), r.cb, r.bs, r.na, r.nd, (int64_t)(r.A.size() + r.B.size()), 0, r.big});
        armies::drop(w, k, w.wars_wlog.size() - 1);
    }
}
