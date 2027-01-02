// 家臣: 宰相・将軍・地方の長官。名のもとになる番号、年齢、出身の民族、家、能力、忠誠、野心、手がら。
//
// 国ごとに席を9つまで持つ（0 宰相、1〜4 将軍、5〜8 長官）。席の数は、国の広さで決まる。5マス（約6万km²）より小さい国は持たない。
// 位を奪う者、反乱を率いる者、独立する国の初代の君主は、ここにいる家臣から選ぶ。
// 強い将軍は戦争を有利にするが、手がらが大きく、野心があり、忠誠が低いと、君主が倒されやすくなる。
// 能力は平均0、標準偏差1の値で持つ（記録するときに 50+15×値 にする）。率や重みは、ここで決めた値（出典なし）。
//
// 能力の順は、統率・攻め・守り・奇襲・統治・外交・野心。
#include "crown.h"

namespace {
enum { LEAD, ATT, DEF, CUN, ADM, DIP, AMB };
constexpr int64_t LEAST = 5;                                               // この広さ（マス）から家臣を持つ
constexpr int Q = 9, SEAT[Q] = {0, 1, 1, 1, 1, 2, 2, 2, 2};
constexpr double R[7] = {0.3, 0.3, 0.3, 0.3, 0.3, 0.3, 0.2};               // 親子の相関

bool wanted(int64_t n, int q) {                                            // 広さ n の国に、席 q があるか
    if (q == 0) return n >= LEAST;
    return q < 5 ? n >= LEAST && q - 1 < std::min<int64_t>(1 + n / 15, 4) : q - 5 < std::min<int64_t>(n / 12, 4);
}
bool on(const State& w, int64_t s, int64_t q) { return w.court_id[s * Q + q] >= 0; }
const float* able(const State& w, int64_t s, int64_t q) { return w.court_ab + (s * Q + q) * 7; }
}  // namespace

// 席に人を入れる。戻り値: 人の番号
int64_t court::put(State& w, int64_t s, int64_t q, int64_t folk, int64_t cell, const Old* old) {
    Rng& g = w.court_rng;
    double a[7];
    for (double& x : a) x = g.normal();
    int64_t house, gen = 1, up = -1;
    if (old) {
        for (int i = 0; i < 7; i++) a[i] = R[i] * old->ab[i] + std::sqrt(1 - R[i] * R[i]) * a[i];
        house = old->house, gen = old->gen + 1, up = old->id;
    } else {
        house = w.court_houses.size();
        w.court_houses.push_back({w.uid[s], w.y, w.cell[cell], folk});
    }
    const int k = SEAT[q];
    a[k == 1 ? LEAD : ADM] += 0.4;                                         // 役目に向いた者が選ばれる
    for (double& x : a) x = clip(x, -2.5, 2.5);
    double age = clip(g.normal(38, 8), 20, 62);
    int64_t at = s * Q + q, i = w.court_people.size();
    w.court_id[at] = i;
    for (int j = 0; j < 7; j++) w.court_ab[at * 7 + j] = (float)a[j];
    w.court_age[at] = (float)age, w.court_house[at] = house, w.court_folk[at] = folk, w.court_seat[at] = cell;
    w.court_loy[at] = (float)clip(0.62 + g.normal(0, 0.12) - 0.05 * a[AMB], 0.05, 1);
    w.court_fame[at] = 0, w.court_kin[at] = false;
    Person p;
    p.uid = w.uid[s], p.role = k, p.from = w.y * 12 + w.mon, p.born = w.y - (int64_t)age, p.house = house, p.gen = gen, p.up = up, p.folk = folk;
    for (int j = 0; j < 7; j++) p.ab[j] = (int64_t)clip(50.5 + 15 * a[j], 1, 99);
    p.loy = (int64_t)(w.court_loy[at] * 100.0f);
    w.court_people.push_back(p);
    return i;
}

// 国号が替わった。仕えている人の記録を、新しい国の分に分ける
void court::rename(State& w, int64_t s) {
    for (int q = 0; q < Q; q++) {
        if (!on(w, s, q)) continue;
        int64_t i = w.court_id[s * Q + q], now = w.court_people.size();
        Person p = w.court_people[i];
        leave(w, s, q, 10);
        p.uid = w.uid[s], p.from = w.y * 12 + w.mon, p.same = i;
        w.court_people.push_back(p);
        w.court_id[s * Q + q] = now;
    }
}

// 席を空ける。row: 君主になったときの、君主の記録の行
void court::leave(State& w, int64_t s, int64_t q, int64_t why, int64_t row) {
    int64_t at = s * Q + q, i = w.court_id[at];
    if (i >= 0) {
        Person& p = w.court_people[i];
        p.to = w.y * 12 + w.mon, p.loy = (int64_t)(w.court_loy[at] * 100.0f), p.out = why, p.row = row;
    }
    w.court_id[at] = -1;
}

void court::close(State& w, int64_t s, int64_t why) {
    for (int q = 0; q < Q; q++)
        if (on(w, s, q)) leave(w, s, q, why);
    w.court_risk[s] = 1, w.court_danger[s] = -1;
}

// 乱数は、値の種類ごとに全部の国の分をまとめて引く。順を変えると、同じ種でも別の歴史になる
void court::year(State& w, int64_t) {
    Rng& g = w.court_rng;
    Ints a;
    for (int64_t s : alive_ones(w)) {
        bool any = w.n[s] >= LEAST;
        for (int q = 0; q < Q; q++) any |= on(w, s, q);
        if (any) a.push_back(s);
    }
    if (a.empty()) return;
    std::vector<float> nat(a.size() * Q);
    for (size_t i = 0; i < a.size(); i++) {
        int64_t s = a[i];
        for (int q = 0; q < Q; q++) {
            int64_t at = s * Q + q;
            w.court_age[at] += on(w, s, q);
            w.court_fame[at] *= 0.96f;
            nat[i * Q + q] = 0.015f + 0.0007f * std::exp(0.072f * w.court_age[at]);
            bool alien = w.court_folk[at] != w.rul[s];
            double goal = 0.60 + 0.55 * (w.leg[s] - 0.5) - 0.10f * able(w, s, q)[AMB] + 0.15 * w.court_kin[at] - 0.12 * alien * (1 - 0.3f * w.rulers_eff[s * 6 + 4]) - 0.25 * (w.eco_paid[s] < 0.7) - 0.10 * (w.civ[s] > 0);
            float loy = w.court_loy[at];
            w.court_loy[at] = (float)clip(loy + 0.15 * (goal - loy) + g.normal(0, 0.03), 0.02, 1);
        }
    }
    for (int64_t s : a)
        for (int q = 0; q < Q; q++) {
            double u = g.random();
            w.court_kin[s * Q + q] |= on(w, s, q) && u < 0.012;            // 君主の家と婚姻する
        }
    std::vector<double> u(a.size() * Q);
    for (double& x : u) x = g.random();
    for (size_t i = 0; i < a.size(); i++)
        for (int q = 0; q < Q; q++) {
            int64_t s = a[i], k = i * Q + q, at = s * Q + q;
            const float age = w.court_age[at];
            const bool want = wanted(w.n[s], q);
            if (!on(w, s, q) || (want && !(u[k] < nat[k]) && !(age > 72))) continue;
            Old old;
            std::copy_n(able(w, s, q), 7, old.ab.begin());
            old.id = w.court_id[at], old.house = w.court_house[at], old.gen = w.court_people[old.id].gen;
            leave(w, s, q, !want ? 9 : u[k] >= nat[k] ? 3 : age > 68 ? 2 : 1);
            if (want && g.random() < 0.55)                                 // 同じ家の者が、役目を継ぐ
                put(w, s, q, w.court_folk[at], SEAT[q] == 2 && w.own[w.court_seat[at]] == s ? w.court_seat[at] : w.cap[s], &old);
        }
    for (int64_t s : a)
        for (int q = 0; q < Q; q++) {
            if (!wanted(w.n[s], q) || on(w, s, q)) continue;
            int64_t c = w.cap[s];
            if (SEAT[q] == 2) {                                            // 長官は、都とほかの長官から離れた、人の多い土地に置く
                Ints o{c};
                for (int j = 5; j < Q; j++)
                    if (on(w, s, j)) o.push_back(w.court_seat[s * Q + j]);
                double top = 0;
                int64_t best = -1;
                for (int64_t k : nations::cells_of(w, s)) {
                    double d = INFINITY;
                    for (int64_t x : o) {
                        double e[3];
                        for (int j = 0; j < 3; j++) e[j] = w.pos[k * 3 + j] - w.pos[x * 3 + j];
                        d = std::min(d, std::sqrt(dot3(e, e)));
                    }
                    d *= std::sqrt(w.eco_N[k]);
                    if (best < 0 || d > top) best = k, top = d;
                }
                if (best < 0) continue;
                c = best;
            }
            int64_t folk = g.random() < 0.35 ? w.folk_dom[c] : w.rul[s];
            put(w, s, q, folk >= 0 ? folk : w.folk_dom[c], c);
        }
    weigh(w, a);
}

// 家臣のあぶなさ。正統性や給料は、廃位の率（rulers.cpp）に直接入っているので、忠誠からその分を引いて見る
void court::weigh(State& w, const Ints& a) {
    const size_t n = a.size();
    std::vector<double> top(n), some, x(n), xs, wt;
    Ints who(n, -1);
    for (size_t i = 0; i < n; i++) {
        int64_t s = a[i];
        double less = 0.55 * (w.leg[s] - 0.5) - 0.25 * (w.eco_paid[s] < 0.7) - 0.10 * (w.civ[s] > 0);
        for (int q = 0; q < Q; q++) {
            if (!on(w, s, q)) continue;
            const float* b = able(w, s, q);
            double loy = w.court_loy[s * Q + q] - less;
            double t = std::exp(0.45f * b[AMB] + 0.25f * b[LEAD] + 0.6f * w.court_fame[s * Q + q]) * clip(1.25 - loy, 0.1, 1.2);
            if (who[i] < 0 || t > top[i]) who[i] = q, top[i] = t;
        }
        if (who[i] >= 0) some.push_back(top[i]);
    }
    if (!some.empty()) w.court_base += 0.05 * (np_median(some) - w.court_base);
    for (size_t i = 0; i < n; i++) {
        x[i] = clip(np_pow(std::max(top[i], 1e-3) / w.court_base, 0.5), 0.5, 2.0);
        if (who[i] < 0) continue;
        double v = std::exp(-2.2 * (w.leg[a[i]] - 0.5)) * (w.rulers_fell[a[i]] ? 1.6 : 1.0);
        wt.push_back(v), xs.push_back(x[i] * v);
    }
    if (!some.empty()) w.court_even += 0.05 * (np_sum(xs) / np_sum(wt) - w.court_even);
    for (size_t i = 0; i < n; i++) {
        int64_t s = a[i], k = 0;
        w.court_risk[s] = who[i] >= 0 ? x[i] / w.court_even : 1;
        w.court_danger[s] = who[i];
        float v = -9;
        for (int q = 1; q < 5; q++) {
            if (!on(w, s, q)) continue;
            const float* b = able(w, s, q);
            k++, v = std::max(v, 0.45f * b[LEAD] + 0.35f * b[ATT] + 0.35f * b[DEF]);
        }
        static const double M[] = {0, 0.27, 0.65, 0.86, 1.0};              // 人数が多いほど、一番強い人の平均は上がる。その分を引く
        w.court_arm[s] = k ? v - M[k] : 0;
    }
}

// 戦争の手がら。q がなければ、一番の将軍
void court::praise(State& w, int64_t s, double v, int64_t q) {
    if (q < 0) q = best(w, s, {LEAD, ATT});
    if (q < 0) return;
    float& f = w.court_fame[s * Q + q];
    f = clipf(f + (float)v, 0, 3);
}

// 君主が倒され、一族の別の者が立った。くわだてた家臣は、処刑されることがある
void court::purge(State& w, int64_t s) {
    int64_t q = w.court_danger[s];
    if (q >= 0 && on(w, s, q) && w.court_rng.random() < 0.6) {
        leave(w, s, q, 5);
        w.court_danger[s] = -1, w.court_risk[s] = 1 / w.court_even;
    }
}

// 役目の中で、能力 what の合計が一番高い人の席。いなければ -1
int64_t court::best(const State& w, int64_t s, const Ints& what, int64_t role, const Ints& but) {
    int64_t r = -1;
    float top = 0;
    for (int q = 0; q < Q; q++) {
        if (SEAT[q] != role || !on(w, s, q) || std::count(but.begin(), but.end(), q)) continue;
        std::vector<float> v;
        for (int64_t k : what) v.push_back(able(w, s, q)[k]);
        float x = np_sum(v);
        if (r < 0 || x > top) r = q, top = x;
    }
    return r;
}

// 位を奪う者。戻り値: 席（いなければ -1）
int64_t court::usurper(State& w, int64_t s) {
    Ints k;
    std::vector<double> p;
    for (int q = 0; q < Q; q++) {
        if (!on(w, s, q)) continue;
        const float* b = able(w, s, q);
        float x = std::exp(0.9f * b[AMB] + 0.4f * b[LEAD] + 0.8f * w.court_fame[s * Q + q]) * clipf(1.15f - w.court_loy[s * Q + q], 0.05f, 1.2f);
        k.push_back(q), p.push_back(x * (SEAT[q] == 1 ? 1.6 : 1.0));
    }
    if (k.empty()) return -1;
    double sum = np_sum(p);
    for (double& x : p) x /= sum;
    return k[w.court_rng.choice(p)];
}

// 土地 c が離れるとき、率いる者。その土地の長官か、忠誠の低い将軍。いなければ -1
int64_t court::rebel(State& w, int64_t s, const Ints& c) {
    for (int q = 5; q < Q; q++)
        if (on(w, s, q) && std::count(c.begin(), c.end(), w.court_seat[s * Q + q])) return q;
    int64_t r = -1;
    for (int q = 1; q < Q; q++) {
        float v = w.court_loy[s * Q + q];
        if (on(w, s, q) && v < 0.55f && (r < 0 || v < w.court_loy[s * Q + r])) r = q;
    }
    return r >= 0 && w.court_rng.random() < 0.6 ? r : -1;
}

// 家臣の能力を、君主の能力と性格（統治・軍事・外交・野心・寛容・奢侈）に直す
Ruler court::as_ruler(State& w, int64_t s, int64_t q) {
    const float* x = able(w, s, q);
    int64_t at = s * Q + q;
    Ruler r;
    r.ab = {x[ADM], 0.45f * x[LEAD] + 0.35f * x[ATT] + 0.35f * x[DEF] + 0.25f * x[CUN], x[DIP], x[AMB]};
    r.ab[4] = w.court_rng.normal();
    r.ab[5] = w.court_rng.normal();
    for (double& v : r.ab) v = clip(v, -2.5, 2.5);
    r.age = w.court_age[at], r.id = w.court_id[at], r.house = w.court_house[at];
    return r;
}
