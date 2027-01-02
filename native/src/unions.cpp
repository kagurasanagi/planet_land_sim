// 国どうしの結びつき: 公国と侯国、同君連合と連合王国、連邦と合衆国。
//
// 公国・侯国  5マス（約6万km²）より小さい国は侯国、14マス（約17万km²）より小さい国は公国を名のる。広がったり、主君に認められたりすると格が上がる。
//             王や皇帝が、遠い地方を長官に任せてできる国（封土）もある。封土は税と兵を主君に出し、主君が弱ると離れる。
// 同君連合    同じ君主をいただく、別々の国。君主の家が絶えたとき、女王が結婚したとき、遠い親族が位を求めたときに起きる。
// 連合王国    同君連合が続き、民族や宗教が近いと、一つの国になる。もとの国は「州」として残り、法・議会・軍を別に持つことがある。
// 連邦        同じ敵をおそれる同盟が続いた国々、一緒に独立した国々、割れる代わりに地方へ力を分けた国。外交と軍を共同で持つ。
// 合衆国      連邦のうち、君主を持たない国だけが集まり、印刷が広まったあとにできたもの。
//
// 州（units）は、国の中の区切り。税・兵の取り分は、中央の力（0〜1）で決まる。率や重みは、すべてここで決めた値（出典なし）。
//
// 短い claims と modern は shared.cpp にある。
#include "crown.h"
#include "pyset.h"
#include "text.h"

namespace {
constexpr const char* RISE[] = {"治める土地が広がった", "治める土地が広がり、まわりの国に王と認められた", "主君が、王を名のることを許した"};
constexpr const char* JOINED[] = {"同じ強国にそなえた同盟が長く続き、外交と軍を一つにした", "同じ国からの独立を一緒に勝ちとった"};

void drop(State& w, int64_t i) {
    w.unions_units[i].to = w.y;
    for (int64_t c = 0; c < w.K; c++)
        if (w.unions_unit[c] == i) w.unions_unit[c] = -1;
}
Ints sizes(const State& w) {                                               // 州ごとのマスの数
    Ints n(w.unions_units.size());
    for (int64_t c = 0; c < w.K; c++)
        if (w.unions_unit[c] >= 0) n[w.unions_unit[c]]++;
    return n;
}
// 民族と宗教の近さ
double fits(const State& w, int64_t s, int64_t t) {
    return folk::near(w, w.rul[s], w.rul[t]) + 0.5 * faith::near(w, w.faith_sf[s], w.faith_sf[t]) - faith::clash(w, w.faith_sf[s], w.faith_sf[t]);
}
std::vector<double> act(double a, const Ints& m) {                         // 予定の引数: a と、国の並び
    std::vector<double> r{a};
    r.insert(r.end(), m.begin(), m.end());
    return r;
}
}  // namespace

// ---- 州 ----
Ints unions::mine(const State& w, int64_t s) {
    Ints r;
    if (is_in(w.form[s], {FED, USA, UNITED, EMPIRE}))
        for (size_t i = 0; i < w.unions_units.size(); i++)
            if (w.unions_units[i].to < 0 && w.unions_units[i].uid == w.uid[s]) r.push_back(i);
    return r;
}

// cap: 中心のマス。-1 なら、一番人の多いマス
int64_t unions::add(State& w, int64_t s, const Ints& c, int64_t was, int64_t law, int64_t parl, int64_t army, int64_t cap) {
    if (cap < 0) {
        cap = c.at(0);
        for (int64_t i : c)
            if (w.eco_N[i] > w.eco_N[cap]) cap = i;
    }
    int64_t i = w.unions_units.size();
    w.unions_units.push_back({w.uid[s], was, w.y, -1, w.cell[cap], law, parl, army});
    for (int64_t x : c) w.unions_unit[x] = i;
    return i;
}

// 国号が替わり、国の番号も替わる。州の記録は、いったん終えて、新しい番号で続ける
void unions::rename(State& w, int64_t old, int64_t now) {
    for (size_t i = 0, n = w.unions_units.size(); i < n; i++) {
        Unit r = w.unions_units[i];
        if (r.to >= 0 || r.uid != old) continue;
        w.unions_units[i].to = w.y;
        for (int64_t c = 0; c < w.K; c++)
            if (w.unions_unit[c] == (int64_t)i) w.unions_unit[c] = w.unions_units.size();
        r.uid = now, r.from = w.y;
        w.unions_units.push_back(r);
    }
}

// 土地の出入りに合わせて、州の区切りを直す
void unions::tidy(State& w, int64_t y) {
    auto& units = w.unions_units;
    int32_t* unit = w.unions_unit;
    Ints live;
    for (size_t i = 0; i < units.size(); i++)
        if (units[i].to < 0) live.push_back(i);
    if (!live.empty()) {
        std::map<int64_t, int64_t> at;
        for (int64_t s : alive_ones(w)) at[w.uid[s]] = s;
        Ints seat(units.size(), -9);
        for (int64_t i : live)
            if (auto p = at.find(units[i].uid); p != at.end()) seat[i] = p->second;
        for (int64_t c = 0; c < w.K; c++)
            if (unit[c] >= 0 && w.own[c] != seat[unit[c]]) unit[c] = -1;
        Ints n = sizes(w);
        for (int64_t i : live)
            if (n[i] == 0 || seat[i] < 0) drop(w, i);
        PySet who;                                                         // 州が1つになった国が2つ以上あると、この順が乱数の順になる
        for (int64_t v : seat)
            if (v >= 0) who.add(v);
        for (int64_t s : who.list()) {
            Ints c, u;
            for (int64_t i = 0; i < w.K; i++)
                if (w.own[i] == s && unit[i] < 0) c.push_back(i);          // 新しく得た土地は、近い州に入る
            for (int64_t i : live)
                if (seat[i] == s && units[i].to < 0) u.push_back(i);
            if (u.size() < 2 && w.form[s] != EMPIRE) {
                one(w, s, y, "州がひとつだけになった");
                continue;
            }
            for (int64_t i : c) {
                double top = 0;
                int64_t best = -1;
                for (int64_t k : u) {
                    double d = dot3(w.pos + i * 3, w.pos + w.back[units[k].cell] * 3);
                    if (best < 0 || d > top) best = k, top = d;
                }
                if (best >= 0) unit[i] = best;
            }
        }
    }
    if (y % 10 == 0) {
        auto& [cell, now] = w.unions_log.data;
        int64_t n = 0;
        for (int64_t c = 0; c < w.K; c++)
            if (unit[c] != w.unions_was[c]) cell.push_back((int32_t)w.cell[c]), now.push_back(unit[c]), w.unions_was[c] = unit[c], n++;
        if (n) w.unions_log.rows.push_back({y, n});
    }
}

// 州の区切りがなくなり、一つの国になる
void unions::one(State& w, int64_t s, int64_t y, const std::string& hint) {
    for (int64_t i : mine(w, s)) drop(w, i);
    int64_t f = w.form[s];
    w.unions_force[s] = 1;
    if (f == EMPIRE) return;
    int64_t now = ::league(f) ? (w.n[s] <= 15 || f == USA ? REPUBLIC : KING) : crown_of(w.n[s]);
    nations::set_form(w, s, now, y);
    if (::league(f) && now == KING) {
        w.rulers_succ[s] = 0;
        rulers::new_dynasty(w, s, y);
        rulers::crown(w, s, y, rulers::fresh(w, true), 42, 5, {.son = true});
    }
    if (w.n[s] >= 5) nations::event(w, y, "政体", {.a = s, .cell = w.cap[s], .val = (double)now, .hint = hint});
}

// ---- 1年 ----
void unions::year(State& w, int64_t y) {
    Rng& g = w.unions_rng;
    const Ints a = alive_ones(w);
    std::vector<double> u;
    for (size_t i = 0; i < a.size(); i++) u.push_back(g.random());
    auto rise = [&](Form to, int why, auto f) {
        for (size_t i = 0; i < a.size(); i++)
            if (f(a[i], u[i])) w.later(a[i], ACT_rise, {(double)a[i], (double)to, (double)why});
    };
    rise(DUCHY, 0, [&](int64_t s, double x) { return w.form[s] == MARCH && w.n[s] > TITLES[0] && w.hold[s] > 10 && x < 0.05; });
    rise(KING, 1, [&](int64_t s, double x) { return w.form[s] == DUCHY && w.wars_lord[s] < 0 && w.n[s] > TITLES[1] && w.leg[s] > 0.45 && x < 0.05; });
    rise(KING, 2, [&](int64_t s, double x) { return w.form[s] == DUCHY && w.wars_lordk[s] == 4 && w.n[s] >= 7 && w.leg[s] > 0.6 && x < 0.0015; });
    // 封土: 遠い地方を、長官に任せる
    Ints have(w.S);
    for (int64_t s = 0; s < w.S; s++)
        if (w.wars_lordk[s] == 4 && w.wars_lord[s] >= 0) have[w.wars_lord[s]]++;
    Ints k;
    for (int64_t s : a) {
        if (!is_in(w.form[s], {KING, EMPIRE}) || w.n[s] < 30 || w.civ[s]) continue;
        bool empire = w.form[s] == EMPIRE;
        double x = g.random();
        if (have[s] < w.n[s] / (empire ? 14.0 : 30.0) && x < (empire ? 0.020 : 0.005) * std::max(1.2 - w.bur[s], 0.2)) k.push_back(s);
    }
    for (int64_t s : k) w.later(s, ACT_grant, {(double)s});
    // 同君連合
    for (int64_t s : a) {
        if (w.wars_lordk[s] != 3) continue;
        int64_t l = w.wars_lord[s];
        if (y - w.wars_lsince[s] < 35 || g.random() > 0.03) continue;
        double v = folk::near(w, w.rul[s], w.rul[l]) + 0.6 * faith::near(w, w.faith_sf[s], w.faith_sf[l]) - 0.8 * faith::clash(w, w.faith_sf[s], w.faith_sf[l]) + 0.4 * (w.n[l] > 2 * w.n[s]) + 0.5 * (w.leg[l] - 0.5);
        if ((v > 0.75 && wars::touch(w, l, s)) || v > 1.3) w.later(s, ACT_unite, {(double)s, (double)l});
        else if (v < 0.35) w.later(s, ACT_part, {(double)s, (double)l});
    }
    unions(w, y);
    if (y % 5 == 0) allies(w, y);
    independent(w, y);
    if (y % 20 == 0) w.unions_heir.keep([&](const Two&, int64_t v) { return v >= y; });
    tidy(w, y);
}

// 国の格が上がる。why: RISE の番号
void unions::rise(State& w, int64_t s, int64_t form, int64_t y, int64_t why) {
    if (!is_in(w.form[s], {MARCH, DUCHY}) || w.n[s] < TITLES[0] || (why == 2 && w.wars_lordk[s] != 4)) return;
    nations::set_form(w, s, form, y);
    w.leg[s] = std::min(w.leg[s] + 0.04, 0.95);
    nations::event(w, y, "政体", {.a = s, .cell = w.cap[s], .val = (double)form, .hint = RISE[why]});
}

// 王や皇帝が、忠誠の高い長官に、その任地を領地として与える
void unions::grant(State& w, int64_t s, int64_t y) {
    Rng& g = w.unions_rng;
    int64_t q = -1, top = -1;
    for (int i = 5; i < 9; i++) {
        int64_t c = w.court_seat[s * 9 + i];
        if (w.court_id[s * 9 + i] >= 0 && w.court_loy[s * 9 + i] > 0.5f && w.own[c] == s && c != w.cap[s] && w.dist[c] > 350 && (q < 0 || w.dist[c] > w.dist[top])) q = i, top = c;
    }
    if (q < 0 || (w.atwar[s] && g.random() < 0.5)) return;
    Ints all, c;
    std::vector<double> d;
    for (int64_t i : nations::cells_of(w, s))
        if (i != w.cap[s] && w.occ[i] < 0) all.push_back(i), d.push_back(arc_km(w.pos + i * 3, w.pos + top * 3));
    size_t most = (size_t)clip(g.normal(6, 2), 3, std::max(4.0, 0.07 * w.n[s]));
    for (int64_t i : np_argsort(d.size(), [&](int64_t i) { return d[i]; }))
        if (c.size() < most && d[i] < 700) c.push_back(all[i]);
    if (c.size() < 3 || w.free.empty()) return;
    Ruler who = court::as_ruler(w, s, q);
    court::leave(w, s, q, 12, w.rulers_reign.size());
    int64_t folk = g.random() < 0.3 ? w.folk_dom[top] : w.rul[s];
    int64_t t = nations::create(w, c, y, {.parent = s, .form = crown_of(std::min<int64_t>(c.size(), TITLES[1] - 1)), .how = 10, .rul = folk, .leg = 0.6, .who = &who});
    if (t < 0) return;
    if (w.rulers_row[t] < 0) w.court_people[who.id].row = -1;
    w.wars_fr[s * w.S + t] = w.wars_fr[t * w.S + s] = 0.4f;
    w.wars_gr[s * w.S + t] = w.wars_gr[t * w.S + s] = 0;
    wars::bind(w, t, s, 4, y);
    if (w.n[t] >= 3)
        nations::event(w, y, "封土", {.a = t, .b = s, .cell = w.cap[t], .size = w.n[s],
            .hint = std::format("都から約{:.0f}km離れた地方を、{}長官に任せた。税と兵を主君に出す", std::max(round100(arc_km(w.pos + top * 3, w.pos + w.cap[s] * 3)), 100.0), w.court_loy[s * 9 + q] > 0.65f ? "忠誠のあつい" : "力のある")});
}

// ---- 同君連合と連合王国 ----
// 代替わりのとき、婚姻でつながる国の君主が位を兼ねるか。how: 3 遠い親族が継ぐ、7 女王が立つ。戻り値: 結びついたか
bool unions::inherit(State& w, int64_t s, int64_t y, int64_t how) {
    Rng& g = w.unions_rng;
    if (elected(w.form[s]) || w.wars_lord[s] >= 0) return false;
    int64_t t = 0;
    float top = 0;
    for (int64_t i = 0; i < w.S; i++) {
        float k = w.wars_kin[s * w.S + i] * (w.alive[i] && w.wars_lord[i] < 0 && w.wars_war[s * w.S + i] == 0 && !elected(w.form[i]));
        if (!i || k > top) t = i, top = k;
    }
    if (top < 0.2f || t == s) return false;
    if ((float)g.random() < (how == 7 ? 0.45f : 0.12f) * top) {
        int64_t up = w.n[t] >= w.n[s] ? t : s, lo = up == t ? s : t;
        if (std::count(w.wars_lord, w.wars_lord + w.S, lo) && g.random() < 0.5) return false;
        wars::bind(w, lo, up, 3, y);
        if (w.wars_lord[lo] != up) return false;
        nations::event(w, y, "合同", {.a = up, .b = lo, .cell = w.cap[lo], .hint = how == 7 ? "女王が、婚姻でつながる国の君主と結婚した" : "直系の跡継ぎがなく、婚姻でつながる国の君主が、親族として継いだ"});
        rulers::share(w, lo, y);
        return true;
    }
    w.unions_heir[{w.uid[t], w.uid[s]}] = y + 12;                          // 位を継ぐ権利を言い立てる
    return false;
}

// 同君連合の2国が、一つの国になる
void unions::unite(State& w, int64_t s, int64_t l, int64_t y) {
    Rng& g = w.unions_rng;
    if (w.wars_lord[s] != l || w.wars_lordk[s] != 3 || !w.alive[l] || at_war(w, s)) return;
    if (!is_in(w.form[l], {KING, DUCHY, MARCH, UNITED, EMPIRE})) return;
    const bool empire = w.form[l] == EMPIRE;
    if (mine(w, l).empty()) {
        add(w, l, nations::cells_of(w, l), w.uid[l], 1, w.con[l], 1, w.cap[l]);
        w.unions_since[l] = y, w.unions_force[l] = 0.75;
    }
    const Ints c = nations::cells_of(w, s);
    const int64_t was = w.uid[s], cap = w.cap[s];
    const bool law = g.random() < 0.7;
    const bool parl = w.con[s] || g.random() < 0.25;
    const bool army = w.n[s] > 0.5 * w.n[l] && g.random() < 0.6;
    wars::unbind(w, s, y);
    nations::event(w, y, "連合王国", {.a = l, .b = s, .cell = cap, .size = w.n[l] + w.n[s],
        .hint = std::format("{:.0f}年のあいだ同じ君主をいただき、民族か宗教が近い。", y - w.wars_lsince[s]) + (law ? "もとの国の法は残した" : "法も一つにした")});
    nations::transfer(w, c, l, y, false);
    add(w, l, c, was, law, parl, army, cap);
    if (!empire) nations::set_form(w, l, UNITED, y);
}

void unions::part(State& w, int64_t s, int64_t l, int64_t y) {
    if (w.wars_lord[s] != l || w.wars_lordk[s] != 3) return;
    wars::unbind(w, s, y);
    rulers::new_dynasty(w, s, y);
    rulers::crown(w, s, y, rulers::fresh(w, true), 35, 4);
    w.hand[s] = w.now();
    nations::event(w, y, "離脱", {.a = s, .b = l, .cell = w.cap[s], .val = 3, .hint = "民族や宗教が違い、別の君主を立てた"});
}

// ---- 連合王国と連邦の、その後 ----
// 州が抜ける、中央の力が強まる、新しい国が加わる
void unions::unions(State& w, int64_t y) {
    Rng& g = w.unions_rng;
    std::map<int64_t, Ints> by;
    for (size_t i = 0; i < w.unions_units.size(); i++)
        if (w.unions_units[i].to < 0) by[w.unions_units[i].uid].push_back(i);
    if (by.empty()) return;
    const Ints size = sizes(w);
    for (int64_t s : alive_ones(w)) {
        auto p = by.find(w.uid[s]);
        if (!is_in(w.form[s], {FED, USA, UNITED, EMPIRE}) || p == by.end()) continue;
        const bool fed = ::league(w.form[s]);
        double& force = w.unions_force[s];
        force = std::min(force + (fed ? 0.0016 : 0.002) * (w.atwar[s] ? 2 : 1), 1.0);
        double age = y - w.unions_since[s];
        double weak = std::exp(-2.2 * (w.leg[s] - 0.5)) * (w.civ[s] > 0 ? 2.2 : 1) * (0.5 + w.unrest[s]);
        int64_t cap = w.unions_unit[w.cap[s]];
        Ints out;
        for (int64_t i : p->second)
            if (i != cap && size[i] >= 2) out.push_back(i);
        if (!out.empty() && g.random() < 0.0022 * std::pow((double)out.size(), 0.5) * weak * (1.5 - force) * 2) {
            int64_t best = -1;
            double top = 0;
            for (int64_t i : out) {
                const Unit& r = w.unions_units[i];
                double v = g.random() * (1 + (w.folk_dom[w.back[r.cell]] != w.rul[s]) + r.law);
                if (best < 0 || v > top) best = i, top = v;
            }
            w.later(s, ACT_secede, {(double)s, (double)best});
        } else if (age > (fed ? 80 : 100) && force > 0.9 && g.random() < 0.012) {
            w.later(s, ACT_one, {(double)s});
        } else if (fed && w.n[s] < 90 && g.random() < 0.05) {              // 新しい国が加わる
            int64_t best = -1;
            for (int64_t t : wars::neighbors(w, s)) {
                if (w.n[t] > 14 || w.wars_lord[t] >= 0 || at_war(w, t) || is_in(w.form[t], {EMPIRE, KHAN, CHIEF}) || !(w.wars_fr[s * w.S + t] > 0) || !(w.wars_thr[t] > 0) || w.wars_foe[t] == s) continue;
                if (!(folk::near(w, w.rul[s], w.rul[t]) > 0) || (w.form[s] == USA && !elected(w.form[t]))) continue;
                if (best < 0 || w.wars_thr[t] > w.wars_thr[best]) best = t;
            }
            if (best >= 0) w.later(s, ACT_join, {(double)s, (double)best});
        }
    }
}

void unions::secede(State& w, int64_t s, int64_t i, int64_t y) {
    if (w.unions_units[i].to >= 0 || w.unions_units[i].uid != w.uid[s] || !w.alive[s]) return;
    Ints c;
    for (int64_t x = 0; x < w.K; x++)
        if (w.unions_unit[x] == i && w.own[x] == s && w.occ[x] < 0 && x != w.cap[s]) c.push_back(x);
    if (c.size() < 2) return;
    const bool fed = ::league(w.form[s]);
    const int64_t n = w.n[s];
    int64_t t = nations::split_off(w, s, c, y, "州の離脱", {.how = 8, .war = 0.6, .leg = 0.55, .form = w.form[s] == USA ? REPUBLIC : crown_of(c.size())});
    if (t < 0) return;
    drop(w, i);
    if (n >= 5) nations::event(w, y, "脱退", {.a = t, .b = s, .cell = w.cap[t], .size = n, .hint = fed ? "連邦の中央の力が弱く、州が自分の軍と議会を持っていた" : "連合王国の中に残っていた、もとの国の土地が離れた"});
}

void unions::join(State& w, int64_t s, int64_t t, int64_t y) {
    if (!w.alive[s] || !w.alive[t] || !::league(w.form[s]) || w.wars_war[s * w.S + t] || at_war(w, t) || w.wars_lord[t] >= 0) return;
    const Ints c = nations::cells_of(w, t);
    const int64_t was = w.uid[t], cap = w.cap[t], parl = w.con[t];
    nations::event(w, y, "加盟", {.a = s, .b = t, .cell = cap, .size = w.n[s], .hint = "強い隣国にそなえ、州として加わった"});
    nations::transfer(w, c, s, y, false);
    add(w, s, c, was, 1, parl, c.size() > 6, cap);
}

// ---- 連邦のでき方 ----
// 国の集まり all が、一つの連邦になる。why: JOINED の番号
void unions::league(State& w, const Ints& all, int64_t why, int64_t y) {
    if (why == 0)
        for (size_t i = 0; i < 2 && i < all.size(); i++)
            if (!w.alive[all[i]]) return;
    Ints on, m;
    for (int64_t t : all)
        if (w.alive[t] && w.wars_lord[t] < 0 && !std::count(w.wars_lord, w.wars_lord + w.S, t)) on.push_back(t);
    for (int64_t t : on)
        if (std::none_of(on.begin(), on.end(), [&](int64_t e) { return w.wars_war[t * w.S + e]; })) m.push_back(t);
    if (m.size() < 2) return;
    std::stable_sort(m.begin(), m.end(), [&](int64_t a, int64_t b) { return w.wars_P[a] > w.wars_P[b]; });
    const int64_t s = m[0];
    int64_t n = 0;
    bool usa = true;
    for (int64_t t : m) n += w.n[t], usa &= elected(w.form[t]);
    usa = usa && modern(w, s);
    add(w, s, nations::cells_of(w, s), w.uid[s], 1, w.con[s], 1, w.cap[s]);
    for (size_t i = 1; i < m.size(); i++) {
        const int64_t t = m[i], was = w.uid[t], cap = w.cap[t], parl = w.con[t];
        const Ints c = nations::cells_of(w, t);
        nations::event(w, y, "加盟", {.a = s, .b = t, .cell = cap, .size = n / 2, .hint = "連邦を作る国の一つになった"});
        nations::transfer(w, c, s, y, false);
        add(w, s, c, was, 1, parl, 1, cap);
    }
    nations::set_form(w, s, usa ? USA : FED, y);
    head(w, s, y);
    nations::event(w, y, "連邦", {.a = s, .cell = w.cap[s], .val = (double)m.size(), .size = 2 * n, .hint = JOINED[why]});
}

// 連邦の代表。加わった国の中から選ぶ
void unions::head(State& w, int64_t s, int64_t y) {
    w.unions_since[s] = y, w.unions_force[s] = 0.45;
    w.rulers_succ[s] = 5, w.con[s] = true;
    w.leg[s] = std::max(w.leg[s], 0.55);
    rulers::new_dynasty(w, s, y);
    auto ab = rulers::best(w, 2);
    rulers::crown(w, s, y, ab, clip(w.unions_rng.normal(54, 8), 35, 75), 4);
    w.hand[s] = w.now();
}

// 同じ敵にそなえた同盟が長く続くと、連邦になる
void unions::allies(State& w, int64_t y) {
    const int64_t S = w.S;
    Rng& g = w.unions_rng;
    std::vector<bool> ok(S);
    std::map<int64_t, int64_t> at;
    for (int64_t s = 0; s < S; s++) {
        ok[s] = w.alive[s] && w.n[s] >= 2 && w.n[s] <= 30 && w.wars_lord[s] < 0 && !is_in(w.form[s], {EMPIRE, KHAN, FED, USA}) && w.wars_thr[s] > 0.2;
        if (ok[s]) at[w.uid[s]] = s;
    }
    std::vector<Two> old;                                                  // 15年以上続く同盟
    for (auto& [k, z] : w.wars_open.items)
        if (k[0] == 0 && y - z >= 15 && at.count(k[1]) && at.count(k[2])) old.push_back({at[k[1]], at[k[2]]});
    std::sort(old.begin(), old.end());
    for (auto [s, t] : old) {
        if (g.random() > 0.035 * (1 + modern(w, s)) || !wars::touch(w, s, t) || w.wars_foe[s] != w.wars_foe[t] || fits(w, s, t) < 0.5) continue;
        Ints m{s, t};
        PySet near;                                                        // 7つまでなので、並ぶ順が、だれが加わるかに効く
        for (int64_t q : {s, t}) {
            for (int64_t x = 0; x < S; x++)
                if (w.wars_ally[q * S + x]) near.add(x);
            for (int64_t x : wars::neighbors(w, q)) near.add(x);
        }
        for (int64_t x : near.list())
            if (x != s && x != t && m.size() < 7 && ok[x] && w.n[x] <= 20 && (w.wars_ally[x * S + s] || w.wars_ally[x * S + t] || w.wars_foe[x] == w.wars_foe[s]) && w.wars_fr[x * S + s] > -0.1f
                && (wars::touch(w, x, s) || wars::touch(w, x, t)) && fits(w, x, s) >= 0.5)
                m.push_back(x);
        w.later(s, ACT_league, act(0, m));
    }
}

// 一緒に独立を勝ちとった国々が、一つの国を作る
void unions::independent(State& w, int64_t y) {
    auto& freed = w.unions_freed;
    freed.erase(std::remove_if(freed.begin(), freed.end(), [&](const Three& r) { return y - r[0] >= 30; }), freed.end());
    std::map<int64_t, int64_t> at;
    for (int64_t s : alive_ones(w)) at[w.uid[s]] = s;
    for (auto [y0, u, up] : std::vector<Three>(freed)) {
        if (y - y0 != 2 || !at.count(u)) continue;
        const int64_t me = at[u];
        Ints m;
        for (auto& [z, v, p] : freed) {
            if (p != up || !at.count(v)) continue;
            int64_t s = at[v];
            if (!is_in(w.form[s], {FED, USA, EMPIRE}) && (s == me || wars::touch(w, s, me))) m.push_back(s);
        }
        const bool late = modern(w, me);
        if (m.size() < 2 || w.unions_rng.random() >= (late ? 0.5 : 0.2)) continue;
        if (late)
            for (int64_t s : m) nations::set_form(w, s, REPUBLIC, y);      // 王のいない国として始める
        w.later(me, ACT_league, act(1, m));
    }
}

// 割れる代わりに、地方へ力を分けて連邦に変わる。lab: 中心のマス → マスの集まり
void unions::devolve(State& w, int64_t s, int64_t y, const Dict<int64_t, Ints>& lab) {
    for (int64_t i : mine(w, s)) drop(w, i);
    for (auto& [q, c] : lab.items) add(w, s, c, -1, 1, 1, 1);
    nations::set_form(w, s, modern(w, s) && w.con[s] ? USA : FED, y);
    head(w, s, y);
    w.leg[s] = std::max(w.leg[s], 0.55);
    w.eco_elite[s] *= 0.7;
    nations::event(w, y, "連邦", {.a = s, .cell = w.cap[s], .val = -(double)lab.size(), .size = 2 * w.n[s], .hint = "国が割れかけ、地方ごとの法と議会を認めてまとまりを保った"});
}
