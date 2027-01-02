// 軍の位置と会戦。大きな戦争だけが、ここで1か月ずつ計算される。
//
// 国の兵は、都の守り、国境の守備、遠征軍に分かれる。遠征軍は大きな戦争のあいだだけ集められ、いるマスと率いる人を持つ。
//   動く    1か月に約300km（1日10km。荷車を連れた軍の、休みを入れた平均）。地形、季節、海で遅くなり、街道で速くなる
//   食べる  都からの荷と、その土地の蓄えで養う。足りない分だけ、病気と逃亡で減る
//   通る    自分の国、同じ側で戦う国、同盟国、どの国のものでもない土地だけを通れる。敵の土地は、1マスずつ占領しながら進む。ほかの国の土地には入れない
//   孤立    帰る道を断たれた軍は、敵の土地を占領しながら帰ろうとし、追撃を受ける。同盟国でない国の中では動けない。どちらも、やがて降伏して捕虜になる
//   捕虜    交換か身代金で帰る。どちらもなければ奴隷にされる
//   落とす  敵の土地を1マスずつ占領する。都は時間がかかる
//   戦う    敵の軍と隣り合うと、両軍の見積もりから会戦になるかを決め、6つの段階に分けて計算する
// 会戦の種類（包囲、待ち伏せ、奇襲）は、地形、天気、軍の分かれ方、両軍の将軍の能力がそろったときに起きる。勝ち負けを先に決めることはない。
//
// 目安にした数字: 会戦の損害は、勝った側 約5%、負けた側 約14%（Krentz 1985、古代ギリシアの重装歩兵の会戦。論文は読めておらず、ほかの文献の引用で確かめただけ）。
// 行軍の速さは、全軍で1日 約13〜24km（休みの日を除く）。
// そのほかの率と重みは、ここで決めた値（出典なし）。
//
// 道探し（way）は way.cpp。乱数（armies_rng）を引く順や、数を足す順を変えると、同じ種でも別の歴史になる。
#include <functional>

#include "num.h"
#include "parts.h"
#include "text.h"

namespace armies {
}

namespace {
enum Mode { GATHER, ADVANCE, TAKE, SIEGE, WINTER, REST, RETREAT, GUARD, GONE, STUCK, BREAK };      // BREAK は記録にだけ使う（帰る道を断たれた軍の ADVANCE）
enum Type { FIELD, ROUND, AMBUSH, RAID, RELIEF };
constexpr int64_t BIG[] = {10, 30};                                     // 大きな戦争: 両国がこの広さ（マス）以上で、大きいほうがこの広さ以上
constexpr int64_t OWN = 20;                                             // この広さの同盟国は、自分の軍を出す。小さい国の兵は、主な国の軍に加わる
constexpr int64_t TWO = 90;                                             // この広さから、軍を2つに分ける
constexpr double NEAR_KM = 190;                                         // 隣のマスまでの距離の上限 km
constexpr double RANSOM = 10;                                           // 捕虜1人の身代金。兵1人の2年分の給料
constexpr double TOWN = 6e4;                                            // この人数から上の町は、囲んで落とす
const Ints GENERAL = {0, 1};                                            // 将軍を選ぶ能力（統率、攻め）

using Hosts = std::vector<std::shared_ptr<Host>>;
using Skill = std::array<double, 4>;                                    // 統率、攻め、守り、奇襲

int64_t now(const State& w) { return w.y * 12 + w.mon; }
const int8_t* sides(const State& w, int64_t war) { return w.wars_side + war * w.S; }
bool of_side(const State& w, int64_t war, int64_t o, int64_t side) { return w.is_state(o) && sides(w, war)[o] == side; }
using armies::holder, armies::land;
double km(const State& w, int64_t a, int64_t b) { return arc_km(w.pos + a * 3, w.pos + b * 3); }
double speed(const State& w, int64_t m, int64_t c) { return w.season_speed[m * w.K + c]; }
double road(const State& w, int64_t c, int64_t j) {                     // となりのマスへの、街道による時間の倍率
    for (int i = 0; i < 6; i++)
        if (w.nb[c * 6 + i] == j) {
            int64_t e = w.roads_eid[c * 6 + i];
            return e >= 0 && w.roads_q[e] > 0 ? 1 - w.roads_gain * w.roads_q[e] : 1;
        }
    return 1;
}
Hosts& host_side(State& w, int64_t war, int64_t side) { return (*w.armies_at.find(war))[side - 1]; }
double allied(const Host& h) {
    double r = 0;
    for (auto& a : h.allies) r += a.second;
    return r;
}
template <class F> double total(const Hosts& v, F f) {
    double r = 0;
    for (auto& h : v) r += f(*h);
    return r;
}
double men_of(const Host& h) { return h.men; }

// 軍のいる所の記録。動いたとき、することが変わったとき、半年ごとに書く
int64_t doing(const Host& h) { return h.cut > 0 && h.mode == ADVANCE ? BREAK : h.mode; }
void note(State& w, Host& h) {
    int64_t t = now(w);
    Ints at = {h.c, doing(h)};
    if (at == h.seen && t - h.last < 6) return;
    w.armies_track.add({h.id, t, w.cell[h.c], h.mode != GONE ? (int64_t)(h.men / 10 + 0.5) : 0, at[1], h.gid, h.king});
    h.seen = at, h.last = t;
}

// ---- 人 ----
// 手のあいている将軍のうち、一番すぐれた者が率いる
void command(State& w, Host& h) {
    Ints busy;
    for (auto& [war, v] : w.armies_at.items)
        for (int64_t side : {h.side - 1, 2 - h.side})
            for (auto& x : v[side])
                if (x->s == h.s && x.get() != &h) busy.push_back(x->gen);
    h.gen = court::best(w, h.s, GENERAL, 1, busy);
    h.gid = h.gen >= 0 ? w.court_id[h.s * 9 + h.gen] : -1;
}

void with_king(State& w, Host& h) {
    int64_t s = h.s;
    float age = w.rulers_age[s];
    if (elected(w.form[s]) || !(16 <= age && age <= 62) || w.rulers_row[s] < 0 || w.wars_lordk[s] == 3) return;
    const float* ab = w.rulers_ab + s * 6;
    double p = clip(0.22 + 0.12 * (double)ab[1] + 0.08 * (double)ab[3] + 0.25 * (w.form[s] == KHAN), 0.03, 0.75) * (w.rulers_sex[s] ? 0.15 : 1);
    if (w.armies_rng.random() < p) h.king = w.rulers_row[s];
}

// 将軍が死んだり、君主が代わったりしていないか
void check_people(State& w, Host& h) {
    if (h.gen >= 0) {
        int64_t i = w.court_id[h.s * 9 + h.gen];
        if (i != h.gid) {
            if (i >= 0 && w.court_people[i].same == h.gid)              // 国号が替わっただけで、同じ人
                h.gid = i;
            else
                command(w, h);
        }
    } else
        command(w, h);
    if (h.king >= 0 && w.rulers_row[h.s] != h.king) h.king = -1;
}

// 率いる人の能力。君主がいれば、よいほうの指図に従う
Skill skill(const State& w, const Host& h) {
    Skill a = {-0.4, -0.2, -0.2, -0.2};
    if (h.gen >= 0)
        for (int i = 0; i < 4; i++) a[i] = w.court_ab[(h.s * 9 + h.gen) * 7 + i];
    if (h.king >= 0) {
        double m = w.rulers_ab[h.s * 6 + 1], amb = w.rulers_ab[h.s * 6 + 3];
        Skill k = {0.8 * m, 0.6 * m + 0.3 * amb, 0.6 * m - 0.2 * amb, 0.4 * m};
        if (k[0] + 0.5 * (k[1] + k[2]) > a[0] + 0.5 * (a[1] + a[2])) return k;
    }
    return a;
}

// 兵1人の強さ。将軍の分は含まない
double quality(const State& w, const Host& h) {
    int64_t s = h.s;
    return ((0.6 + 0.8 * w.leg[s]) * std::pow(w.eco_paid[s], 0.5) * (w.con[s] ? 1.1 : 1) * (w.civ[s] > 0 ? 0.6 : 1) * (1 + 1.3 * w.wars_mil[s])) * (0.55 + 0.45 * h.sup) * (1 - 0.35 * h.tired) * (0.5 + 0.5 * h.mor);
}

// 騎兵の割合
double horse(const State& w, int64_t s) {
    if (w.form[s] == KHAN) return 0.70;
    const bool* t = w.eco_T + w.cap[s] * 12;
    return 0.04 + (0.05 * t[3] + 0.12 * t[5]) * w.eco_has[s * 3 + 2];
}

double force(const State& w, const Host& h) { return h.men * quality(w, h) * std::exp(0.16 * skill(w, h)[0]) * (h.cut > 0 ? 0.5 : 1); }

// 将軍が指図しているか（君主より統率がよいか）
bool leads(const State& w, const Host& h) { return h.gen >= 0 && (double)w.court_ab[(h.s * 9 + h.gen) * 7] > 0.8 * (double)w.rulers_ab[h.s * 6 + 1]; }

// ---- 集める・解く ----
void disband(State& w, Host& h) {
    h.mode = GONE;
    note(w, h);
    w.armies_hosts[h.id][4] = now(w);
    if (w.alive[h.s]) w.armies_field[h.s] = std::max(w.armies_field[h.s] - h.men + allied(h), 0.0);
}

// 軍から x 人が減る。国の兵も、そのぶん減る
void lose(State& w, Host& h, double x) {
    double* men = w.wars_men;
    double k = std::min(x / std::max(h.men, 1.0), 1.0);
    h.men -= k * h.men;
    for (auto& [s, n] : h.allies) {
        men[s] = std::max(men[s] - k * n, 0.0);
        x -= k * n;
        n *= 1 - k;
    }
    men[h.s] = std::max(men[h.s] - std::max(x, 0.0), 0.0);
    w.armies_field[h.s] = std::max(w.armies_field[h.s] - std::max(x, 0.0), 0.0);
}

// ---- 動く ----
// 国の席ごとの、軍が入れるか。1 自分の側の国と同盟国、2 敵の国（占領しながら進む）、0 ほかの国、-1 敵の国（退くときは入れない）
std::vector<int8_t> gate(const State& w, const Host& h, bool back) {
    const int8_t* side = sides(w, h.w);
    std::vector<int8_t> g(w.S);
    for (int64_t o = 0; o < w.S; o++) g[o] = side[o] == h.side ? 1 : side[o] ? (back ? -1 : 2) : w.wars_ally[h.s * w.S + o];
    return g;
}

Ints way(const State& w, const Host& h, int64_t goal, bool back = false) {
    int32_t out[1024];                                                  // 調べるのは900マスまでなので、道はこれより短い
    int n = armies::way(w, gate(w, h, back).data(), (int)h.c, (int)goal, 900, out);
    return Ints(out, out + n);
}

void go(const State& w, Host& h, int64_t goal, int64_t mode = ADVANCE) {
    if (goal != h.aim || h.path.empty()) h.path = goal != h.c ? way(w, h, goal, mode == RETREAT) : Ints();
    h.aim = goal, h.mode = mode;
}

// 都のほうへ退く。都で負けた軍は、城壁の中に残る
void back(const State& w, Host& h, size_t far) {
    if (h.c == w.cap[h.s] && w.occ[h.c] < 0) {
        h.path.clear(), h.mode = GUARD, h.aim = -1, h.prog = h.left = 0, h.wary = 1, h.ring = 0;
        return;
    }
    Ints p = way(w, h, w.cap[h.s], true);
    if (p.empty()) p = way(w, h, -1, true);
    h.mode = p.empty() ? REST : RETREAT, h.aim = -1, h.prog = 0, h.left = 300, h.wary = 1, h.ring = 0;
    if (p.empty()) h.rest = 2;
    const int64_t o = land(w, h.c);
    h.cut = !p.empty() || (w.is_state(o) && gate(w, h, true)[o] == 1) ? 0 : std::max<int64_t>(h.cut, 1);
    if (p.size() > far) p.resize(far);
    h.path = p;
}

// つぎに落とす敵の土地、または取り返す自分の土地。なければ、守る所
int64_t target(State& w, const Host& h, const War& r) {
    const int8_t* side = sides(w, h.w);
    const int64_t foe = 3 - h.side, other = h.side == 1 ? r.B[0] : r.A[0];
    auto pick = [&](const Ints& c, double k) {
        int64_t best = -1;
        double top = 0;
        for (int64_t i : c) {
            double v = (1 + k * std::log1p(w.eco_N[i] / 3e4)) / (arc_km(w.pos + i * 3, w.pos + h.c * 3) + 250);
            if (k != 0) {                                               // 味方の土地に囲まれた所から取り、前線をそろえて進む
                int64_t n = 0;
                for (int e = 0; e < 6; e++) n += w.nb[i * 6 + e] >= 0 && of_side(w, h.w, holder(w, w.nb[i * 6 + e]), h.side);
                v = v * (1 + 0.3 * (double)n);
            }
            for (auto& x : host_side(w, h.w, h.side))                   // 味方の軍が受け持つ所は、まかせる
                if (x->id < h.id && km(w, i, x->aim >= 0 ? x->aim : x->c) < 350) v = v * 0.3;
            if (best < 0 || v > top) best = i, top = v;
        }
        return best;
    };
    Ints lost, c;
    for (int64_t i = 0; i < w.K; i++)
        if (w.occw[i] == h.w && w.own[i] == h.s && side[w.occ[i] < 0 ? w.occ[i] + w.S : w.occ[i]] == foe) lost.push_back(i);
    double mine = total(host_side(w, h.w, h.side), men_of), his = total(host_side(w, h.w, foe), men_of) + 0.25 * w.wars_men[other];
    bool weak = mine < 0.9 * his;
    if (h.side == 2 && mine < 0.35 * his) return h.c != w.cap[h.s] ? w.cap[h.s] : -1;      // 大きく劣る守り手は、都にこもる
    if (h.side == 2 && weak)                                            // 劣る側は、敵の軍のそばの土地を取り返しに行かない
        for (auto& f : host_side(w, h.w, foe)) std::erase_if(lost, [&](int64_t i) { return !(km(w, i, f->c) > 450); });
    if (h.side == 2 && !lost.empty()) return pick(lost, 0);
    if (h.side == 1 && weak && h.wary > 0.3) return -1;                 // 負けた攻め手は、しばらく攻めに出ない
    if (h.side == 2 && weak) {                                          // 守る側は、狙われた土地の近くで待つ
        for (int64_t i : r.goal)
            if (w.own[i] == h.s && w.occ[i] < 0) c.push_back(i);
        int64_t to = c.empty() ? w.cap[h.s] : pick(c, 0);
        return to == h.c ? -1 : to;
    }
    auto add = [&](int64_t i) { if (of_side(w, h.w, holder(w, i), foe)) c.push_back(i); };
    if (h.side == 1)
        for (int64_t i : r.goal) add(i);
    else
        for (int64_t i = 0; i < w.K; i++)
            if (w.own[i] == other) add(i);
    if (h.side == 1 && c.empty()) {
        if (!lost.empty()) return pick(lost, 0);
        if (mine > 1.3 * his && w.occ[w.cap[other]] < 0) return w.cap[other];      // 狙った土地を取りおえ、なお優勢なら、都へ進む
    }
    return pick(c, 0.5);
}

// 軍が国 o に降伏し、捕虜になる
void surrender(State& w, Host& h, War& r, int64_t o) {
    double* men = w.wars_men;
    nations::event(w, w.y, "降伏", {.a = h.s, .b = o, .cell = h.c, .val = (double)(int64_t)h.men, .size = (int64_t)clip(h.men / 1000, 5, 120),
                    .hint = std::format("味方の土地へ戻る道を断たれて{}か月。{}人が武器を捨て、捕虜になった", h.cut, comma(h.men))});
    std::vector<std::pair<int64_t, double>> all = {{h.s, std::max(h.men - allied(h), 0.0)}};
    all.insert(all.end(), h.allies.begin(), h.allies.end());
    for (auto& [s, n] : all)
        if (w.alive[s] && n >= 1) {
            w.armies_taken.push_back({w.uid[s], s, w.uid[o], o, n, now(w)});
            men[s] = std::max(men[s] - n, 0.0);
        }
    if (h.gen >= 0) {
        court::leave(w, h.s, h.gen, 11);
        h.gen = h.gid = -1;
    }
    h.king = -1;
    r.bs = clip(r.bs + (h.side == 1 ? -0.1 : 0.1), -0.6, 0.6);
    std::erase_if(host_side(w, h.w, h.side), [&](auto& x) { return x.get() == &h; });
    disband(w, h);
}

// 帰る道を断たれた軍の、この月にすること。断たれていなければ false
bool cut_off(State& w, Host& h, War& r) {
    Rng& g = w.armies_rng;
    const int64_t o = land(w, h.c);
    const int k = w.is_state(o) ? gate(w, h, false)[o] : 1;
    if (k && h.cut <= 0) return false;
    if (k == 1 && (o >= 0 || !way(w, h, w.cap[h.s], true).empty())) {    // 味方の土地か、都へ帰れる所まで来た
        h.cut = 0;
        return false;
    }
    if (k == 0) {                                                       // 足もとの土地が、独立や講和で他国のものになった。となりが味方か、だれのものでもない土地なら、そこへ下がる
        const auto open = gate(w, h, true);
        int64_t out = -1;
        for (int i = 0; i < 6; i++)
            if (int64_t j = w.nb[h.c * 6 + i]; j >= 0 && !armies::shut(w, open.data(), j) && (out < 0 || (holder(w, j) == h.s && holder(w, out) != h.s))) out = j;
        if (out >= 0) {
            h.path = {out}, h.mode = RETREAT, h.aim = -1, h.prog = h.ring = 0, h.rest = 0, h.cut = 0;
            return true;
        }
        if (w.parent[o] == w.uid[h.s] && w.y - w.born[o] <= 1) {        // 自国から分かれたばかりの国。兵は、その国に付く
            const double n = std::max(h.men - allied(h), 0.0);
            w.wars_men[h.s] = std::max(w.wars_men[h.s] - n, 0.0);
            w.wars_men[o] += n;
            std::erase_if(host_side(w, h.w, h.side), [&](auto& x) { return x.get() == &h; });
            disband(w, h);
            return true;
        }
    }
    h.cut++;
    if (k == 0) {                                                       // 同盟国でない国の中。動けない
        h.mode = STUCK, h.path.clear(), h.aim = -1, h.prog = h.left = 0, h.rest = 0;
        if (g.random() < 0.08 * h.cut) surrender(w, h, r, o);
        return true;
    }
    if (k == 2 && g.random() < 0.06 * h.cut * (1 - h.sup)) {
        surrender(w, h, r, o);
        return true;
    }
    const bool taking = h.mode == TAKE || h.mode == SIEGE;
    if (h.rest > 0) {
        h.rest--;
        h.mode = taking ? h.mode : REST, h.path.clear();
        return true;
    }
    if (of_side(w, h.w, holder(w, h.c), 3 - h.side)) {                  // 通り道の敵の土地を、落としてから進む
        h.mode = taking ? h.mode : ADVANCE, h.path.clear();
        return true;
    }
    h.path = way(w, h, -1);
    h.mode = h.path.empty() ? GUARD : ADVANCE, h.aim = h.path.empty() ? -1 : h.path.back();
    return true;
}

// この月に、どこへ向かって何をするか
void order(State& w, Host& h, War& r, int64_t m) {
    h.wary *= 0.85;
    if (cut_off(w, h, r)) return;
    if (h.mode == RETREAT && !h.path.empty()) return;
    if (h.rest > 0) {
        h.rest--;
        if (h.mode != GATHER && h.mode != TAKE && h.mode != SIEGE) h.mode = REST;      // 攻めている土地は、会戦のあとも囲みつづける
        h.path.clear();
        return;
    }
    if ((h.mode == RETREAT || h.mode == REST) && (h.mor < 0.6 || h.tired > 0.5)) {
        h.mode = REST, h.path.clear();
        return;
    }
    double near = 1e9;
    Host* foe = nullptr;
    for (auto& f : host_side(w, h.w, 3 - h.side)) {
        double d = f->mode != STUCK ? km(w, h.c, f->c) : 1e9;
        if (d < near) near = d, foe = f.get();
    }
    bool mine = of_side(w, h.w, holder(w, h.c), h.side);
    if (speed(w, m, h.c) < 0.55 && h.mode != SIEGE && h.mode != TAKE && near > NEAR_KM) {      // 雪や長雨のあいだは動かない
        h.mode = WINTER, h.path.clear();
        return;
    }
    if (foe && near < 700) {
        double x = force(w, h) / std::max(force(w, *foe), 1.0);
        bool inside = of_side(w, h.w, holder(w, foe->c), h.side);       // 敵が自分の土地にいる
        bool busy = (h.mode == TAKE || h.mode == SIEGE) && !mine;       // 攻めている土地は、敵が近くに来ても、落とすまで離れない
        if (!busy && x > 0.75 * std::exp(-0.25 * skill(w, h)[1]) * (1 + h.wary) && (inside || near < 300)) {
            go(w, h, foe->c);
            if (!h.path.empty() || foe->c == h.c) return;                // 敵のいる所へ通れないときは、ほかのことをする
        }
        if (mine && h.c == foe->c && h.c == w.cap[h.s]) {                // 都を囲まれたら、城壁の中から出ない
            h.mode = GUARD, h.path.clear();
            return;
        }
        if (x < (mine ? 0.25 : 0.45) && near < 300) return back(w, h, 3);
        if (mine && near < (x < 0.85 ? 450 : 300) && (x < 0.85 || h.wary > 0.1)) {      // 敵より弱い軍と、退いてきた軍は、敵が去るか、兵がそろうまで自分の土地を守る
            h.mode = GUARD, h.path.clear();
            return;
        }
    }
    if (of_side(w, h.w, holder(w, h.c), 3 - h.side)) {                  // 敵の土地にいるなら、落とすまで先へ進まない
        if (h.mode != TAKE && h.mode != SIEGE) h.mode = ADVANCE;
        h.path.clear();
        return;
    }
    if (h.aim >= 0 && !h.path.empty() && h.mode == ADVANCE && (w.mon + h.id) % 3) return;
    int64_t c = target(w, h, r);
    if (c < 0)
        h.mode = GUARD, h.path.clear();
    else {
        go(w, h, c);
        if (h.path.empty()) h.mode = GUARD;
    }
}

void march(State& w, Host& h, int64_t m) {
    if (h.path.empty() || h.rest > 0 || (h.mode != ADVANCE && h.mode != RETREAT)) {
        h.left = 0;
        return;
    }
    const Hosts& foes = host_side(w, h.w, 3 - h.side);
    const auto open = gate(w, h, h.mode == RETREAT);
    h.left = std::min(h.left + 300 * (1 - 0.3 * h.tired), 700.0);
    const int64_t start = h.c;
    while (!h.path.empty()) {
        int64_t j = h.path[0];
        if (armies::shut(w, open.data(), j)) {                     // 道を決めたあとで、持ち主が変わった
            h.path.clear();
            break;
        }
        bool stop = false;                                              // 退く軍は、敵の軍のいる所を通り抜けられない
        for (auto& x : foes) stop = stop || (h.mode == RETREAT && x->c == j);
        if (stop) {
            h.path.clear();
            break;
        }
        double d = km(w, h.c, j), f = road(w, h.c, j), v = speed(w, m, j);      // 街道では速く進み、ぬかるみや雪にも妨げられにくい
        double need = d < NEAR_KM ? d * w.rough[j] * f / std::max(v + (1 - f) * (1 - v), 0.2) : 0.6 * d + 200;
        if (h.left < need) break;
        h.left -= need;
        if (h.c != start) w.armies_track.add({h.id, now(w), w.cell[h.c], (int64_t)(h.men / 10 + 0.5), doing(h), h.gid, h.king});      // 1か月に何マスも進むときは、途中のマスも残す
        h.c = j, h.path.erase(h.path.begin());
        h.prog = h.ring = 0;
        if (h.mode != ADVANCE) continue;
        bool met = of_side(w, h.w, holder(w, h.c), 3 - h.side);         // 敵の土地は、落としてから先へ進む
        for (auto& x : foes) met = met || km(w, h.c, x->c) < 60;
        if (met) {
            h.path.clear();
            break;
        }
    }
    if (h.path.empty()) {
        h.left = 0;
        if (h.mode == RETREAT) h.mode = REST, h.rest = 2;
    }
}

// ---- 会戦の部品 ----
int64_t sky_of(State& w, int64_t c, int64_t m) {                        // 0 晴れ、1 くもり、2 雨、3 霧、4 雪
    double P = w.season_P[m * w.K + c], T = w.season_T[m * w.K + c], u = w.armies_rng.random();
    double rain = clip(P / 10, 0.03, 0.7);
    return u < rain ? (T < 0 ? 4 : 2) : u < rain + 0.07 ? 3 : u < rain + 0.35 ? 1 : 0;
}

// 負けた軍の、率いる人の運命。1 将軍の戦死、2 将軍が捕らわれる、4 君主の戦死
int64_t fall(State& w, Host& h, double p) {
    Rng& g = w.armies_rng;
    int64_t out = 0;
    if (h.gen >= 0 && g.random() < p) {
        out = g.random() < 0.6 ? 1 : 2;
        court::leave(w, h.s, h.gen, out == 1 ? 4 : 11);
        h.gen = h.gid = -1;
    }
    if (h.king >= 0 && g.random() < 0.55 * p) {
        out |= 4;
        w.armies_after.push_back({ACT_slain, {(double)h.s, (double)w.uid[h.s], (double)h.king, (double)w.armies_battles.size()}});
    }
    return out;
}

// 会戦の結果を、戦争と国につなげる
void result(State& w, int64_t war, int64_t k, Host* const L[2], const double loss[2], const double men0[2], int64_t routed, int64_t y) {
    const Battle b = w.armies_battles[k];
    for (int i : {0, 1}) {
        War& r = *w.wars_id.find(war);
        double& z = L[i]->side == 1 ? r.ea : r.ed;
        z = std::min(z + 0.5 * loss[i] * men0[i] / std::max(std::max(w.wars_men[L[i]->s], men0[i]), 1.0), 1.0);
    }
    int64_t size = (int64_t)clip((b.na + b.nb) / 1000.0, 5, 120), cell = w.back[b.cell];
    if (routed < 0) {
        if (size >= 10) nations::event(w, y, "引き分け", {.a = L[0]->s, .b = L[1]->s, .cell = cell, .val = (double)k, .size = size});
        return;
    }
    const int64_t e = 1 - routed;
    const Host &win = *L[e], &lose = *L[routed];
    double gone = loss[routed] * men0[routed], hurt = gone / std::max(w.wars_men[lose.s] + gone, 1.0);      // 負けた国が失った、兵の割合
    double v = clip(0.9 * hurt + 0.03 + 0.2 * (((routed == 0 ? b.da : b.db) & 4) != 0), 0, 0.5);
    War& r = *w.wars_id.find(war);
    r.bs = clip(r.bs + (win.side == 1 ? v : -v), -0.6, 0.6);
    bool less = men0[e] < 0.8 * men0[routed];
    if (win.gen >= 0) court::praise(w, win.s, 0.10 + 1.2 * v + 0.15 * less, win.gen);
    if (lose.gen >= 0) court::praise(w, lose.s, -0.15, lose.gen);
    double up = std::min(w.leg[win.s] + 0.06 * v, 0.95), down = std::max(w.leg[lose.s] - 0.10 * v, 0.05);
    w.leg[win.s] = up, w.leg[lose.s] = down;
    w.wars_mom[win.s] = std::min(w.wars_mom[win.s] + 0.5 * v, 1.5);
    nations::event(w, y, "会戦", {.a = win.s, .b = lose.s, .cell = cell, .val = (double)k, .size = size});
    if (!(hurt > 0.15)) return;
    for (int64_t t = 0; t < w.S; t++) {                                 // 大敗すると、従っていた国が離れる
        int64_t kind = w.wars_lordk[t];
        if (w.wars_lord[t] != lose.s || !w.alive[t] || (kind != 1 && kind != 2)) continue;
        if (w.armies_rng.random() < 0.9 * hurt * (kind == 1 ? 1.4 : 0.7)) w.armies_after.push_back({ACT_desert, {(double)t, (double)lose.s, (double)k}});
    }
}
}  // namespace

// ---- 大きな内側の関数。native/test/test_armies.cpp で、1つずつ確かめる ----
namespace armies {
// 2つ目の軍が集まる町。都から300km以上はなれた、一番人の多いマス
static int64_t second(const State& w, int64_t s) {
    int64_t best = -1;
    for (int64_t i = 0; i < w.K; i++)
        if (w.own[i] == s && w.occ[i] < 0 && km(w, w.cap[s], i) > 300 && (best < 0 || w.eco_N[i] > w.eco_N[best])) best = i;
    return best < 0 ? w.cap[s] : best;
}

// 国 s が、戦争 war に兵を出す
void muster(State& w, int64_t war, int64_t side, int64_t s, bool lead) {
    Hosts& mine = host_side(w, war, side);
    double all = w.wars_men[s], men = std::max(0.55 * all - w.armies_field[s], 0.15 * all);
    if (!lead && (w.n[s] < OWN || men < 300)) {                         // 小さい国の兵は、主な国の軍に加わる
        if (!mine.empty() && men > 20) {
            mine[0]->allies.push_back({s, 0.6 * men});
            mine[0]->men += 0.6 * men;
            mine[0]->full += 0.6 * men;
        }
        return;
    }
    if (men < 150) return;
    int generals = 0;
    for (int q = 1; q < 5; q++) generals += w.court_id[s * 9 + q] >= 0;
    bool two = w.n[s] >= TWO && generals >= 2;                          // 大国は、2人の将軍に分けて進む
    for (int k = 0; k <= (int)two; k++) {
        int64_t id = (int64_t)w.armies_hosts.size();
        w.armies_mine.find(war)->a.push_back(id);
        auto h = std::make_shared<Host>();
        h->id = id, h->s = s, h->w = war, h->side = side, h->c = k ? second(w, s) : w.cap[s];
        h->men = h->full = men * (!two ? 1.0 : k ? 0.4 : 0.6);
        w.armies_hosts.push_back({-1, w.uid[s], side, now(w), -1});
        command(w, *h);
        if (k == 0) with_king(w, *h);
        mine.push_back(h);
        w.armies_field[s] += h->men;
        note(w, *h);
    }
}

// 囲まれた都の蓄えが、何か月もつか。港のある都は、海からも運べる。荒れた土地では少ない
static double stock(const State& w, int64_t c) { return w.armies_store * (w.port_[c] ? 2.0 : 1.0) * (1 - 0.5 * (double)w.eco_dmg[c]); }

// いるマスが敵の土地なら、攻め落とす
void take(State& w, Host& h, int64_t m) {
    if (is_in(h.mode, {RETREAT, REST, WINTER, GATHER, STUCK}) || h.rest > 0) return;
    const int64_t c = h.c, war = h.w, o = holder(w, c);
    if (!of_side(w, war, o, 3 - h.side)) return;
    const Hosts& foes = host_side(w, war, 3 - h.side);
    bool cap = w.cap[o] == c;
    Hosts inside;
    for (auto& f : foes)
        if (f->c == c && f->mode != RETREAT) inside.push_back(f);
    if (!inside.empty() && !cap) return;
    h.mode = cap || w.eco_town[c] > TOWN ? SIEGE : TAKE, h.path.clear();
    bool free = w.own[c] == h.s;                                        // もとの自分の土地は、取り返しやすい
    const double* mil = w.wars_mil;
    double need = w.armies_pace * (0.25 * w.eco_N[c] + 2500) * (1 + 0.5 * (double)w.def_[c] * (1 - 0.3 * w.eco_T[c * 12 + 10])) * (cap ? 4.0 : 1.0) * (0.6 + 0.6 * w.armies_home[o]) * (free ? 0.5 : 1) * (1 + 1.3 * mil[o]) / (1 + 1.3 * mil[h.s]) * F_DEF[w.form[o]] / F_ATT[w.form[h.s]];
    need *= h.cut > 0 ? 0.5 : 1;                                        // 帰る道をあけるだけで、先へ進む
    need *= 1 + 2 * total(inside, men_of) / std::max(h.men, 1.0);       // こもった軍が守る
    h.prog += h.men * (0.4 + 0.6 * h.sup) * (1 + 0.12 * skill(w, h)[1]) * std::max(speed(w, m, c), 0.35) / std::max(need, 1.0);
    bool hungry = false;
    if (cap) {                                                          // 兵糧攻め。蓄えが尽きると、都は数か月のうちに開く
        h.ring += std::min(h.men / (0.02 * w.eco_N[c] + 1500), 1.0);
        hungry = h.ring > stock(w, c);
        if (hungry) h.prog += 0.2;
    }
    if (!(h.prog >= 1)) return;
    w.wars_soon[m].push_back({c, h.s, o, war});
    double p = w.armies_fall_in * std::min(h.men / (0.10 * w.eco_N[c] + 1000), 1.0);      // 拠点が落ちると、守る軍のいないまわりの土地も従う
    for (int i = 0; i < 6; i++) {
        int64_t q = w.nb[c * 6 + i];
        if (q < 0 || q == w.cap[o] || holder(w, q) != o || !(w.eco_town[q] < TOWN)) continue;
        bool held = false;
        for (auto& f : foes) held |= f->c == q && f->mode != RETREAT;
        if (!held && w.armies_rng.random() < p * (1 - 0.15 * std::min((double)w.def_[q], 3.0))) w.wars_soon[m].push_back({q, h.s, o, war});
    }
    h.prog = h.ring = 0, h.aim = -1, h.mode = ADVANCE;
    for (auto& f : inside) {                                            // 落ちた都から逃げる
        lose(w, *f, 0.5 * f->men);
        f->mor = 0.2, f->mode = REST, f->rest = 3;
    }
    h.men *= 0.97;                                                      // 守備に残す
    if (cap && w.n[o] >= 5) {
        nations::event(w, w.y, "占領", {.a = h.s, .b = o, .cell = c, .hint = comma(h.men) + (hungry ? "人の軍が囲み、蓄えが尽きて開いた" : "人の軍が囲んだ")});
        w.wars_id.find(war)->bs += h.side == 1 ? 0.15 : -0.15;
    }
}

// 補給と、病気や逃亡による減り方
void feed(State& w, Host& h, int64_t m) {
    const int64_t c = h.c, s = h.s;
    bool mine = of_side(w, h.w, holder(w, c), h.side);
    double line = std::exp(-km(w, w.cap[s], c) * roads::cut(w, s, c) / w.wars_D[s]) * (w.port_[c] ? 1.25 : 1);
    if (mine) line = std::max(line, 0.65);
    if (h.cut > 0) line = 0;                                            // 国からの荷は届かない
    bool shut = false, hungry = false;                                  // 都にこもって、敵に囲まれているか。蓄えが尽きたか
    if (mine && w.cap[holder(w, c)] == c)
        for (auto& f : host_side(w, h.w, 3 - h.side))
            if (f->c == c && f->mode != RETREAT && f->mode != GATHER) shut = true, hungry |= f->ring > stock(w, c);
    float& food = w.season_food[c];
    double N = std::max(w.eco_N[c], 1.0);
    h.sup = hungry || h.mode == STUCK ? 0.1 : clip(line + 0.12 * N * (double)food / std::max(h.men, 1.0), 0.05, 1);
    food = (float)std::max((double)food - (1.15 - std::min(line, 1.0)) * 2 * h.men / 12 / N, 0.0);
    if (!mine) w.eco_dmg[c] = std::min(w.eco_dmg[c] + 0.02f, 0.8f);
    lose(w, h, h.men * (0.008 + 0.06 * (1 - h.sup) + 0.012 * (1 - speed(w, m, c)) * !mine));
    if (const int64_t o = land(w, c); h.cut > 0 && of_side(w, h.w, o, 3 - h.side))      // 敵の国に残った兵が、追い討ちをかける
        lose(w, h, h.men * clip(0.06 * w.wars_men[o] * w.armies_home[o] / std::max(h.men, 1.0), 0, 0.2));
    double spare = w.wars_men[s] - w.armies_field[s];
    if (!shut && h.cut <= 0 && h.men < h.full && h.sup > 0.55 && spare > 0.3 * w.wars_men[s]) {      // 国から兵を足す
        double add = std::min(0.06 * h.full, 0.2 * spare);
        h.men += add;
        w.armies_field[s] += add;
    }
    if (is_in(h.mode, {REST, WINTER, GUARD, GATHER})) {
        h.tired = std::max(h.tired - 0.22, 0.0), h.mor = std::min(h.mor + 0.15, 1.0);
        return;
    }
    h.tired = std::min(h.tired + 0.035 + 0.05 * (1 - h.sup), 1.0);
    h.mor = clip(h.mor + 0.05 * (1 - h.mor) - 0.08 * std::max(0.6 - h.sup, 0.0), 0, 1);
    if (h.tired > 0.75 && h.mode == ADVANCE) h.rest = 2;
}

// 会戦。p がしかけ、q が受ける。両軍の残りの兵を、6つの段階ごとに記録する
void battle(State& w, int64_t war, std::shared_ptr<Host> p, std::shared_ptr<Host> q, int64_t kind, int64_t sky, int64_t y, int64_t m) {
    Rng& g = w.armies_rng;
    const int64_t c = q->c, S = w.S, k = (int64_t)w.armies_battles.size();
    Hosts X[2] = {{p}, {q}};
    Skill sk[2];
    double men0[2], cav[2], Q[2], mor[2];
    std::vector<std::pair<int64_t, double>> ally[2];
    for (int i : {0, 1}) {
        const Host& h = *X[i][0];
        for (auto& o : host_side(w, war, h.side))                       // 近くの味方も加わる
            if (o.get() != &h && !is_in(o->mode, {RETREAT, REST, GATHER, STUCK}) && km(w, o->c, c) < NEAR_KM) X[i].push_back(o);
        sk[i] = skill(w, h);
        men0[i] = total(X[i], men_of);
        for (auto& o : X[i]) ally[i].insert(ally[i].end(), o->allies.begin(), o->allies.end());
        for (auto& o : X[i])
            if (o->s != h.s) ally[i].push_back({o->s, o->men});
        cav[i] = total(X[i], [&](const Host& o) { return o.men * horse(w, o.s); }) / std::max(men0[i], 1.0);
    }
    const double rough = w.def_[c], damp = w.wet[c];
    const int64_t land = damp > 0.3 ? 3 : rough > 1.5 ? 2 : rough > 0.5 ? 1 : w.river[c] ? 4 : 0;      // 0 平地、1 丘、2 山、3 湿地、4 川岸
    const bool plain = land == 0 || land == 4, home = of_side(w, war, holder(w, c), q->side);
    double N[2] = {men0[0], men0[1]};
    for (int i : {0, 1}) {
        Q[i] = total(X[i], [&](const Host& o) { return o.men * quality(w, o); }) / std::max(men0[i], 1.0) * std::exp(0.16 * sk[i][0] + 0.10 * sk[i][i == 0 ? 1 : 2]) * (1 + (plain ? 0.25 : -0.1) * (cav[i] - 0.1));
        double least = X[i][0]->mor;
        for (auto& o : X[i]) least = std::min(least, o->mor);
        mor[i] = 0.75 + 0.25 * least + 0.08 * (X[i][0]->king >= 0);
    }
    Q[1] *= 1 + 0.16 * std::min(rough, 3.0) + 0.08 * home + 0.12 * (land == 4);
    for (double& v : Q) v = v * std::exp(g.normal(0, 0.30));            // 陣形、合図、兵の勢いなど、数えていないもの
    int64_t dead[2] = {0, 0}, turn = -1, flip = -1, routed = -1;        // 率いる人の運命（fall）、寝返った国、包囲した側、崩れた側
    double hit[2] = {1, 1};                                             // 相手に与える損害の倍率
    if (kind == RAID) {
        Q[1] *= 0.30 + 0.05 * sk[1][0];
        mor[1] -= 0.25;
        if (g.random() < 0.22 * std::exp(0.4 * sk[0][3])) {             // 本陣に届いた
            dead[1] |= fall(w, *q, 0.75);
            mor[1] -= 0.55;
        }
    } else if (kind == AMBUSH) {
        Q[1] *= 0.42 + 0.05 * sk[1][0];
        hit[0] *= 2.2;
        mor[1] -= 0.2;
    }
    for (int i : {0, 1})                                                // 帰る道を断たれた軍は、追い討ちで崩れやすい
        if (X[i][0]->cut > 0) Q[i] *= 0.6, hit[1 - i] *= 2, mor[i] -= 0.2;
    Battle b;
    auto step = [&] {
        Two v;
        for (int i : {0, 1}) v[i] = (int64_t)std::nearbyint(100 * N[i] / std::max(men0[i], 1.0));
        b.steps.push_back(v);
    };
    b.steps.push_back({100, 100});
    for (int t = 0; t < 6; t++) {
        const double f[2] = {std::max(N[0], 1.0) * Q[0], std::max(N[1], 1.0) * Q[1]};
        for (int i : {0, 1}) {
            int e = 1 - i;
            double x = std::min(0.015 * std::pow(f[e] / f[i], 0.5) * hit[e] * std::exp(g.normal(0, 0.3)), 0.35);
            N[i] *= 1 - x;
            mor[i] -= 5.0 * x + 0.06 * clip(std::log(f[e] / f[i]), -0.5, 1.5) + g.normal(0.02, 0.09);
        }
        if (t == 2 && flip < 0 && (kind == FIELD || kind == RELIEF))    // 包囲: 平地で、騎兵に勝り、相手が強引に攻める
            for (int i : {0, 1}) {
                int e = 1 - i;
                double rash = sk[e][1] - sk[e][2];
                double pr = 0.30 * std::exp(0.8 * sk[i][0] + 0.3 * sk[i][3]) * std::max(rash, 0.0) * plain * clip((cav[i] - cav[e]) * 6, 0, 1.5);
                if (g.random() < std::min(pr, 0.5)) {
                    flip = i, kind = ROUND;
                    hit[i] *= 6;
                    mor[e] -= 0.3;
                    break;
                }
            }
        if ((t == 2 || t == 3) && turn < 0)                             // 寝返り
            for (int i : {0, 1})
                for (auto& [s, n] : ally[i]) {
                    int64_t L = X[i][0]->s;
                    double pr = 0.012 * (w.wars_fr[s * S + L] < -0.1f ? 3 : 1) * (f[1 - i] > 1.3 * f[i] ? 2 : 0.6) * (w.wars_lord[s] == L ? 1.6 : 1) * (w.wars_kin[s * S + L] > 0.3f ? 0.2 : 1) * std::exp(0.5 * sk[1 - i][3]) * (kind == AMBUSH && i == 1 ? 2 : 1);
                    if (turn >= 0 || s == L || !(g.random() < pr)) continue;
                    turn = s;
                    N[i] = std::max(N[i] - n, 1.0), N[1 - i] += n;
                    men0[i] = std::max(men0[i] - n, 1.0), men0[1 - i] += n;
                    mor[i] -= 0.35;
                    w.armies_after.push_back({ACT_turned, {(double)s, (double)L, (double)war, (double)k}});
                }
        step();
        if (mor[0] <= 0 || mor[1] <= 0) {
            routed = mor[1] < mor[0];
            break;
        }
    }
    bool calm = routed < 0 && std::abs(mor[0] - mor[1]) > 0.18;         // 崩れはしないが、先に退いた側の負け
    if (calm) routed = mor[1] < mor[0];
    if (routed >= 0) {                                                  // 追い討ち
        int64_t e = 1 - routed;
        double x = (calm ? 0.02 : 0.05 + 0.25 * std::max(cav[e] - 0.4 * cav[routed], 0.0) * (plain ? 1 : 0.4)) * std::exp(g.normal(0, 0.4));
        if (flip == e) x += g.uniform(0.2, 0.5);
        if (kind == AMBUSH && routed == 1) x += g.uniform(0.05, 0.45);
        N[routed] *= 1 - std::min(x, 0.85);
    }
    step();
    double loss[2];
    for (int i : {0, 1}) loss[i] = clip(1 - N[i] / std::max(men0[i], 1.0), 0, 0.95);
    for (int i : {0, 1})
        if (!dead[i]) dead[i] |= fall(w, *X[i][0], std::min((flip == 1 - i ? 0.5 : routed != i ? 0.02 : 0.05) + 0.5 * std::max(loss[i] - 0.1, 0.0), 0.6));
    Host* const L[2] = {p.get(), q.get()};
    auto who = [&](const Host& h) { return h.king < 0 || leads(w, h) ? h.gid : -2 - h.king; };      // 家臣の番号。君主が率いたら -2-行
    auto others = [&](int i) {
        double r = 0;
        for (auto& a : ally[i]) r += a.second;
        return (int64_t)(100 * r / std::max(men0[i], 1.0));
    };
    w.armies_mine.find(war)->b.push_back(k);
    b.t = y * 12 + m, b.cell = w.cell[c], b.kind = kind, b.sky = sky, b.land = land, b.a = w.uid[p->s], b.b = w.uid[q->s];
    b.na = (int64_t)men0[0], b.nb = (int64_t)men0[1], b.la = (int64_t)(men0[0] * loss[0]), b.lb = (int64_t)(men0[1] * loss[1]);
    b.ga = who(*p), b.gb = who(*q), b.ka = p->king, b.kb = q->king, b.win = routed < 0 ? -1 : 1 - routed, b.da = dead[0], b.db = dead[1];
    b.turn = turn >= 0 ? w.uid[turn] : -1, b.ca = (int64_t)(100 * cav[0]), b.cb = (int64_t)(100 * cav[1]), b.oa = others(0), b.ob = others(1), b.calm = calm;
    w.armies_battles.push_back(std::move(b));
    for (int i : {0, 1})
        for (auto& h : X[i]) {
            lose(w, *h, loss[i] * h->men);
            h->tired = std::min(h->tired + 0.25, 1.0);
            h->mor = clip(h->mor - 1.2 * loss[i] + (routed == 1 - i ? 0.15 : routed == i ? -0.25 : 0), 0.05, 1);
            if (routed == i)
                back(w, *h, calm ? 2 : 3);
            else {
                h->rest = std::max<int64_t>(h->rest, 1);
                if (routed >= 0 && (h->mode == TAKE || h->mode == SIEGE))      // 勝った軍が攻めている土地は、早く落ちる
                    h->prog += (calm ? 0.1 : 0.3) * (h->mode == SIEGE ? 0.5 : 1);
            }
        }
    result(w, war, k, L, loss, men0, routed, y);
}

// 隣り合った両軍が、会戦になるか
void contact(State& w, int64_t war, int64_t y, int64_t m) {
    const Hosts A = host_side(w, war, 1), B = host_side(w, war, 2);
    double near = 1e9;
    std::shared_ptr<Host> a, b;
    for (auto& i : A)
        for (auto& j : B) {
            if (i->mode == STUCK || j->mode == STUCK) continue;
            double d = km(w, i->c, j->c);
            if (d < near) near = d, a = i, b = j;
        }
    if (near > NEAR_KM || (a->mode == GATHER && b->mode == GATHER)) return;
    Rng& g = w.armies_rng;
    double x = std::log(std::max(force(w, *a), 1.0) / std::max(force(w, *b), 1.0));
    const Skill sa = skill(w, *a), sb = skill(w, *b);
    // 両軍とも、相手の力をまちがえて見積もる。奇襲の上手な将軍ほど、正しく見る
    const double ea = x + g.normal(0, 0.4 * std::exp(-0.25 * sa[3]));
    const double eb = -x + g.normal(0, 0.4 * std::exp(-0.25 * sb[3]));
    const int64_t sky = sky_of(w, a->c, m);
    auto weak = [](const Host& h) { return h.mode == RETREAT || h.mode == REST || h.cut > 0; };
    for (int i : {0, 1}) {                                              // 奇襲と待ち伏せ: 弱い側が、天気や地形を使ってしかける
        auto &p = i ? b : a, &q = i ? a : b;
        const Skill &sp = i ? sb : sa, &sq = i ? sa : sb;
        if (weak(*p) || p->men < 100) continue;
        bool home = of_side(w, war, holder(w, q->c), p->side);          // しかける側の土地
        bool split = (i ? A : B).size() > 1 || q->men < 0.75 * q->full || !q->allies.empty();
        double raid = 0.0032 * std::exp(0.9 * (sp[3] - 0.6 * sq[3] - 0.3 * sq[0])) * (sky == 2 || sky == 3 ? 2.5 : 1.0) * (split ? 1.6 : 1.0) * ((i ? eb : ea) < -0.35 ? 1.7 : 0.8) * (is_in(q->mode, {SIEGE, TAKE, REST}) ? 1.5 : 1);
        double trap = 0.014 * std::exp(0.8 * (sp[3] - 0.7 * sq[3])) * ((double)w.def_[q->c] > 0.8 ? 2.2 : 0.25) * (home ? 2.0 : 0.2) * (q->mode == ADVANCE ? 1.5 : 0.7) * (q->allies.empty() ? 1.0 : 1.4);
        double u = g.random();
        if (u < std::min(raid, 0.35)) return battle(w, war, p, q, RAID, sky, y, m);
        if (u < std::min(raid, 0.35) + std::min(trap, 0.4)) return battle(w, war, p, q, AMBUSH, sky, y, m);
    }
    if (sky == 4 && g.random() < 0.6) return;
    bool wa = ea + 0.25 * sa[1] + (b->mode == SIEGE ? 0.5 : 0) > -0.10 && !weak(*a);
    bool wb = eb + 0.25 * sb[1] + (a->mode == SIEGE ? 0.5 : 0) > -0.10 && !weak(*b);
    if (!wa && !wb) return;
    bool first = wa && (!wb || ea > eb);
    auto &p = first ? a : b, &q = first ? b : a;
    if (!(wa && wb)) {
        if (q->c == w.cap[q->s]) {                                      // 都の壁の中にこもる。戦わずに囲まれる
            q->mode = GUARD, q->path.clear();
            return;
        }
        bool stuck = q->rest > 0 || q->mode == SIEGE;
        if (q->cut <= 0 && g.random() > (stuck ? 0.35 : 0.12)) {                       // 弱いほうは戦いを避ける
            if (stuck || q->mode == RETREAT) return;
            if ((first ? eb : ea) < -0.8 || !of_side(w, war, holder(w, q->c), q->side))
                back(w, *q, 3);
            else                                                        // 自分の土地では、大きく劣るときだけ退く。それ以外は、その場で守りを固めてにらみ合う
                q->mode = GUARD, q->path.clear(), q->wary = std::max(q->wary, 0.5);
            return;
        }
    }
    battle(w, war, p, q, q->mode == SIEGE || p->c == w.cap[p->s] || q->c == w.cap[q->s] ? RELIEF : FIELD, sky, y, m);
}

// 国に残った兵のうち、国境に置く分を、隣の国の脅威に応じてマスに割りふる。都には3割を置く
void guard(State& w, int64_t y) {
    const int64_t S = w.S;
    std::vector<double> x(w.K), tot(S);
    auto add = [&](const int32_t* from, const int32_t* to) {
        for (int64_t e = 0; e < w.E; e++) {
            int64_t i = from[e], a = w.own[i], b = w.own[to[e]];
            if (!w.is_state(a) || a == b) continue;
            double v = 0.1;
            if (w.is_state(b)) {
                int64_t ab = a * S + b;
                float k = w.wars_war[ab] > 0 ? 4.0f : w.wars_ally[ab] || w.wars_lord[a] == b || w.wars_lord[b] == a ? 0.15f : 1 + w.wars_gr[ab] - w.wars_fr[ab];
                v = std::sqrt(std::max(w.wars_P[b], 0.05)) * k;
            }
            x[i] += v;
        }
    };
    add(w.EI, w.EJ);
    add(w.EJ, w.EI);
    for (int64_t c = 0; c < w.K; c++)
        if (w.is_state(w.own[c])) tot[w.own[c]] += x[c];
    auto& [cell, men] = w.armies_guards.data;
    size_t old = cell.size();
    for (int64_t c = 0; c < w.K; c++) {
        int64_t o = w.own[c];
        if (!w.is_state(o)) continue;
        double all = w.wars_men[o] * w.armies_home[o];
        double g = 0.7 * all * x[c] / std::max(tot[o], 1e-9);
        g = g + (w.cap[o] == c ? (tot[o] > 0 ? 0.3 : 1.0) * all : 0);
        if (g >= 20) cell.push_back((int32_t)w.cell[c]), men.push_back((uint16_t)std::min(g / 10, 65535.0));
    }
    w.armies_guards.rows.push_back({y, (int64_t)(cell.size() - old)});
}

// ---- 組の外から呼ばれるもの ----
// 戦争の始まり。大きな戦争なら、両方の国が軍を集める
void raise_(State& w, int64_t war) {
    War& r = *w.wars_id.find(war);
    auto [few, many] = std::minmax(w.n[r.A[0]], w.n[r.B[0]]);
    if (few < BIG[0] || many < BIG[1]) return;
    w.armies_at[war] = {}, w.armies_mine[war] = {};
    r.big = true;
    const Ints side[2] = {r.A, r.B};
    for (int k : {0, 1})
        for (size_t i = 0; i < side[k].size(); i++) muster(w, war, k + 1, side[k][i], i == 0);
}

// 戦争が終わった。k: 戦争の記録の番号
void drop(State& w, int64_t war, int64_t k) {
    auto* at = w.armies_at.find(war);
    if (!at) return;
    auto both = *at;
    w.armies_at.erase(war);
    for (auto& side : both)
        for (auto& h : side) disband(w, *h);
    Mine mine = *w.armies_mine.find(war);
    w.armies_mine.erase(war);
    for (int64_t i : mine.a) w.armies_hosts[i][0] = k;
    for (int64_t i : mine.b) w.armies_battles[i].war = k;
}

// 国 s が、戦争 war から抜けた
void leave(State& w, int64_t war, int64_t s) {
    auto* at = w.armies_at.find(war);
    if (!at) return;
    for (auto& side : *at) {
        Hosts gone;
        std::erase_if(side, [&](auto& h) { return h->s == s && (gone.push_back(h), true); });
        for (auto& h : gone) disband(w, *h);
        for (auto& h : side)
            std::erase_if(h->allies, [&](auto& a) { return a.first == s && (h->men = std::max(h->men - a.second, 1.0), true); });
    }
}

// 1か月
void month(State& w, int64_t y, int64_t m) {
    Ints wars;
    for (auto& x : w.armies_at.items) wars.push_back(x.first);
    for (int64_t war : wars) {
        if (!w.wars_id.has(war)) continue;
        w.wars_id.find(war)->bs *= 0.97;
        for (int side : {1, 2})
            for (auto& h : Hosts(host_side(w, war, side))) {
                check_people(w, *h);
                order(w, *h, *w.wars_id.find(war), m);
                if (h->mode == GONE) continue;
                const int64_t from = h->c, mode = h->mode;
                const Ints path = w.watch ? h->path : Ints();
                march(w, *h, m);
                if (w.watch) w.watch(*h, from, mode, path);
            }
        if (!host_side(w, war, 1).empty() && !host_side(w, war, 2).empty()) contact(w, war, y, m);
        for (int side : {1, 2})
            for (auto& h : Hosts(host_side(w, war, side))) {
                take(w, *h, m);
                feed(w, *h, m);
                if (h->men < 0.12 * h->full || h->men < 80) {           // 軍がなくなった
                    std::erase(host_side(w, war, side), h);
                    disband(w, *h);
                } else
                    note(w, *h);
            }
        for (int side : {1, 2}) {                                       // 軍を失った国は、都で集め直す
            const War& r = *w.wars_id.find(war);
            int64_t s = (side == 1 ? r.A : r.B)[0];
            if (host_side(w, war, side).empty() && w.alive[s] && w.armies_rng.random() < 0.15) muster(w, war, side, s, true);
        }
    }
    std::vector<Act> todo;
    todo.swap(w.armies_after);
    for (auto& act : todo) run_act(w, y, act);
}

// 捕虜の行く末。交換か身代金で帰り、2年たっても帰れなければ奴隷にされる
void captives(State& w) {
    Rng& g = w.armies_rng;
    const int64_t t = now(w);
    auto lives = [&](int64_t u, int64_t s) { return w.alive[s] && w.uid[s] == u; };
    auto size = [](double n) { return (int64_t)clip(n / 1000, 5, 120); };
    auto home = [&](Captive& p, double n, const char* hint = nullptr) {
        p.men -= n;
        w.wars_men[p.s0] += 0.9 * n;
        if (hint && n >= 1000) nations::event(w, w.y, "捕虜の帰国", {.a = p.s0, .b = p.s1, .cell = w.cap[p.s0], .val = (double)(int64_t)n, .size = size(n), .hint = std::format("{}、{}人が帰った", hint, comma(n))});
    };
    for (Captive& p : w.armies_taken) {
        const int64_t a = p.s0, b = p.s1;
        if (p.men < 1) continue;
        if (!lives(p.u0, a)) {                                          // 帰る国がなくなった
            p.men = 0;
            continue;
        }
        if (!lives(p.u1, b)) {                                          // 捕らえていた国がなくなった
            home(p, p.men);
            continue;
        }
        for (Captive& q : w.armies_taken)
            if (q.u0 == p.u1 && q.u1 == p.u0 && q.men >= 1 && p.men >= 1 && g.random() < 0.2) {
                const double n = std::min(p.men, q.men);
                home(p, n, "捕虜を交換し"), home(q, n);
            }
        if (p.men >= 1 && t - p.t >= 3 && g.random() < 0.12) {
            const double n = std::min(p.men, 0.5 * w.eco_gold[a] / RANSOM);
            if (n >= 0.3 * p.men) {
                w.eco_gold[a] -= n * RANSOM, w.eco_gold[b] += n * RANSOM;
                home(p, n, "身代金を払い");
            }
        }
        if (p.men >= 1 && t - p.t >= 24 && g.random() < 0.1) {
            const int64_t i = w.cap[a], j = w.cap[b];
            double n = p.men;
            if (n >= 1000) nations::event(w, w.y, "捕虜の奴隷化", {.a = a, .b = b, .cell = j, .val = (double)(int64_t)n, .size = size(n), .hint = std::format("交換も身代金もなく、{}人が奴隷にされた", comma(n))});
            n = std::min(n, 0.05 * w.eco_N[i]);
            w.eco_N[i] -= n, w.eco_N[j] += n;
            folk::blend(w, {j}, {i}, {n / std::max(w.eco_N[j], 1.0)});
            float& gr = w.wars_gr[a * w.S + b];
            gr = std::min(gr + 0.25f, 1.0f);
            p.men = 0;
        }
    }
    std::erase_if(w.armies_taken, [](const Captive& p) { return p.men < 1; });
}

// 兵の数は年ごとに決め直される。軍のほうが多くなっていたら、軍を小さくする
void start_year(State& w, int64_t y) {
    std::vector<double> f(w.S);
    const double* men = w.wars_men;
    auto each = [&](auto run) {
        for (auto& x : w.armies_at.items)
            for (auto& side : x.second)
                for (auto& h : side) run(*h);
    };
    each([&](Host& h) { f[h.s] += h.men - allied(h); });
    each([&](Host& h) {
        double k = 0.85 * men[h.s] / std::max(f[h.s], 1.0);
        if (!(k < 1)) return;
        h.men *= k;
        for (auto& a : h.allies) a.second *= k;
    });
    for (int64_t s = 0; s < w.S; s++) {
        w.armies_field[s] = std::min(f[s], 0.85 * men[s]);
        w.armies_home[s] = w.alive[s] && men[s] > 0 ? 1 - w.armies_field[s] / std::max(men[s], 1.0) : 0.66;
    }
    if (y % 10 == 0) guard(w, y);
}

void slain(State& w, int64_t s, int64_t u, int64_t row, int64_t k) {
    if (!w.alive[s] || w.uid[s] != u || w.rulers_row[s] != row) return;
    w.cause_at = k;
    rulers::end(w, s, w.y, 2);
    w.cause_at = -1;
}

// 会戦のさなかに寝返った国は、戦争から抜け、盟約や主従の関係も終わる
void turned(State& w, int64_t s, int64_t lead, int64_t war, int64_t k) {
    const War* r = w.wars_id.find(war);
    if (!w.alive[s] || !w.alive[lead] || !r || s == r->A[0] || s == r->B[0]) return;
    nations::event(w, w.y, "寝返り", {.a = s, .b = lead, .cell = w.cap[s], .size = w.n[lead], .hint = std::format("会戦#{}で、相手の側についた", k)});
    wars::leave(w, war, s);
    if (w.wars_lord[s] == lead) wars::unbind(w, s, w.y);
    wars::part_ways(w, s, lead, w.y);
    w.wars_fr[s * w.S + lead] = w.wars_fr[lead * w.S + s] = -0.6f;
    float& gr = w.wars_gr[lead * w.S + s];
    gr = std::min(gr + 0.4f, 1.0f);
}

void desert(State& w, int64_t t, int64_t l, int64_t k) {
    if (!w.alive[t] || !w.alive[l] || w.wars_lord[t] != l) return;
    wars::unbind(w, t, w.y);
    float& gr = w.wars_gr[l * w.S + t];
    gr = std::min(gr + 0.3f, 1.0f);
    if (std::max(w.n[t], w.n[l]) >= 12) nations::event(w, w.y, "離脱", {.a = t, .b = l, .cell = w.cap[t], .val = 1, .hint = std::format("宗主国が会戦#{}で大敗した", k)});
}

// 会戦の勝ち負けを分けたもの。効いた順に3つまで
std::string tell(const State& w, int64_t k) {
    static const char* LAND[] = {"平地", "丘", "山", "湿地", "川岸"};
    const Battle& b = w.armies_battles[k];
    if (b.win < 0) return "どちらも崩れず、日が暮れて両軍が退いた";
    const bool first = b.win == 0;
    const std::string land = LAND[b.land];
    const double r = (double)(first ? b.na : b.nb) / (double)std::max<int64_t>(first ? b.nb : b.na, 1);
    const int64_t dead = first ? b.db : b.da;                           // 負けた側の、率いた人の運命
    std::vector<std::string> t;
    if (b.kind == RAID && first)
        t.push_back(b.sky == 2 ? "雨にまぎれて本陣を襲った" : b.sky == 3 ? "霧にまぎれて本陣を襲った" : "本陣を不意に襲った");
    else if (b.kind == AMBUSH && first)
        t.push_back(land + "で、行軍中の長い列を待ち伏せた");
    else if (b.kind == RAID || b.kind == AMBUSH)
        t.push_back("不意の攻めを受けたが、立て直した");
    else if (b.kind == ROUND)
        t.push_back("攻めこんだ相手を、騎兵で後ろから囲んだ");
    if (b.turn >= 0) t.push_back("戦いのさなかに寝返りが出た");
    if (r > 1.25)
        t.push_back(std::format("兵が相手の{:.1f}倍いた", r));
    else if (r < 0.8)
        t.push_back(std::format("兵は相手の{:.1f}倍しかなかったが、将軍と兵の質でまさった", r));
    if (dead & 4)
        t.push_back("相手の君主を討ち取った");
    else if (dead & 3)
        t.push_back(dead & 1 ? "相手の将軍を討ち取った" : "相手の将軍を捕らえた");
    if (!first && is_in(b.land, {1, 2, 4})) t.push_back(land + "に陣を構えて守った");
    if (t.empty()) return "兵の数は近く、将軍の指図と兵の士気でまさった";
    std::string out = t[0];
    for (size_t i = 1; i < std::min<size_t>(t.size(), 3); i++) out += "、" + t[i];
    return out;
}
}  // namespace armies
