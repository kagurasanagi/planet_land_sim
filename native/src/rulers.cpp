// 君主: 年齢・能力・性格・死と廃位・跡継ぎ・王朝。
//
// 在位と廃位の率は Kokkonen & Sundell 2014 の表1（欧州の君主961人）をもとにした:
//     長子相続 21.6年・廃位16%、選挙 12.4年・49%、年長者相続 9.1年・57%
// その後、国の寿命が短くなりすぎないように、廃位の率をどれも約2割下げた。
// 能力の親子の相関 0.3、継承戦争の率などは、ここで決めた値（出典なし）。
// 家系図は持たない。跡継ぎは、代替わりの年に初めて作る。位を奪う者と、王家が絶えたあとに選ばれる者は、家臣（court.cpp）の中から出る。
#include "crown.h"

namespace {
using Ab = std::array<double, 6>;
constexpr double H0[] = {0.0060, 0.020, 0.032, 0.050, 0.040, 0.010};       // 継承のしきたりごとの、廃位の率（1年）
constexpr double CIVIL[] = {0.04, 0.10, 0.12, 0.16, 0.30, 0.01};           // 代替わりが争いになる率
constexpr double R_AB[] = {0.3, 0.3, 0.3, 0.2, 0.2, 0.2};                  // 親子の相関
constexpr const char* EXIT[] = {"", "病没", "戦死", "暗殺", "廃位", "滅亡", "老衰"};

const char* came(int64_t how) {
    switch (how) {
    case 1: return "子が継いだ";
    case 2: return "兄弟が継いだ";
    case 4: return "選ばれて位についた";
    case 5: return "力ずくで位についた";
    case 7: return "男子がなく、娘が継いだ";
    }
    return "一族の者が継いだ";
}

// 即位したときの記録
void write(State& w, int64_t s, int64_t y) {
    w.rulers_row[s] = w.rulers_reign.size();
    Reign r;
    r.uid = w.uid[s], r.dyn = w.rulers_dyn[s], r.from = y, r.age = (int64_t)w.rulers_age[s], r.sex = w.rulers_sex[s];
    for (int i = 0; i < 6; i++) r.ab[i] = std::clamp<int64_t>((int64_t)(50.5 + 15 * (double)w.rulers_ab[s * 6 + i]), 1, 99);
    r.how = w.rulers_how[s], r.gen = w.rulers_gen[s], r.folk = w.rul[s], r.form = w.form[s], r.month = w.mon, r.who = w.rulers_who[s];
    w.rulers_reign.push_back(r);
}

// 王朝が力ずくで替わったとき、国号ごと替わる率
double fresh_start(const State& w, int64_t s, int64_t y) { return w.par_renew * std::min((y - w.born[s]) / 200.0, 2.0); }
}  // namespace

// ---- 人 ----
Ab rulers::fresh(State& w, bool founder) {
    Rng& g = w.rulers_rng;
    Ab a;
    for (double& x : a) x = g.normal();
    if (founder)
        for (int i : {1, 1, 3, 3}) a[i] = std::max(a[i], g.normal());
    for (double& x : a) x = clip(x, -2.5, 2.5);
    return a;
}

Ab rulers::child(State& w, int64_t s) {
    Ab a;
    for (int i = 0; i < 6; i++) a[i] = clip(R_AB[i] * w.rulers_ab[s * 6 + i] + std::sqrt(1 - R_AB[i] * R_AB[i]) * w.rulers_rng.normal(), -2.5, 2.5);
    return a;
}

// k 人の中で、統治と外交の合計が一番高い人
Ab rulers::best(State& w, int64_t k, int64_t like) {
    Ab r{};
    for (int64_t i = 0; i < k; i++) {
        Ab a = like < 0 ? fresh(w) : child(w, like);
        if (!i || a[0] + a[2] > r[0] + r[2]) r = a;
    }
    return r;
}

void rulers::new_dynasty(State& w, int64_t s, int64_t y, int64_t house) {
    w.rulers_dyn[s] = w.rulers_dynasty.size(), w.rulers_gen[s] = 1, w.rulers_from_[s] = y;
    w.rulers_dynasty.push_back({w.uid[s], y, w.rul[s], w.cap[s], house});
}

// 新しい君主
void rulers::crown(State& w, int64_t s, int64_t y, const Ab& ab, double age, int64_t how, const Crown& o) {
    close(w, s, y);
    for (int i = 0; i < 6; i++) w.rulers_ab[s * 6 + i] = (float)ab[i];
    w.rulers_age[s] = (float)age, w.rulers_acc[s] = y, w.rulers_sex[s] = o.sex, w.rulers_son[s] = o.son;
    w.rulers_regent[s] = age < 16;
    w.rulers_how[s] = how, w.rulers_who[s] = o.who;
    refresh(w, {s});
    if (w.n[s] >= 3) write(w, s, y);
}

// マス2つの小国は、君主の記録を残さない。3つになった時から残す
void rulers::enroll(State& w, int64_t y) {
    for (int64_t s : alive_ones(w))
        if (w.rulers_row[s] < 0 && w.n[s] >= 3) write(w, s, y);
}

// 実際に効く能力: 摂政、老い、議会、宰相の助けを入れる
void rulers::refresh(State& w, const Ints& a) {
    static const double CON[] = {0.1, 0.1, 0.4, 0.3, 1, 0.5};              // 議会のある国では、君主の能力は効きにくい
    for (int64_t s : a) {
        float ab[6];
        for (int i = 0; i < 6; i++) ab[i] = w.rulers_regent[s] ? (i < 3 ? -0.4f : 0.0f) : w.rulers_ab[s * 6 + i];
        ab[1] -= 0.03f * std::max(w.rulers_age[s] - 60, 0.0f);
        if (w.con[s])
            for (int i = 0; i < 6; i++) ab[i] = (float)(ab[i] * CON[i]);
        bool has = w.court_id[s * 9] >= 0;
        const float* c = w.court_ab + s * 63;
        ab[0] += 0.30f * (has ? c[4] : 0.0f);
        ab[2] += 0.30f * (has ? c[5] : 0.0f);
        std::copy_n(ab, 6, w.rulers_eff + s * 6);
    }
}

void rulers::close(State& w, int64_t s, int64_t y, int64_t why) {
    int64_t k = w.rulers_row[s];
    if (k >= 0 && w.rulers_reign[k].to < 0) {
        Reign& r = w.rulers_reign[k];
        r.to = y, r.out = why, r.last = w.mon;
    }
    w.rulers_row[s] = -1;
}

// 建国の祖。who: もとの国の家臣だった人
void rulers::found(State& w, int64_t s, int64_t y, int64_t how, int64_t like, const Ruler* who) {
    Rng& g = w.rulers_rng;
    if (like < 0) {
        w.rulers_fem[s] = g.random() < 0.35;
        w.rulers_poly[s] = g.random() < 0.40;
        static const int64_t KIND[] = {3, 2, 0};
        w.rulers_succ[s] = KIND[g.choice({0.45, 0.3, 0.25})];
    } else
        w.rulers_fem[s] = w.rulers_fem[like], w.rulers_poly[s] = w.rulers_poly[like], w.rulers_succ[s] = w.rulers_succ[like];
    if (elected(w.form[s])) w.rulers_succ[s] = 5;
    else if (w.form[s] == KHAN) w.rulers_succ[s] = 4;
    else if (w.rulers_succ[s] >= 4) w.rulers_succ[s] = 3;
    w.rulers_fell[s] = false;
    Ruler r;
    if (who) r = *who;
    else {
        r.ab = fresh(w, true);
        r.age = g.normal(36, 7);
    }
    new_dynasty(w, s, y, r.house);
    bool son = g.random() < 0.6;
    crown(w, s, y, r.ab, r.age, how, {.son = son, .who = r.id});
}

// ---- 1年 ----
// 死と代替わり。1年ぶんの率でまとめて引き、起きる月を割りあてる
void rulers::year(State& w, int64_t y) {
    Rng& g = w.rulers_rng;
    Ints a = alive_ones(w), k;
    auto keep = [](Ints& v, auto f) { v.erase(std::remove_if(v.begin(), v.end(), [&](int64_t s) { return !f(s); }), v.end()); };
    for (int64_t s : a) {
        w.rulers_age[s] += 1;
        w.rulers_regent[s] &= w.rulers_age[s] < 16;
        double u = g.random();
        w.rulers_son[s] |= w.rulers_age[s] > 35 && u < 0.06;
    }
    refresh(w, a);
    keep(a, [&](int64_t s) { return w.wars_lordk[s] != 3; });              // 同じ君主をいただく国は、もとの国の代替わりに従う
    for (int64_t s : a)
        if (w.n[s] < 3 && w.rulers_row[s] < 0) k.push_back(s);
    keep(k, [&](int64_t) { return g.random() < 1.0 / 14; });               // 小国の代替わりは、まとめて引く
    for (int64_t s : k)
        for (int i = 0; i < 6; i++) w.rulers_ab[s * 6 + i] = (float)clip(g.normal(), -2.5, 2.5);
    for (int64_t s : k) {
        w.rulers_age[s] = (float)g.normal(32, 8);
        w.rulers_acc[s] = y, w.rulers_how[s] = elected(w.form[s]) ? 4 : 3, w.hand[s] = w.now(), w.rulers_regent[s] = false;
    }
    refresh(w, k);
    keep(a, [&](int64_t s) { return w.n[s] >= 3 || w.rulers_row[s] >= 0; });

    struct Rate { int64_t s; double nat, war, tot; };
    std::vector<Rate> hit;
    for (int64_t s : a) {
        float age = w.rulers_age[s];
        float nat = age < 15 ? 0.02f : 0.015f + 0.0007f * std::exp(0.072f * age);
        double war = (w.atwar[s] ? w.form[s] == KHAN ? 0.02 : 0.012 : 0.0) * (w.armies_field[s] > 0 ? 0.25 : 1.0) * (age >= 16) * !w.rulers_sex[s];
        // 倒された国ほどまた倒されやすく、家臣のあぶなさの差が率を押し上げるので、最後の 0.85 でその分を引く
        double dep = H0[w.rulers_succ[s]] * std::exp(-2.2 * (w.leg[s] - 0.5)) * (w.rulers_fell[s] ? 1.6 : 1.0) * (w.rulers_son[s] ? 0.65 : 1.25)
            * (w.con[s] ? 0.5 : 1.0) * std::exp(0.25 * (w.eco_elite[s] - 1)) * (w.civ[s] > 0 ? 1.5 : 1.0) * w.court_risk[s] * 0.85;
        double tot = nat + war + dep;
        if (g.random() < 1 - std::exp(-tot)) hit.push_back({s, nat, war, tot});
    }
    std::vector<double> u;
    for (auto& r : hit) u.push_back(g.random() * r.tot);
    for (size_t i = 0; i < hit.size(); i++) {
        const Rate& r = hit[i];
        int why = u[i] < r.nat ? (w.rulers_age[r.s] > 72 ? 6 : 1) : u[i] < r.nat + r.war ? 2 : g.random() < 0.4 ? 3 : 4;
        w.later(r.s, ACT_end, {(double)r.s, (double)why});
    }
    // 継承のしきたりが変わる
    keep(a, [&](int64_t s) {
        double x = g.random();
        return w.alive[s] && y > 2500 && w.wri[s] > 0.3 && x < 0.0001 + 0.0008 * w.law[s];
    });
    for (int64_t s : a)
        if (is_in(w.rulers_succ[s], {2, 3}) && !elected(w.form[s]) && w.form[s] != KHAN) {
            w.rulers_succ[s] = w.form[s] == EMPIRE || w.rulers_poly[s] ? 1 : 0;
            w.later(s, ACT_law, {(double)s});
        }
}

// 君主が位を去る。上の国の君主が兼ねている国は、そちらの代替わりに従う
void rulers::end(State& w, int64_t s, int64_t y, int64_t why) {
    if (w.wars_lordk[s] == 3) return;
    int64_t fight = succeed(w, s, y, why);
    if (fight) nations::quarrels(w, {{s, fight}}, y);
}

int64_t rulers::succeed(State& w, int64_t s, int64_t y, int64_t why) {
    Rng& g = w.rulers_rng;
    int64_t how = -1, sc = w.rulers_succ[s], fight = 0;
    const int64_t n = w.n[s];
    const double age = w.rulers_age[s];
    bool again = false, sex = false;
    Ruler r;                                                               // 新しい君主
    double& a2 = r.age;
    close(w, s, y, why);
    const bool forced = why == 3 || why == 4;
    w.hand[s] = w.now();
    if (why == 3) nations::event(w, y, "暗殺", {.a = s, .cell = w.cap[s]});
    else if (why == 2) nations::event(w, y, "戦死", {.a = s, .cell = w.cap[s]});
    if (forced && sc != 5) {
        double x = g.random(), inner = is_in(sc, {0, 1, 2}) ? 0.7 : 0.85;
        if (x < 0.80 && g.random() < inner) {                              // 一族の別の者を立てる
            r.ab = child(w, s);
            a2 = g.normal(30, 8), how = 3;
            w.rulers_gen[s]++;
            court::purge(w, s);
        } else {                                                           // 臣下が奪う
            bool renew = false;
            if (is_in(w.form[s], {CHIEF, KING, DUCHY, MARCH}) && n <= 8 && g.random() < (w.port[s] ? 0.25 : 0.04)) {
                nations::set_form(w, s, REPUBLIC, y);
                w.rulers_succ[s] = sc = 5;
                r.ab = fresh(w);
                a2 = g.normal(56, 8), how = 4;
            } else {
                int64_t q = court::usurper(w, s);
                if (q >= 0) r = court::as_ruler(w, s, q);
                else {
                    r.ab = fresh(w, true);
                    a2 = g.normal(40, 7);
                }
                how = 5;
                if (q >= 0) {
                    court::leave(w, s, q, 6, w.rulers_reign.size());
                    for (int i = 0; i < 9; i++) w.court_loy[s * 9 + i] = std::max(w.court_loy[s * 9 + i] - 0.10f, 0.05f);
                }
                w.leg[s] = std::min(w.leg[s], 0.35);
                w.eco_elite[s] *= 0.65;
                if (is_in(sc, {0, 1}) && g.random() < 0.15) w.rulers_succ[s] = sc = g.integers(2) ? 3 : 2;
                renew = n >= 3 && g.random() < fresh_start(w, s, y);
                if (renew) nations::renew(w, s, y);
            }
            new_dynasty(w, s, y, r.house);
            if (!renew && how == 5) nations::event(w, y, "王朝交代", {.a = s, .cell = w.cap[s]});
            else if (!renew) nations::event(w, y, "共和制", {.a = s, .cell = w.cap[s], .hint = "君主を倒した後、町の有力者が選んだ元首が治めた"});
            if (how == 5 && x > 0.86) fight = 2;
            if (how == 5 && g.random() < 0.25) nations::move_capital(w, s, y, 0.0);
        }
        w.rulers_fell[s] = true;
    } else {
        w.rulers_fell[s] = forced;
        const bool son = w.rulers_son[s], line = sc == 0 || sc == 1;       // line: 子へ継ぐしきたり
        const int64_t kids = sc != 5 ? son + g.poisson((w.rulers_poly[s] ? 2.3 : 0.8) * clip((age - 18) / 25, 0, 1.2)) : 0;
        const double first = std::max(age - (17 + g.gamma(2, 5)), son ? 1.0 : -9.0);      // 一番上の子の年齢
        const double x = g.random();
        if (sc == 5) {
            r.ab = best(w, 2);
            a2 = clip(g.normal(59, 8), 35, 82), how = 4;
        } else if (line && kids && first > 0) {
            r.ab = child(w, s);
            a2 = first, how = 1;
            if (sc == 1 && kids > 1 && g.random() < 0.7) {
                Ab b = child(w, s);
                if (b[0] + b[2] > r.ab[0] + r.ab[2]) r.ab = b, a2 = std::max(first - g.gamma(2, 2), 1.0);
            }
            if (w.rulers_fem[s] && g.random() < 0.10) how = 7, sex = true; // 息子がなく、娘が継ぐ
        } else if (line && w.rulers_fem[s] && x < 0.40 && first > 0) {
            r.ab = child(w, s);
            a2 = first, how = 7, sex = true;
        } else if (line && x < 0.70) {
            r.ab = child(w, s);
            a2 = clip(age + g.normal(-6, 9), 3, 70), how = x < 0.42 ? 2 : 3;
        } else if (sc == 2) {
            r.ab = best(w, 2, x < 0.35 ? s : -1);
            a2 = clip(g.normal(x > .25 ? 33 : 24, 8), 8, 70), how = x < 0.25 ? 1 : x < 0.35 ? 2 : 4;
            if (x > 0.80) {
                new_dynasty(w, s, y);
                how = 4, again = true;
            }
        } else if (sc == 3) {
            r.ab = child(w, s);
            a2 = clip(g.normal(37, 9), 10, 72), how = x < 0.22 ? 1 : x < 0.46 ? 2 : 3;
        } else if (sc == 4) {
            for (int i = 0; i < 3; i++) {
                Ab c = child(w, s);
                if (!i || c[1] > r.ab[1]) r.ab = c;
            }
            a2 = clip(g.normal(33, 8), 16, 65), how = x < 0.5 ? 1 : 3;
        }
        if (how < 0) {                                                     // 家が絶えた
            nations::Join heir = nations::union_(w, s, y);
            if (heir == nations::MERGED) return 0;
            if (heir == nations::PERSONAL) return share(w, s, y), 0;
            int64_t q = court::usurper(w, s);                              // 有力な家臣が、位に選ばれる
            if (q >= 0) r = court::as_ruler(w, s, q);
            else {
                r.ab = fresh(w);
                a2 = g.normal(36, 8);
            }
            how = 4;
            new_dynasty(w, s, y, r.house);
            if (q >= 0) court::leave(w, s, q, 6, w.rulers_reign.size());
            again = true;
            nations::event(w, y, "断絶", {.a = s, .cell = w.cap[s]});
            w.leg[s] = std::min(w.leg[s], 0.40);
        } else
            w.rulers_gen[s] += !again;
        a2 = std::max(a2, 0.0);
        double p = CIVIL[sc] * (a2 >= 16 ? 1 : 1.6) * (how == 1 ? 1 : 1.4) * std::exp(-1.5 * (w.leg[s] - 0.5)) * (0.4 + 0.6 * std::min(n / 30.0, 1.0));
        if (g.random() < std::min(p, 0.8)) fight = 1;
        if (a2 < 16) w.leg[s] -= 0.08;
    }
    if (is_in(how, {3, 7}) && !forced && unions::inherit(w, s, y, how)) return 0;      // 婚姻でつながる国の君主が、位を兼ねる
    bool son = g.random() < clip((a2 - 18) / 22, 0, 0.75);
    crown(w, s, y, r.ab, std::max(a2, 0.0), how, {sex, son, r.id});
    for (int64_t t = 0; t < w.S; t++)
        if (w.wars_lord[t] == s && w.wars_lordk[t] == 3 && w.alive[t]) share(w, t, y);
    if (n >= 12 || how == 7 || a2 < 10)
        nations::event(w, y, a2 < 10 ? Kind("幼君") : sex ? Kind("女王") : Kind("即位"), {.a = s, .cell = w.cap[s], .val = (double)w.rulers_row[s], .hint = std::string("先代が") + EXIT[why] + "。" + came(how)});
    return fight;
}

// 同君連合: 上の国の君主が、この国の君主を兼ねる
void rulers::share(State& w, int64_t s, int64_t y) {
    int64_t l = w.wars_lord[s];
    w.rulers_dyn[s] = w.rulers_dyn[l], w.rulers_gen[s] = w.rulers_gen[l];
    Ab ab;
    for (int i = 0; i < 6; i++) ab[i] = w.rulers_ab[l * 6 + i];
    crown(w, s, y, ab, w.rulers_age[l], 6, {w.rulers_sex[l], w.rulers_son[l]});
    w.hand[s] = w.now();
}
