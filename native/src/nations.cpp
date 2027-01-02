// 国の歴史: 5000年前から現在まで、1か月ずつ。
//
// 暦は、地球と同じ1年12か月（初期設定に自転と公転の長さがなく、気候も12か月で計算しているため）。
//   1か月ごと   君主の死と即位、反乱、宣戦と講和、口実づくり、軍の移動、補給、会戦、包囲
//   季節ごと    収穫と食べ物の蓄え、行軍のしやすさ
//   1年ごと     人口、税の決算、制度と技術、民族と言語、宗教、外交の方針
// 1年に1度だけ起きるかどうかを決めるものは、年の初めに1年ぶんの率でまとめて引き、起きる月を割りあてて、その月に起こす（agenda）。
// だから1年ぶんの率は、1年ずつ計算していたときと変わらない。毎月計算するのは、戦争か口実づくりをしている国だけで、静かな国に手間はかからない。
//
// マス（約120km）ごとに、人口・民族・制度・技術・荒れ具合を持ち、国ごとに、政体・君主・国庫・兵・正統性・外交の方針を持つ。
// 土台は Turchin et al. 2013（制度の形質 U が征服で広まり、軍事技術 M が草原から広がる）。その上に次を足した。
//
//   rulers.cpp   君主の能力と性格、死と廃位、継承、王朝
//   court.cpp    家臣（宰相・将軍・長官）の能力、家、忠誠
//   season.cpp   月ごとの行軍のしやすさ、収穫と蓄え
//   economy.cpp  人口と収容力、作柄と飢饉、疫病、税と国庫、技術、資源、都市
//   armies.cpp   大きな戦争の、軍の位置、補給、会戦
//   wars.cpp     国どうしの関係、外交の方針、宣戦、占領、講和と割譲、同盟、朝貢と属国
//   roads.cpp    街道の造営、手入れ、荒廃
//   unions.cpp   公国と侯国、同君連合と連合王国、連邦と合衆国
//   church.cpp   教皇と教皇領
//   folk.cpp     民族の割合、同化、移住、大移動、分岐、民族意識
//   faith.cpp    宗教の起こりと広まり、国教、分派
//
// 都市国家（マス1つ）は、君主も国庫も持たない軽い扱いにする。マスが2つになった時に「国」になる。
// own の値: -1 = 国がない、0〜S-1 = 国の席、S+マス = 都市国家。
#include <bit>
#include <map>
#include <set>

#include "graph.h"
#include "num.h"
#include "parts.h"
#include "text.h"

namespace {
constexpr int64_t CROWN = 120;                                     // 皇帝を名のれる広さ（マス。約150万km²）。3分の1より小さくなると、王国に戻ることがある
const double SPHERE = std::cos(3000.0 / 6371);                     // 都どうしがこの距離（3000km）より近いと、同じ世界とみなす。どちらも、ここで決めた値
enum { CROWNED, EMPEROR, SETTLED, SHRUNK, LORDED, PRIEST, LAYMAN, MERCHANT };

bool state_of(const State& w, int64_t o) { return w.is_state(o); }
const double* pos(const State& w, int64_t c) { return w.pos + c * 3; }

Ints living(const State& w) {
    Ints r;
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s]) r.push_back(s);
    return r;
}
std::vector<double> draws(Rng& g, size_t n) {
    std::vector<double> r(n);
    for (double& v : r) v = g.random();
    return r;
}
Ints dice(Rng& g, int64_t lo, int64_t hi, size_t n) {
    Ints r(n);
    for (int64_t& v : r) v = g.integers(lo, hi);
    return r;
}
template <class T> size_t argmax(const std::vector<T>& v) { return std::max_element(v.begin(), v.end()) - v.begin(); }

// マスの集まりで、一番多い民族
int64_t main_folk(const State& w, const Ints& c) {
    std::map<int32_t, double> n;
    for (int64_t i : c)
        for (int k = 0; k < 4; k++)
            if (w.folk_E[i * 4 + k] >= 0) n[w.folk_E[i * 4 + k]] += w.folk_X[i * 4 + k] * w.eco_N[i];
    int64_t best = -1;
    double most = 0;
    for (auto& [e, x] : n)
        if (best < 0 || x > most) best = e, most = x;
    return best;
}

// 国の終わりを、一生の記録に書く
void finish(State& w, int64_t s, int64_t y, int64_t into) {
    Realm& r = w.states[w.uid[s]];
    r.to = y, r.into = into, r.top = w.top_n[s];
}
void enlist(State& w, int64_t s, int64_t y) {
    w.forms_log.add({w.uid[s], y, w.form[s]});
    w.caps_log.add({w.uid[s], y, w.cell[w.cap[s]]});
}

void count_cause(State& w, const std::string& cause) { w.causes[cause]++; }

// 割れてできた国 t を、もとの国と同じ家が治める。マス2つまでの小国には、君主の記録がない
void inherit(State& w, int64_t t, int64_t dyn) {
    w.rulers_dyn[t] = dyn;
    if (w.rulers_row[t] >= 0) w.rulers_reign[w.rulers_row[t]].dyn = dyn;
}

// 国が、いくつもの地方に割れる。首都のある所が元の国として続く
void shatter(State& w, int64_t s, int64_t y, int64_t k, Kind kind, bool same = false) {
    Rng& g = w.rng;
    Ints c = nations::cells_of(w, s);
    k = std::min<int64_t>(k, c.size() / 2);
    if (k < 2) return;
    std::vector<double> p;
    for (int64_t i : c) p.push_back(np_pow(w.eco_N[i], 0.7));
    double all = np_sum(p);
    for (double& v : p) v /= all;
    std::set<int64_t> pick{w.cap[s]};
    for (int64_t i : g.pick(p, k - 1)) pick.insert(c[i]);
    Ints seeds(pick.begin(), pick.end()), lab;
    for (int64_t i : c) {
        std::vector<double> d;
        for (int64_t q : seeds) {
            double v[3];
            for (int a = 0; a < 3; a++) v[a] = pos(w, i)[a] - pos(w, q)[a];
            d.push_back(-(std::sqrt(dot3(v, v)) * R_KM + (300.0 * (w.folk_dom[i] != w.folk_dom[q]) + g.normal(0, 40))));
        }
        lab.push_back(seeds[argmax(d)]);                           // 一番近い種（符号を変えてあるので argmax）
    }
    auto piece = [&](int64_t q) {
        Ints r;
        for (size_t i = 0; i < c.size(); i++)
            if (lab[i] == q) r.push_back(c[i]);
        return r;
    };
    const bool fall = kind.no == Kind("崩壊").no;
    bool late = unions::modern(w, s);
    if (fall && w.form[s] != KHAN && c.size() >= 15 && seeds.size() >= 3 && w.law[s] > 0.4 && g.random() < 0.06 + 0.22 * late) {      // 割れる代わりに、連邦に変わる
        Dict<int64_t, Ints> parts;
        for (int64_t q : seeds)
            if (Ints r = piece(q); !r.empty()) parts[q] = r;
        return unions::devolve(w, s, y, parts);
    }
    std::string cause(KINDS[kind.no]);
    nations::event(w, y, kind, {.a = s, .cell = w.cap[s], .val = (double)seeds.size()});
    count_cause(w, cause);
    int64_t dyn = w.rulers_dyn[s];
    for (int64_t i : c) w.eco_N[i] *= 0.93, w.eco_dmg[i] = std::min(w.eco_dmg[i] + 0.25f, 0.8f);
    w.eco_elite[s] *= 0.65;
    w.civ[s] = std::max<int64_t>(w.civ[s], 5);
    for (int64_t q : seeds) {
        if (q == w.cap[s]) continue;
        Ints part = piece(q);
        if (part.empty()) continue;
        int64_t t = nations::split_off(w, s, part, y, cause + "の片", {.how = same ? 1 : 8, .war = 0.15});
        if (t >= 0 && (same || g.random() < 0.3)) inherit(w, t, dyn);
    }
    w.leg[s] = std::max(w.leg[s] - 0.10, 0.05);
}
}  // namespace

// ---- 1つの国に起きること --------------------------------------------------
namespace nations {
void event(State& w, int64_t y, Kind kind, const Note& n) {
    int64_t big = std::max<int64_t>(n.a >= 0 ? w.n[n.a] : 0, n.b >= 0 ? w.n[n.b] : 0);
    w.events.add({y, kind.no, n.a >= 0 ? w.uid[n.a] : -1, n.b >= 0 ? w.uid[n.b] : -1, n.cell >= 0 ? w.cell[n.cell] : -1, n.val, n.size >= 0 ? n.size : big});
    w.evm.add(n.mon < 0 ? w.mon : n.mon);
    w.whys.add(cause::why(w, kind.no, y, n.a, n.b, n.cell, n.val, n.hint));
}

int64_t create(State& w, const Ints& c, int64_t y, const Birth& b) {
    if (w.free.empty()) return w.full++, -1;
    const int64_t s = w.free.back(), parent = b.parent;
    w.free.pop_back();
    w.uid[s] = w.next++;
    w.alive[s] = true;
    w.made[s]++;
    for (int64_t i : c)
        if (int64_t o = w.own[i]; state_of(w, o)) w.n[o]--, w.loss[o]++;
    std::vector<double> people;
    for (int64_t i : c) {
        w.own[i] = (int32_t)s, w.since[i] = (int32_t)y, w.occ[i] = -1, w.occw[i] = 0;
        people.push_back(w.eco_N[i]);
    }
    w.n[s] = w.last_n[s] = w.top_n[s] = c.size();
    w.cap[s] = b.cap < 0 ? c[argmax(people)] : b.cap;
    w.rul[s] = b.rul < 0 ? main_folk(w, {w.cap[s]}) : b.rul;
    w.born[s] = y, w.hold[s] = 0, w.leg[s] = b.leg;
    w.con[s] = w.atwar[s] = false;
    w.civ[s] = w.gain[s] = w.loss[s] = 0;
    w.hand[s] = w.now();
    w.unrest[s] = 0.2;
    w.parent[s] = parent >= 0 ? w.uid[parent] : -1;
    w.port[s] = w.port_[w.cap[s]];
    int64_t up = parent >= 0 ? w.form[parent] : CHIEF;
    w.form[s] = b.form >= 0 ? b.form : is_in(up, {CHIEF, REPUBLIC, THEO}) || (up == KHAN && w.steppe[w.cap[s]]) ? up : crown_of(c.size());
    double v = np_sum(people);
    w.pop_[s] = w.cs.empty() ? std::floor(v) : v;                  // 世界に国がまだない年は、端数を切り捨てる（0.3.0 までと同じ歴史にするため）
    economy::start(w, s, parent, c);
    wars::start(w, s, parent, y);
    rulers::found(w, s, y, b.how, parent, b.who);
    faith::start(w, s, parent);
    w.states[w.uid[s]] = {y, -1, w.parent[s], w.rul[s], -1, 0};
    enlist(w, s, y);
    if (parent < 0 && c.size() >= 3) event(w, y, "建国", {.a = s, .cell = w.cap[s]});
    return s;
}

// 国が滅びる。席を空ける（後始末はここだけで行う）
void kill(State& w, int64_t s, int64_t y, int64_t by) {
    if (!w.alive[s]) return;
    for (int64_t c : cells_of(w, s)) w.own[c] = (int32_t)(w.S + c), w.occ[c] = -1, w.occw[c] = 0;
    if (w.top_n[s] >= 5) event(w, y, "滅亡", {.a = s, .b = by, .cell = w.cap[s], .val = (double)(y - w.born[s]), .size = w.top_n[s]});
    rulers::close(w, s, y, 5);
    court::close(w, s);
    wars::end_state(w, s, y);
    finish(w, s, y, by >= 0 ? w.uid[by] : -1);
    w.alive[s] = false, w.uid[s] = -1, w.n[s] = 0, w.cap[s] = -1;
    w.atwar[s] = false, w.roads_km[s] = 0;
    w.free.push_back(s);
}

// 国号が替わる。領土・制度・家臣はそのまま引き継ぐが、歴史の上では別の国として扱う（易姓革命）
void renew(State& w, int64_t s, int64_t y) {
    const int64_t old = w.uid[s], now = w.next++;
    finish(w, s, y, now);
    w.uid[s] = now, w.parent[s] = old;
    w.states[now] = {y, -1, old, w.rul[s], -1, 0};
    enlist(w, s, y);
    wars::rename(w, old, now, y);
    court::rename(w, s);
    unions::rename(w, old, now);
    church::rename(w, old, now);
    if (w.faith_sf[s]) w.faith_slog.push_back({now, y, w.faith_sf[s]});
    for (int64_t c = 0; c < w.K; c++)
        if (w.own[c] == s) w.chg[c] = (uint8_t)w.mon;
    Kind k = "革命";
    double age = (double)(y - w.born[s]);
    w.evm.add(w.mon);
    w.events.add({y, k.no, now, old, w.cell[w.cap[s]], age, w.n[s]});
    w.whys.add(cause::why(w, k.no, y, s, -1, -1, age, ""));
    w.born[s] = y, w.top_n[s] = w.n[s];
}

// マスの持ち主が変わる。征服なら、制度や民族にも跡が残る
void transfer(State& w, const Ints& all, int64_t to, int64_t y, bool war) {
    Ints c, old;
    for (int64_t i : all)
        if (w.own[i] != to) c.push_back(i), old.push_back(w.own[i]);
    if (c.empty()) return;
    std::set<int64_t> from;
    for (int64_t s : old)
        if (state_of(w, s)) w.n[s]--, w.loss[s]++, from.insert(s);
    for (int64_t i : c) w.own[i] = (int32_t)to, w.since[i] = (int32_t)y, w.occ[i] = -1, w.occw[i] = 0;
    w.n[to] += c.size(), w.gain[to] += c.size();
    if (war) {
        auto u = draws(w.rng, c.size());
        const uint16_t law = w.U[w.cap[to]];
        for (size_t k = 0; k < c.size(); k++) {
            double eth = clip(0.10 + 0.9 * (std::popcount(w.M[c[k]]) / 10.0) - 0.25f * w.def_[c[k]], 0.02, 0.9);      // 征服した側の制度に替わる
            if (u[k] < eth) w.U[c[k]] = law;
        }
    }
    folk::conquered(w, c, to, old, y, war);
    for (int64_t s : from) {
        if (w.n[s] <= 0)
            kill(w, s, y, to);
        else if (w.own[w.cap[s] < 0 ? w.K - 1 : w.cap[s]] != s) {
            w.leg[s] = std::max(w.leg[s] - 0.20, 0.05);
            if (w.n[s] >= 5) event(w, y, "首都陥落", {.a = to, .b = s, .cell = w.cap[s]});
            move_capital(w, s, y, NONE);
        }
    }
}

void set_form(State& w, int64_t s, int64_t f, int64_t y) {
    if (w.form[s] == f) return;
    w.form[s] = f;
    w.forms_log.add({w.uid[s], y, f});
}

// 都を移す。bias が NONE なら必ず移す（都を失った時）
void move_capital(State& w, int64_t s, int64_t y, double bias) {
    Ints c = cells_of(w, s);
    if (c.empty()) return;
    const bool must = std::isnan(bias);
    double m[3] = {};
    for (int64_t i : c)
        for (int a = 0; a < 3; a++) m[a] += pos(w, i)[a] * w.eco_N[i];
    double len = std::sqrt(dot3(m, m)) + 1e-12;
    for (double& v : m) v /= len;
    const int64_t old = w.cap[s];
    std::vector<double> sc;
    for (int64_t i : c) {
        double d = arc_km(pos(w, i), m);
        sc.push_back(std::log(w.eco_N[i] + 1) - 1.2 * d / w.reach[s] + 0.5 * w.port_[i] + 0.3 * std::popcount(w.U[i]) / 10);
        if (!must && i == old) sc.back() += bias;
    }
    const int64_t now = c[argmax(sc)];
    if (now == old) return;
    w.cap[s] = now;
    w.port[s] = w.port_[now];
    w.caps_log.add({w.uid[s], y, w.cell[now]});
    if (w.n[s] >= 12 && !must) {
        event(w, y, "遷都", {.a = s, .cell = now});
        w.eco_gold[s] *= 0.6;
    }
}

// 家が絶えた国の行方: 合同（よその君主が兼ねる）、併合（となりの大国に入る）
Join union_(State& w, int64_t s, int64_t y) {
    std::vector<float> k(w.S);
    for (int64_t t = 0; t < w.S; t++) k[t] = w.wars_kin[s * w.S + t] * w.alive[t] * !elected(w.form[t]) * (w.wars_lord[t] < 0);
    int64_t t = argmax(k);
    if (k[t] > 0.3f && t != s && !w.wars_war[s * w.S + t] && (float)w.rng.random() < 0.8f * k[t]) {
        if (w.wars_lord[s] < 0 || w.wars_lordk[s] == 1) {
            wars::bind(w, s, t, 3, y);
            if (w.wars_lord[s] == t) {
                event(w, y, "合同", {.a = t, .b = s, .cell = w.cap[s]});
                return PERSONAL;
            }
        }
    }
    if (w.rng.random() < 0.10 && w.n[s] < 40) {
        Ints q;
        for (int64_t r : wars::neighbors(w, s))
            if (w.n[r] > 1.5 * w.n[s] && (royal(w.form[r]) || w.form[r] == EMPIRE) && folk::near(w, w.rul[r], w.rul[s]) > 0.5 && !w.wars_war[s * w.S + r]) q.push_back(r);
        if (!q.empty()) {
            t = q[w.rng.integers(q.size())];
            event(w, y, "併合", {.a = t, .b = s, .cell = w.cap[s], .hint = "君主の家が絶え、近い民族の大きな隣国に加わった"});
            transfer(w, cells_of(w, s), t, y, false);
            return MERGED;
        }
    }
    return NO_JOIN;
}

void parliament(State& w, int64_t s, int64_t y) {
    w.con[s] = true;
    event(w, y, "議会", {.a = s, .cell = w.cap[s]});
}

// 政体が替わる。決まってから起きるまでのあいだに、別の政体になっていたら、何もしない
void turn(State& w, int64_t s, int64_t what, int64_t y) {
    Rng& g = w.rng;
    const int64_t f0 = w.form[s];
    const bool crowned = is_in(f0, {CHIEF, KING, DUCHY, MARCH});
    auto was = [&](int k) { return what == k; };
    if (!(was(CROWNED) ? f0 == CHIEF : was(EMPEROR) ? f0 == KING : was(SETTLED) ? f0 == KHAN : was(SHRUNK) ? f0 == EMPIRE : was(LORDED) ? f0 == REPUBLIC : was(LAYMAN) ? f0 == THEO : crowned)) return;
    auto note = [&](Kind k, int64_t val, const std::string& hint) { event(w, y, k, {.a = s, .cell = w.cap[s], .val = (double)val, .hint = hint}); };
    switch (what) {
    case CROWNED: {
        Form f = crown_of(w.n[s]);
        set_form(w, s, f, y);
        if (w.n[s] >= 5) note("政体", f, std::to_string(w.hold[s]) + "年まとまりが続き、" + (f == KING ? "王" : "公") + "をいただく国になった");
        break;
    }
    case EMPEROR: {
        double near_ = -2;
        for (int64_t e = 0; e < w.S; e++)
            if (w.alive[e] && w.form[e] == EMPIRE && w.n[e] > 0.5 * w.n[s]) near_ = std::max(near_, dot3(pos(w, w.cap[e]), pos(w, w.cap[s])));
        if (near_ > SPHERE) return;                                // 近くに、見劣りしない皇帝がいる間は名のれない
        set_form(w, s, EMPIRE, y);
        if (is_in(w.rulers_succ[s], {2, 3}) && g.random() < 0.6) w.rulers_succ[s] = 1;
        w.leg[s] = std::min(w.leg[s] + 0.05, 0.95);
        event(w, y, "称帝", {.a = s, .cell = w.cap[s]});
        if (g.random() < 0.3) move_capital(w, s, y, 0.3);
        break;
    }
    case SETTLED:
        set_form(w, s, KING, y);
        w.rulers_succ[s] = g.random() < 0.5 ? 1 : 3;
        if (w.n[s] >= 12) note("政体", KING, "都が農耕地にあり、40年以上たって定住の国になった");
        break;
    case SHRUNK: set_form(w, s, KING, y); break;
    case LORDED: {
        set_form(w, s, KING, y);
        w.rulers_succ[s] = 0;
        rulers::new_dynasty(w, s, y);
        auto ab = rulers::fresh(w, true);
        rulers::crown(w, s, y, ab, 40, 5, {.son = true});
        note("政体", KING, "領土が広がり、合議では治めきれなくなった");
        break;
    }
    case PRIEST:
        set_form(w, s, THEO, y);
        w.rulers_succ[s] = 5;
        note("政体", THEO, "祭りと神殿の制度が強い小国で、祭司が国を治めた");
        break;
    case LAYMAN:
        set_form(w, s, KING, y);
        w.rulers_succ[s] = 0;
        break;
    case MERCHANT:
        set_form(w, s, REPUBLIC, y);
        w.rulers_succ[s] = 5;
        event(w, y, "共和制", {.a = s, .cell = w.cap[s]});
        break;
    }
}

// 国 s から、マスの集まり c が離れて新しい国になる
int64_t split_off(State& w, int64_t s, const Ints& all, int64_t y, const std::string& cause, const Split& o) {
    Ints c;
    for (int64_t i : all)
        if (i != w.cap[s]) c.push_back(i);
    if (c.empty() || (int64_t)c.size() >= w.n[s]) return -1;
    const int64_t q = court::rebel(w, s, c);
    const bool led = q >= 0 && !w.free.empty();
    Ruler who;
    if (led) {
        who = court::as_ruler(w, s, q);
        court::leave(w, s, q, 8, w.rulers_reign.size());
    }
    int64_t t = create(w, c, y, {.parent = s, .form = o.form, .how = o.how, .rul = o.rul, .leg = o.leg, .who = led ? &who : nullptr});
    if (t < 0) return -1;
    if (led && w.rulers_row[t] < 0) w.court_people[who.id].row = -1;
    count_cause(w, cause);
    if (o.war && w.rng.random() < o.war)
        wars::begin(w, s, t, y, "独立", cells_of(w, t));
    else
        w.wars_truce[s * w.S + t] = w.wars_truce[t * w.S + s] = (float)(w.now() + 10);
    return t;
}

// 代替わりの争い。fights: (国, 起き方)
void quarrels(State& w, const std::vector<Two>& fights, int64_t y) {
    Rng& g = w.rng;
    for (auto& [s, kind] : fights) {
        if (!w.alive[s]) continue;
        const int64_t n = w.n[s];
        w.leg[s] = std::max(w.leg[s] - 0.15, 0.05);
        w.civ[s] = 1 + std::min<int64_t>(g.geometric(0.25), 14);
        if (n >= 5) event(w, y, "継承戦争", {.a = s, .cell = w.cap[s]});
        if (w.form[s] == KHAN && n >= 12 && g.random() < 0.35)
            shatter(w, s, y, g.integers(2, 5), "分割相続", true);
        else if (n >= 6 && g.random() < 0.25) {                    // 国が二つに割れて戦う
            Ints c = cells_of(w, s), part;
            std::vector<double> v;
            for (int64_t i : c) {
                double far_ = w.dist[i] + 300.0 * (w.folk_dom[i] != w.rul[s]) * g.random();
                v.push_back(far_ * std::sqrt(w.eco_N[i]));
            }
            const int64_t top = c[argmax(v)];
            const double wide = g.uniform(0.7, 1.1);
            for (int64_t i : c)
                if (arc_km(pos(w, i), pos(w, top)) < w.dist[i] * wide) part.push_back(i);
            int64_t f = w.form[s];
            f = f == EMPIRE || f == UNITED ? KING : f == PAPAL ? THEO : f;      // どちらも、国の全部を治めると言う
            int64_t t = split_off(w, s, part, y, "内戦", {.how = 9, .war = 0, .form = f});
            if (t < 0) continue;
            w.civ[t] = w.civ[s];
            inherit(w, t, w.rulers_dyn[s]);
            w.wars_truce[s * w.S + t] = w.wars_truce[t * w.S + s] = 0;
            wars::begin(w, s, t, y, "内戦", cells_of(w, t));
        }
    }
}

// 国 s の、都から離れようとする力の強い地方が独立する
void revolt(State& w, int64_t s, int64_t y) {
    Ints c;
    std::vector<double> p, d;
    for (size_t k = 0; k < w.cs.size(); k++)
        if (w.os[k] == s && w.own[w.cs[k]] == s && w.occ[w.cs[k]] < 0) c.push_back(w.cs[k]), p.push_back(w.strain[k]);
    double all = np_sum(p);
    if (c.empty() || all <= 0 || w.n[s] < 4) return;
    for (double& v : p) v /= all;
    const int64_t top = c[w.rng.choice(p)];
    Ints part;
    for (int64_t i : c) {
        double v = arc_km(pos(w, i), pos(w, top)) * (w.folk_dom[i] == w.folk_dom[top] ? 0.75 : 1.3);
        if (v < w.dist[i] * 0.8) part.push_back(i), d.push_back(v);
    }
    const int64_t most = std::max<int64_t>(1, (int64_t)(0.3 * w.n[s]));
    if ((int64_t)part.size() > most) {
        Ints o = np_argsort(part.size(), [&](int64_t i) { return d[i]; }), q;
        for (int64_t i = 0; i < most; i++) q.push_back(part[o[i]]);
        part = q;
    }
    if (part.empty()) return;
    const int64_t e = w.folk_dom[top], size = w.n[s];
    const bool alien = e != w.rul[s];
    int64_t t = split_off(w, s, part, y, alien ? "民族の独立" : "地方の離反", {.how = 8, .rul = alien ? e : -1});
    if (t >= 0 && size >= 5) event(w, y, alien ? Kind("独立") : Kind("離反"), {.a = t, .b = s, .cell = w.cap[t], .val = alien ? (double)e : -1, .size = size});
}

void collapse(State& w, int64_t s, int64_t y) {
    if (w.n[s] < 8) return;
    double k = std::nearbyint(std::pow((double)w.n[s], 0.5) * w.rng.uniform(0.5, 1.1));
    shatter(w, s, y, (int64_t)std::max(2.0, k), "崩壊");
}

// マス i の持ち主 a が、となりの j を b から取る。年の初めに決めたとおりか、持ち主を確かめてから行う
void seize(State& w, int64_t i, int64_t j, int64_t a, int64_t b) {
    const int64_t S = w.S, y = w.y;
    if (w.own[i] != a || w.own[j] != b || a == b || w.occ[j] >= 0) return;
    if (a < S && b < S) {
        if (!w.wars_war[a * S + b] && !w.atwar[b]) transfer(w, {j}, a, y);
    } else if (a < S) {
        w.own[j] = (int32_t)a, w.since[j] = (int32_t)y;
        w.n[a]++, w.gain[a]++;
        if (w.rng.random() < clip(0.05 + 0.9 * std::popcount(w.M[j]) / 10 - 0.25f * w.def_[j], 0.02, 0.9)) w.U[j] = w.U[w.cap[a]];
        folk::conquered(w, {j}, a, {b}, y, true);
    } else if (b < S) {                                            // 小国から、町が離れる
        w.own[j] = (int32_t)(S + j), w.since[j] = (int32_t)y;
        w.n[b]--, w.loss[b]++;
        if (w.n[b] <= 0)
            kill(w, b, y);
        else if (w.cap[b] == j)
            move_capital(w, b, y, NONE);
    } else
        create(w, {i, j}, y, {.cap = i});
}

// ---- 1年の計算 ------------------------------------------------------------
// 農耕の始まった土地に、都市国家ができる
void activate(State& w, int64_t y) {
    for (; w.qat < (int64_t)w.queue.size() && w.farm[w.queue[w.qat]] >= w.start - y; w.qat++) {
        int64_t c = w.queue[w.qat];
        if (w.own[c] < 0) w.own[c] = (int32_t)(w.S + c);
    }
}

// マスから、国ごとの値を集める
void tally(State& w, int64_t y) {
    const int64_t S = w.S;
    w.cs.clear(), w.os.clear();
    for (int64_t c = 0; c < w.K; c++)
        if (state_of(w, w.own[c])) w.cs.push_back(c), w.os.push_back(w.own[c]);
    const size_t m = w.cs.size();
    std::vector<double> bits[4], far_people(S);
    for (auto& b : bits) b.assign(S, 0);
    const int mask[] = {0b111, 0b111000, 0b11000000, 0b1100000000}, width[] = {3, 3, 2, 2};
    std::fill_n(w.n, S, 0);
    std::fill_n(w.pop_, S, 0.0);
    for (size_t i = 0; i < m; i++) {
        const int64_t s = w.os[i], c = w.cs[i];
        w.n[s]++, w.pop_[s] += w.eco_N[c];
        for (int b = 0; b < 4; b++) bits[b][s] += std::popcount((unsigned)(w.U[c] & mask[b]));
    }
    for (int64_t s = 0; s < S; s++) {
        double inv = 1 / (double)std::max<int64_t>(w.n[s], 1);
        double* to[] = {&w.wri[s], &w.bur[s], &w.rel[s], &w.law[s]};
        for (int b = 0; b < 4; b++) *to[b] = bits[b][s] * inv / width[b];
        w.Ub[s] = (w.wri[s] * 3 + w.bur[s] * 3 + w.rel[s] * 2 + w.law[s] * 2) / 10;
        w.reach[s] = 330 * (1 + 2.6 * w.bur[s] + 0.6 * w.wri[s]) * F_REACH[w.form[s]] * (1 + 0.5 * y / w.start);
    }
    w.far.resize(m), w.alien.resize(m);
    for (size_t i = 0; i < m; i++) {
        const int64_t s = w.os[i], c = w.cs[i];
        w.dist[c] = arc_km(pos(w, c), pos(w, w.cap[s]));
        w.way[c] = w.dist[c] * roads::cut(w, s, c);
        w.far[i] = w.way[c] * w.rough[c];
        w.alien[i] = w.folk_dom[c] != w.rul[s];
        far_people[s] += w.eco_N[c] * w.alien[i];
    }
    for (int64_t s = 0; s < S; s++) w.foreign[s] = far_people[s] / std::max(w.pop_[s], 1.0), w.top_n[s] = std::max(w.top_n[s], w.n[s]);
}

// 制度の形質が現れ、失われ、国の中で広まる。軍事技術は草原から広がる
void traits(State& w, int64_t y) {
    Rng& g = w.rng;
    const int64_t K = w.K, S = w.S;
    Ints act;
    for (int64_t c = 0; c < K; c++)
        if (w.own[c] >= 0) act.push_back(c);
    const int64_t m = act.size();
    {
        Ints c, kept;
        for (int64_t i : dice(g, 0, m, g.binomial(10 * m, 6e-4))) c.push_back(act[i]);
        std::vector<char> capital(K);
        for (int64_t s : living(w)) capital[w.cap[s]] = 1;
        auto u = draws(g, c.size());
        for (size_t i = 0; i < c.size(); i++)
            if (!capital[c[i]] || u[i] < 0.5) kept.push_back(c[i]);      // 都では失われにくい
        for (int64_t i : kept) w.U[i] &= ~(1 << g.integers(10));
    }
    {
        const int64_t k = g.binomial(10 * m, 5e-5 * (0.5 + 1.5 * y / w.start));
        Ints c = dice(g, 0, m, k), b = dice(g, 0, 10, k);
        for (int64_t i = 0; i < k; i++) w.U[act[c[i]]] |= 1 << b[i];
    }
    // 都の制度を、地方へ広める
    Ints a;
    for (int64_t s = 0; s < S; s++)
        if (w.alive[s] && w.civ[s] == 0) a.push_back(s);
    auto u = draws(g, a.size());
    std::vector<uint16_t> bit(S);
    bool any = false;
    for (size_t i = 0; i < a.size(); i++) {
        const int64_t s = a[i];
        if (!(u[i] < (float)w.par_spread * std::exp(0.4f * w.rulers_eff[s * 6]) * (0.5 + w.leg[s]))) {
            a[i] = -1;
            continue;
        }
        any = true;
    }
    for (int64_t s : a) {
        if (s < 0) continue;
        const int h = w.U[w.cap[s]];
        if (!h) continue;
        Ints b;
        for (int i = 0; i < 10; i++)
            if (h >> i & 1) b.push_back(i);
        bit[s] = 1 << b[g.integers(b.size())];
    }
    if (any)
        for (size_t i = 0; i < w.cs.size(); i++) {
            double v = g.random();
            if (bit[w.os[i]] && v < 0.25) w.U[w.cs[i]] |= bit[w.os[i]];
        }
    if (y % 10) return;
    for (int b = 0; b < 10; b++) {                                 // 国の過半が持つ制度は、都にも入る
        Ints have(S);
        for (size_t i = 0; i < w.cs.size(); i++) have[w.os[i]] += w.U[w.cs[i]] >> b & 1;
        auto v = draws(g, S);
        for (int64_t s = 0; s < S; s++)
            if (have[s] > 0.5 * std::max<int64_t>(w.n[s], 1) && w.alive[s] && v[s] < 0.2) w.U[w.cap[s]] |= 1 << b;
    }
    if (w.start - y < 4000) {
        auto v = draws(g, K);
        for (int64_t c = 0; c < K; c++)
            if (w.steppe[c] && v[c] < 0.02) w.M[c] = 1023;
    }
    Ints i;
    for (int64_t c = 0; c < K; c++)
        if (w.own[c] >= 0 || w.steppe[c]) i.push_back(c);
    for (int turn = 0; turn < 2; turn++) {
        Ints side = dice(g, 0, 6, i.size()), b = dice(g, 0, 10, i.size());
        auto v = draws(g, i.size());
        std::vector<std::pair<int64_t, int>> hit;
        for (size_t k = 0; k < i.size(); k++) {
            int64_t j = w.nb[i[k] * 6 + side[k]];
            if (j >= 0 && (w.M[i[k]] >> b[k] & 1) && v[k] < 0.25) hit.push_back({j, 1 << b[k]});
        }
        for (auto& [j, v_] : hit) w.M[j] |= v_;
    }
}

// 政体・貴族・議会・正統性・都
void govern(State& w, int64_t y) {
    Rng& g = w.rng;
    const Ints a = living(w);
    auto later = [&](int64_t s, ActNo act, std::vector<double> v) { w.later(s, act, std::move(v)); };
    for (int64_t s : a) {
        w.hold[s] = w.n[s] >= 3 ? w.hold[s] + 1 : 0;
        w.con[s] = w.form[s] == REPUBLIC || league(w.form[s]) || (w.con[s] && w.law[s] > 0.25);
    }
    auto u = draws(g, a.size());
    for (size_t i = 0; i < a.size(); i++) {
        const int64_t s = a[i];
        if (royal(w.form[s]) && !w.con[s] && w.eco_elite[s] > 1.3 && w.law[s] > 0.5 && w.wri[s] > 0.3 && w.eco_T[w.cap[s] * 12 + 6] && w.n[s] <= 60 && u[i] < 0.003) later(s, ACT_parliament, {(double)s});
    }
    for (int64_t s : a) {                                          // 正統性
        double gen = std::min<int64_t>(w.rulers_gen[s], 4);
        if (w.con[s]) gen = std::min((y - w.born[s]) / 50.0, 4.0);
        double goal = 0.42 + 0.05 * gen + 0.10 * w.law[s] + 0.07f * w.rulers_eff[s * 6] + 0.10 * (w.form[s] == THEO) + (w.faith_sf[s] > 0) * (0.01 - 0.12 * w.faith_rift[s]) -
                      0.12 * std::max(w.eco_tau[s] / 0.25 - 1.1, 0.0) - 0.10 * std::max(w.unrest[s] - 0.4, 0.0);
        double leg = w.leg[s] + 0.06 * (goal - w.leg[s]) + 0.012 * std::min<int64_t>(w.gain[s], 4) - std::min(0.5 * w.loss[s] / std::max<int64_t>(w.last_n[s], 1), 0.15);
        w.leg[s] = clip(leg, 0.05, 0.95);
        w.civ[s] = std::max<int64_t>(w.civ[s] - 1, 0);
        w.last_n[s] = std::max<int64_t>(w.n[s], 1);
    }
    std::fill_n(w.gain, w.S, 0), std::fill_n(w.loss, w.S, 0);
    u = draws(g, a.size());                                        // 政体の移り変わり
    for (int what = CROWNED; what <= MERCHANT; what++)
        for (size_t i = 0; i < a.size(); i++) {
            const int64_t s = a[i], f = w.form[s], n = w.n[s];
            const bool crowned = is_in(f, {CHIEF, KING, DUCHY, MARCH});
            bool k = false;
            switch (what) {
            case CROWNED: k = f == CHIEF && w.hold[s] > 20 && u[i] < 0.05; break;
            case EMPEROR: k = f == KING && n >= CROWN && w.leg[s] > 0.5 && w.foreign[s] > 0.25 && u[i] < 0.03; break;
            case SETTLED: k = f == KHAN && !w.steppe[w.cap[s]] && w.hold[s] > 40 && u[i] < 0.02; break;      // 農耕地に落ちついた遊牧民
            case SHRUNK: k = f == EMPIRE && n < CROWN / 3.0 && u[i] < 0.02; break;
            case LORDED: k = f == REPUBLIC && n > 15 && u[i] < 0.01 * n / 15; break;
            case PRIEST: k = crowned && w.rel[s] >= 0.5 && n <= 25 && u[i] > (w.faith_sf[s] > 0 ? 0.9982 : 0.9992); break;
            case LAYMAN: k = f == THEO && n > 25 && u[i] < 0.01; break;
            case MERCHANT: k = crowned && n <= 6 && w.port[s] && u[i] > 1 - 2.5e-4 * (1 + (double)(2 * y) / w.start); break;
            }
            if (k) later(s, ACT_turn, {(double)s, (double)what});
        }
    u = draws(g, a.size());
    for (size_t i = 0; i < a.size(); i++)
        if (w.n[a[i]] >= 8 && u[i] < 0.0015) later(a[i], ACT_move, {(double)a[i]});
}

// 都市国家と、マス3つまでの小国をめぐる小競り合い（宣戦も占領もない）
void skirmish(State& w, int64_t y) {
    Rng& g = w.rng;
    const int64_t S = w.S, sea = w.SI ? w.N : 0;
    auto power = [&](int64_t s) { return std::popcount(w.U[s]) / 10.0; };
    Ints act, i, j;
    for (int64_t c = 0; c < w.K; c++)
        if (w.own[c] >= 0) act.push_back(c);
    for (int64_t c : act) {
        const int64_t s = w.own[c];
        double p = w.par_attack * 0.8;
        if (s < S) p = (float)((float)w.par_attack * std::exp(0.3f * w.rulers_eff[s * 6 + 3])) * (float)(w.civ[s] == 0) * F_ATT[w.form[s]] * (w.eco_paid[s] < 0.7 ? 0.5 : 1);
        if (g.random() < p) i.push_back(c);
    }
    {
        Ints side = dice(g, 0, 6, i.size()), from;
        for (size_t k = 0; k < i.size(); k++)
            if (int64_t t = w.nb[i[k] * 6 + side[k]]; t >= 0) from.push_back(i[k]), j.push_back(t);
        i = from;
    }
    if (sea) {                                                     // 船で
        Ints m;
        for (int64_t k : dice(g, 0, sea, std::max<int64_t>(1, sea / 60)))
            if (w.SD[k] <= std::max(100 + 0.12 * y, 200.0)) m.push_back(k);
        auto f = draws(g, m.size());
        for (size_t k = 0; k < m.size(); k++) {
            const int64_t a = w.SI[m[k]], b = w.SJ[m[k]];
            i.push_back(f[k] < 0.5 ? a : b), j.push_back(f[k] < 0.5 ? b : a);
        }
    }
    auto u = draws(g, i.size());
    const float now = (float)w.now();
    Ints from, to;
    for (size_t k = 0; k < i.size(); k++) {
        const int64_t a = w.own[i[k]], b = w.own[j[k]];
        if (a < 0 || b < 0 || a == b || w.occ[j[k]] >= 0) continue;
        if (a < S && b < S) {
            const int64_t ab = a * S + b;
            if (!((w.n[a] <= 3 || w.n[b] <= 3) && w.wars_lord[b] < 0 && !w.wars_ally[ab] && w.wars_lord[a] != b && w.wars_truce[ab] < now && w.wars_war[ab] == 0 && !w.atwar[b] && u[k] < 0.35)) continue;
        }
        from.push_back(i[k]), to.push_back(j[k]);
    }
    std::map<int64_t, int64_t> won;                                // 取られるマス → 取る側のマス（同じマスなら先のもの）
    for (size_t k = 0; k < from.size(); k++) {
        const int64_t a = w.own[from[k]], b = w.own[to[k]];
        double pa = a < S ? 1 + w.n[a] * w.Ub[a] * std::exp(0.13f * w.rulers_eff[a * 6 + 1]) : 1 + power(from[k]);
        double pd = (b < S ? 1 + w.n[b] * w.Ub[b] : 1 + power(to[k])) + w.def_[to[k]];
        if (g.random() < (pa - pd) / pa) won.try_emplace(to[k], from[k]);
    }
    Ints when = dice(g, 0, 12, won.size());
    std::set<int64_t> moved;
    size_t at = 0;
    for (auto& [t, f] : won) {
        const int m = (int)when[at++];
        if (moved.count(f) || moved.count(t)) continue;
        const int64_t a = w.own[f], b = w.own[t];
        if (a >= S && b >= S) moved.insert(f);
        moved.insert(t);
        w.later(-1, ACT_seize, {(double)f, (double)t, (double)a, (double)b}, m);
    }
}

// 遠い地方・異民族の地方の離反と、国の崩壊
void breakup(State& w, int64_t y) {
    Rng& g = w.rng;
    const size_t m = w.cs.size();
    std::vector<double> x(m), all(w.S);
    for (size_t i = 0; i < m; i++) {
        const int64_t c = w.cs[i], s = w.os[i];
        if (w.own[c] != s || w.occ[c] >= 0) continue;              // この年のうちに動いた所は除く
        const float ident = w.folk_ident[std::max(w.folk_dom[c], 0)], odd = w.faith_odd[c];
        const bool alien = w.alien[i];
        float other = 1 + (float)alien * (0.5f + 1.3f * ident) * (1 - 0.3f * w.rulers_eff[s * 6 + 4]);
        double v = std::max(w.far[i] / w.reach[s] - 1.0, 0.0) * other * (1 + 0.25f * std::min(w.def_[c], 3.0f));
        v += 0.10 * alien * ident * (w.since[c] < y - 5);
        x[i] = v * (1 + 0.5f * odd) + 0.03f * odd;                 // odd: 国教と違う教えの土地
    }
    for (size_t i = 0; i < m; i++) all[w.os[i]] += x[i];
    w.strain = x;
    Ints a = living(w), big;
    auto u = draws(g, a.size());
    for (size_t i = 0; i < a.size(); i++) {
        const int64_t s = a[i];
        double mx = all[s] / std::max<int64_t>(w.n[s], 1);
        double rate = w.par_secede * mx * std::exp(-2.0 * (w.leg[s] - 0.5)) * (0.35 + 1.3 * w.unrest[s]) * (w.civ[s] > 0 ? 1.6 : 1) * (w.n[s] >= 4);
        if (u[i] < 1 - std::exp(-rate)) w.later(s, ACT_revolt, {(double)s});
    }
    for (int64_t s : a)
        if (w.n[s] >= 8) big.push_back(s);
    u = draws(g, big.size());
    for (size_t i = 0; i < big.size(); i++) {                      // 崩壊
        const int64_t s = big[i];
        double h = 0.0004 + w.par_collapse * std::max(0.32 - w.leg[s], 0.0) / 0.32 + 0.010 * std::max(w.unrest[s] - 0.75, 0.0) + 0.004 * (w.civ[s] > 0);
        if (u[i] < h) w.later(s, ACT_collapse, {(double)s});
    }
}

// 飛び地の整理、滅んだ国の片づけ
void tidy(State& w, int64_t y) {
    const int64_t S = w.S;
    if (y % 10 == 5) {
        std::vector<int32_t> a, b, comp;
        for (int64_t e = 0; e < w.E; e++)
            if (int64_t o = w.own[w.EI[e]]; state_of(w, o) && o == w.own[w.EJ[e]]) a.push_back(w.EI[e]), b.push_back(w.EJ[e]);
        components(Graph(w.K, a, b), comp);
        std::map<int32_t, Ints> off;                               // 都とつながっていない土地のかたまり
        for (int64_t c = 0; c < w.K; c++)
            if (int64_t s = w.own[c]; state_of(w, s) && w.occ[c] < 0 && !(w.alive[s] && comp[c] == comp[w.cap[s]])) off[comp[c]].push_back(c);
        for (auto& [_, c] : off) {
            const int64_t s = w.own[c[0]];
            if (!state_of(w, s) || !w.alive[s] || w.n[s] <= (int64_t)c.size()) continue;
            std::map<int64_t, int> by;                             // まわりの国
            bool sea = false;
            for (int64_t i : c) {
                sea |= w.coast[i];
                for (int k = 0; k < 6; k++)
                    if (int64_t j = w.nb[i * 6 + k]; j >= 0 && state_of(w, w.own[j]) && w.own[j] != s) by[w.own[j]]++;
            }
            int64_t top = -1;
            for (auto& [t, n] : by)
                if (top < 0 || n > by[top]) top = t;
            if (top >= 0 && c.size() <= 3 && !w.wars_war[s * S + top] && (!sea || w.rng.random() < 0.3))
                transfer(w, c, top, y, false);
            else if (!sea || w.rng.random() < 0.04) {
                if (c.size() >= 2)
                    split_off(w, s, c, y, "飛び地", {.war = 0});
                else
                    w.own[c[0]] = (int32_t)(S + c[0]);
            }
        }
    }
    std::fill_n(w.n, S, 0);
    for (int64_t c = 0; c < w.K; c++)
        if (state_of(w, w.own[c])) w.n[w.own[c]]++;
    Ints gone, a;
    for (int64_t s : living(w))
        if (w.n[s] == 0) gone.push_back(s);
    for (int64_t s : gone) kill(w, s, y);
    rulers::enroll(w, y);
    for (int64_t s : living(w))                                    // 1マスに縮んだ国は、30年で都市国家に戻る
        if (w.n[s] == 1 && y - w.hand[s] > 0) a.push_back(s);
    auto u = draws(w.rng, a.size());
    for (size_t i = 0; i < a.size(); i++)
        if (u[i] < 0.04 && !w.atwar[a[i]]) kill(w, a[i], y);
}

// ---- 記録 -----------------------------------------------------------------
void record(State& w, int64_t y) {
    if (y % 50 == 0) {                                             // 過去の年の景色（畑と町の明かり）のため
        auto& [v] = w.pop_log.data;
        v.insert(v.end(), w.eco_N, w.eco_N + w.K);
        w.pop_log.rows.push_back({w.K});
    }
    {
        auto& [cell, now, mon] = w.log.data;
        const size_t old = cell.size();
        for (int64_t c = 0; c < w.K; c++) {
            const int64_t o = w.own[c], v = o >= w.S ? w.cell[o - w.S] : o >= 0 ? w.uid[o] : -1;
            if (v != w.was[c]) cell.push_back((int32_t)w.cell[c]), now.push_back((int32_t)v), mon.push_back(w.chg[c]);
            w.was[c] = v;
        }
        w.log.rows.push_back({(int64_t)(cell.size() - old)});
        std::fill_n(w.chg, w.K, 0);
    }
    const int64_t k = w.ev_at, n = w.events.size() - k;            // この年の出来事を、月の順に並べる
    Ints o = np_argsort(n, [&](int64_t i) { return w.evm[k + i]; });
    auto sort = [&](auto& log) {
        auto old = log.rows;
        for (int64_t i = 0; i < n; i++) log[k + i] = old[k - log.base + o[i]];
    };
    sort(w.events), sort(w.whys), sort(w.evm);
    w.ev_at = w.events.size();
    if (y % 5) return;
    std::vector<double> area(w.S);
    for (int64_t c = 0; c < w.K; c++)
        if (state_of(w, w.own[c])) area[w.own[c]] += w.area[c];
    auto& [v] = w.series.data;
    int64_t rows = 0;
    for (int64_t s : living(w)) {
        if (w.n[s] < 3) continue;
        for (double x : {(double)y, (double)w.uid[s], (double)w.n[s], w.pop_[s], w.eco_gold[s], w.eco_rev[s], w.wars_men[s], w.leg[s] * 100, w.unrest[s] * 100, (double)w.wars_stance[s], (double)w.rul[s], w.foreign[s] * 100,
                         w.eco_out[s], w.eco_land[s], w.eco_trade[s], w.eco_mine[s], w.eco_pay[s] / 5, w.eco_army[s], area[s], w.roads_km[s]})
            v.push_back((float)x);
        rows++;
    }
    w.series.rows.push_back({rows});
    std::fill_n(w.eco_pay, w.S, 0.0);
}

// この月に持ち主が変わったマスに、月を書く。敵に占領されている土地も、変わった分だけ残す
void moved(State& w) {
    auto& [cell, by] = w.held_log.data;
    const size_t old = cell.size();
    for (int64_t c = 0; c < w.K; c++) {
        const int64_t h = w.occ[c] >= 0 ? w.uid[w.occ[c]] : -1;
        if (h != w.held[c]) cell.push_back((uint16_t)w.cell[c]), by.push_back((int32_t)h), w.held[c] = h;
        if (w.own[c] != w.prev[c]) w.chg[c] = (uint8_t)w.mon, w.prev[c] = w.own[c];
    }
    if (cell.size() > old) w.held_log.rows.push_back({w.y * 12 + w.mon, (int64_t)(cell.size() - old)});
}

void step(State& w, int64_t y) {
    w.y = y, w.mon = 0;
    for (auto& m : w.agenda) m.clear();
    activate(w, y);
    tally(w, y);
    cause::snap(w);
    economy::year(w, y);
    quake::year(w, y);
    roads::year(w, y);
    court::year(w, y);
    rulers::year(w, y);
    govern(w, y);
    traits(w, y);
    wars::year(w, y);
    skirmish(w, y);
    breakup(w, y);
    unions::year(w, y);
    church::year(w, y);
    for (int m = 0; m < 12; m++) {
        w.mon = m;
        if (m % 3 == 0) season::quarter(w, m);
        for (size_t i = 0; i < w.agenda[m].size(); i++) {          // 起きたことが、同じ月の予定を足すことがある
            const Plan_ p = w.agenda[m][i];
            if (p.s < 0 || (w.alive[p.s] && w.made[p.s] == p.made)) run_act(w, y, {p.act, p.args});
        }
        wars::month(w, y, m);
        if (m == w.quiet) folk::year(w, y), faith::year(w, y);     // 民族と宗教は年に1度。月は年ごとに変える
        moved(w);
    }
    tidy(w, y);
    moved(w);
    w.quiet = (w.quiet * 5 + 4) % 12;
    record(w, y);
}

void close(State& w, int64_t y) {
    wars::close(w, y);
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s]) w.states[w.uid[s]].top = w.top_n[s];
}
}  // namespace nations
