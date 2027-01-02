// 作りものの世界で、国の歴史の全体が、決まりどおりに進むか
#include <map>
#include <regex>
#include <set>

#include <numeric>

#include "toy.h"
#include "crown.h"
#include "wars.h"

namespace {
constexpr int DIED_WITH_STATE = 5, GRANTED = 10;                             // 位を降りた理由「滅亡」、位についたわけ「封土」
enum { TO_KING = 6, TO_REBEL = 8, TO_LAND = 12, OUTS };                      // 家臣をやめた理由: 君主になる、離反に加わる、領地をもらう
int64_t count(const State& w, Kind k) { return std::count_if(w.events.rows.begin(), w.events.rows.end(), [&](auto& e) { return e.kind == k.no; }); }
const Realm& realm(const State& w, int64_t u) { return *w.states.find(u); }
double km(const State& w, int64_t a, int64_t b) { return arc_km(w.pos + a * 3, w.pos + b * 3); }
int64_t months(double t) { return std::llround(t * 12); }
}

static Test whole("history.whole", [](Check& c) {                          // 国・君主・戦争の記録に、食い違いがない
    const State& w = toy_history();
    int64_t some = 0, most = 0, done = 0;
    for (int64_t s = 0; s < w.S; s++) some += w.alive[s] && w.n[s] >= 5, most = std::max(most, w.n[s]);
    yes(c, "国が育つ", some > 5 && most > 12);
    for (auto& [u, r] : w.states.items) {
        const std::string who = "国 " + std::to_string(u);
        yes(c, who + " の一生", r.to < 0 || r.from <= r.to);
        yes(c, who + " の、もとの国", r.parent < 0 || (w.states.has(r.parent) && realm(w, r.parent).from <= r.from));
        yes(c, who + " の、行き先", r.into < 0 || w.states.has(r.into));
    }
    std::map<int64_t, int64_t> last;                                        // 1つの国に、同時に2人の君主はいない
    for (auto& r : w.rulers_reign) {
        done += r.to >= 0;
        yes(c, "在位の始まりと終わり", r.to < 0 || r.to >= r.from);
        yes(c, "君主は、国ができてから", realm(w, r.uid).from <= r.from);
        if (last.count(r.uid)) yes(c, "君主の順", r.from >= last[r.uid]);
        last[r.uid] = r.to < 0 ? 1 << 30 : r.to;
    }
    yes(c, "代わった君主の数", done > 500);
    for (auto& x : w.wars_wlog.rows) yes(c, "戦争の記録", x.from <= x.to && w.states.has(x.ua) && w.states.has(x.ud) && x.ua != x.ud);
    std::set<int64_t> mon;
    for (int64_t i = 0; i < w.events.size(); i++) {
        mon.insert(w.evm.rows[i]);
        if (i) yes(c, "出来事の順", w.events.rows[i - 1].y * 12 + w.evm.rows[i - 1] <= w.events.rows[i].y * 12 + w.evm.rows[i]);
    }
    yes(c, "どの月にも出来事がある", mon.size() == 12 && w.evm.size() == w.events.size());
});

static Test check("history.sound", [](Check& c) {                          // 途中の状態がこわれていない
    auto w = toy_world(1, 0);
    for (int y = 0; y <= 800; y++) {
        nations::step(*w, y);
        if (y % 50 == 0) sound(c, std::to_string(y) + "年", *w);
    }
});

static Test reasons("history.reasons", [](Check& c) {                      // どの出来事にも、起きた理由と乱数の関わり方が付いている
    const State& w = toy_history();
    const std::string lucky = "目立った条件はなく、偶然";
    std::set<std::string> kinds;
    yes(c, "理由の数", w.whys.size() == w.events.size());
    for (int64_t i = 0; i < w.whys.size(); i++) {
        auto& [text, luck] = w.whys.rows[i];
        const std::string kind(KINDS[w.events.rows[i].kind]);
        yes(c, kind + "「" + text + "」", !text.empty() && text.find("nan") == text.npos && luck >= 0 && luck <= 2);
        if (text.ends_with(lucky)) yes(c, kind + " は乱数による", luck == 2);
        kinds.insert(text);
    }
    yes(c, "理由の種類", kinds.size() > 200);
});

static Test lengths("history.lengths", [](Check& c) {                      // 在位と戦争の長さ
    const State& w = toy_history();
    double reign = 0, n = 0, war = 0;
    for (auto& r : w.rulers_reign)
        if (r.to >= 0 && r.out != DIED_WITH_STATE) reign += r.to - r.from, n++;
    for (auto& x : w.wars_wlog.rows) war += x.to - x.from;
    c.number("在位の平均", reign / n, 14.5, 5.5), c.number("戦争の長さの平均", war / w.wars_wlog.size(), 4.25, 2.75);
});

static Test rename_("history.rename", [](Check& c) {                       // 国号が替わるとき、前の国は滅び、新しい国が同じ年に続く
    const State& w = toy_history();
    for (auto& e : w.events.rows)
        if (e.kind == Kind("革命").no) {
            const Realm &a = realm(w, e.a), &b = realm(w, e.b);
            yes(c, "国号の交代", a.from == e.y && b.to == e.y && a.parent == e.b && b.into == e.a);
        }
    yes(c, "国号の交代がある", count(w, "革命") > 0);
});

static Test rates("history.rates", [](Check& c) {                          // 月ごとの率を12回くり返すと、1年の率になる
    for (double p : {0.0, 0.05, 0.4, 0.95, 1.0}) c.number("1年の率", 1 - std::pow(1 - wars::part(p, 12), 12), p, 1e-9);
    yes(c, "月の長さの書き方", wars::span(0.5) == "6か月" && wars::span(1) == "1年" && wars::span(3 + 2 / 12.0) == "3年2か月");
});

static Test seasons("history.seasons", [](Check& c) {                      // 冬は行軍しにくく、北と南で季節が逆になる。蓄えは、収穫のあとに増える
    auto p = toy_world(3, 50);
    State& w = *p;
    double sum[2][2] = {}, good = 0, south = 0, north = 0;
    for (int64_t i = 0; i < w.K; i++) {
        const double z = w.pos[i * 3 + 2];
        float ease = 0;
        for (int m = 0; m < 12; m++) ease += w.season_ease[m * w.K + i];
        c.number("行軍のしやすさの、1年の平均", ease / 12, 1, 1e-5);
        if (std::fabs(z) <= 0.6) continue;
        for (int m : {0, 1}) sum[z > 0][m] += w.season_speed[m * 6 * w.K + i];
        const int reap = w.season_reap[i];
        z > 0 ? (north++, good += std::abs(reap - 8) <= 2) : (south++, good += is_in(reap, {0, 1, 2, 3, 4, 11}));
    }
    yes(c, "北は1月、南は7月に遅い", sum[1][0] < 0.7 * sum[1][1] && sum[0][1] < 0.7 * sum[0][0]);
    yes(c, "収穫の月", good > 0.9 * (north + south));
    std::fill_n(w.eco_ratio, w.K, 1.0);
    std::vector<int> up(w.K);
    for (int q = 0; q < 8; q++) {
        std::vector<float> old(w.season_food, w.season_food + w.K);
        season::quarter(w, q * 3 % 12);
        for (int64_t i = 0; i < w.K && q >= 4; i++) up[i] += w.season_food[i] > old[i];
    }
    yes(c, "蓄えの増える季節は、1年に2度まで", *std::max_element(up.begin(), up.end()) <= 2);
});

static Test courtiers("history.courtiers", [](Check& c) {                  // 家臣の席は1人ずつで、途切れない。君主になった家臣は、君主の記録とつながる
    const State& w = toy_history();
    std::set<int64_t> live;
    double big = 0, led = 0, was = 0;
    for (int64_t s = 0; s < w.S; s++) {
        if (w.alive[s] && w.n[s] >= 8) big++, led += w.court_id[s * 9] >= 0;
        for (int q = 0; q < 9; q++)
            if (int64_t i = w.court_id[s * 9 + q]; i >= 0) yes(c, "家臣の席", w.alive[s] && live.insert(i).second);
    }
    yes(c, "大きな国には、先頭の席に家臣がいる", led > 0.8 * big);
    for (int64_t i = 0; i < (int64_t)w.court_people.size(); i++) {
        auto& p = w.court_people[i];
        yes(c, "家臣の記録", (p.to < 0) == live.count(i) && (p.to < 0 || p.from <= p.to) && p.out >= 0 && p.out < OUTS && realm(w, p.uid).from * 12 <= p.from && p.same < i);
    }
    for (auto& r : w.rulers_reign)
        if (r.who >= 0) {
            auto& p = w.court_people[r.who];
            was++;
            yes(c, "君主になった家臣", is_in(p.out, {TO_KING, TO_REBEL, TO_LAND}) && p.to <= r.from * 12 + r.month + 1);      // 小さな国は、3マスになってから君主の記録を残す
        }
    yes(c, "君主になった家臣の数", was > 50);
});

static Test battles("history.battles", [](Check& c) {                      // 軍は1か月ずつ進み、会戦の損害は兵の数を超えない。弱い側が勝つこともある
    const State& w = toy_history();
    double less = 0, big = 0;
    std::set<int64_t> kinds;
    yes(c, "会戦の数", w.armies_battles.size() > 200 && !w.armies_at.size());
    for (auto& x : w.wars_wlog.rows)
        if (x.big) big++, yes(c, "大きな戦争の国", std::max(x.na, x.nd) >= 15);
    yes(c, "大きな戦争の数", big > 50);
    std::map<int64_t, std::pair<int64_t, int64_t>> at;
    for (auto& t : w.armies_track.rows) {
        yes(c, "軍の記録", w.armies_hosts.at(t.id)[3] <= t.t && w.back[t.cell] >= 0 && t.men >= 0);
        if (auto i = at.find(t.id); i != at.end()) {                          // 1か月に進める道のりと、1度の船旅
            const int64_t d = t.t - i->second.first;
            yes(c, "1か月に進む道のり", d >= 0 && km(w, w.back[i->second.second], w.back[t.cell]) < 750 * std::max<int64_t>(d, 1) + 850);
        }
        at[t.id] = {t.t, t.cell};
    }
    for (auto& h : w.armies_hosts) yes(c, "軍の一覧", h[4] >= h[3] && h[0] >= -1 && h[0] < w.wars_wlog.size());
    for (auto& b : w.armies_battles) {
        yes(c, "会戦の記録", b.la >= 0 && b.la <= b.na && b.lb >= 0 && b.lb <= b.nb && is_in(b.win, {-1, 0, 1}) && b.steps.size() >= 2 && b.steps.size() <= 8);
        auto& x = w.wars_wlog.rows[b.war];
        yes(c, "会戦は、戦争のあいだに起きる", x.from * 12 - 1 <= b.t && b.t <= x.to * 12 + 1);
        less += (b.win == 0 && b.na < b.nb) || (b.win == 1 && b.nb < b.na), kinds.insert(b.kind);
    }
    c.number("少ない側の勝ち", less / w.armies_battles.size(), 0.3, 0.2), yes(c, "会戦の種類", kinds.size() >= 4);
    auto& [cell, men] = w.armies_guards.data;
    const auto& end = w.armies_guards.rows.back();
    double mine = 0;
    for (int64_t i = (int64_t)cell.size() - end[1]; i < (int64_t)cell.size(); i++)
        if (int64_t s = w.own[w.back[cell[i]]]; w.is_state(s)) mine += w.alive[s];
    yes(c, "年の初めの守備", end[0] % 10 == 0 && end[1] > 20 && mine > 0.9 * end[1]);
});

static Test forms("history.forms", [](Check& c) {                          // 公国・侯国・封土・同君連合・連邦
    const State& w = toy_history();
    yes(c, "政体の出来事", count(w, "封土") > 5 && count(w, "合同") > 5 && count(w, "連合王国") + count(w, "連邦") > 3 && count(w, "政体") > 20);
    double small[2] = {}, great[2] = {}, king = 0;
    for (int64_t s = 0; s < w.S; s++) {
        if (!w.alive[s]) continue;
        if (is_in(w.form[s], {DUCHY, MARCH})) small[0]++, small[1] += w.n[s];
        if (is_in(w.form[s], {KING, EMPIRE, UNITED})) great[0]++, great[1] += w.n[s];
    }
    yes(c, "公国と侯国は小さい", small[0] > 5 && small[1] / small[0] < great[1] / great[0]);
    for (auto& [u, y, f] : w.forms_log.rows) {
        king += f == KING && realm(w, u).from == y && realm(w, u).top < TITLES[1];
        if (f == USA) yes(c, "合衆国は、後の時代だけ", y >= w.start - 1200);
    }
    yes(c, "小さな国が、はじめから王国を名のることは少ない", king < 0.2 * w.states.size());
    int64_t fief = 0, ten = 0;
    for (auto& p : w.wars_pacts.rows) {
        yes(c, "盟約の種類と期間", p.kind >= 0 && p.kind < 5 && p.from <= p.to);
        fief += p.kind == 4;
    }
    for (auto& r : w.rulers_reign)
        if (r.how == GRANTED) ten++, yes(c, "封土の初代には、主君の国がある", realm(w, r.uid).parent >= 0);
    yes(c, "封土の数", fief >= count(w, "封土") && ten > 5);
});

static Test units("history.units", [](Check& c) {                          // 連合王国と連邦の州は、その国のマスにあり、記録は国と時期がつながる
    State w(toy_history().save());
    unions::tidy(w, w.y);
    yes(c, "州の数", w.unions_units.size() > 10);
    std::map<int64_t, std::set<int64_t>> has;
    for (int64_t i = 0; i < w.K; i++)
        if (int64_t u = w.unions_unit[i]; u >= 0) {
            yes(c, "州のマス", w.unions_units[u].uid == w.uid[w.own[i]] && w.unions_units[u].to < 0);
            has[w.own[i]].insert(u);
        }
    for (auto& r : w.unions_units) yes(c, "州の記録", realm(w, r.uid).from <= r.from && (r.to < 0 || r.from <= r.to) && (r.law | r.parl | r.army) <= 1);
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s] && (league(w.form[s]) || w.form[s] == UNITED)) yes(c, "州の集まった国", has[s].size() >= 2 && w.unions_force[s] > 0.3 && w.unions_force[s] <= 1);
});

static Test popes("history.popes", [](Check& c) {                          // 教皇領の長は選ばれ、子は継がない。教皇の座は、その教えの土地にある
    const State& w = toy_history();
    yes(c, "教皇がいる", !w.church_log.empty() && count(w, "教皇") > 0);
    for (auto& r : w.church_log) yes(c, "教皇の記録", r[0] < w.faith_count && (r[2] < 0 || r[1] <= r[2]));
    std::set<int64_t> land;
    for (auto& [u, y, f] : w.forms_log.rows)
        if (f == PAPAL) land.insert(u);
    for (auto& r : w.rulers_reign)
        if (r.form == PAPAL) yes(c, "教皇領の長の決まり方", is_in(r.how, {0, 4, 5}));      // 建国、選出、簒奪
    for (int64_t k = 0; k < CREEDS; k++)
        if (w.church_land[k] >= 0) yes(c, "教皇領", land.count(w.church_land[k]) && w.faith_f[w.church_seat[k]] >= 0);
});

static Test faiths("history.faiths", [](Check& c) {                        // 宗教の記録をたどると、最後の分布になる
    const State& w = toy_history();
    std::vector<int> f(w.K);
    double some = 0;
    auto& [cell, now] = w.faith_log.data;
    size_t i = 0;
    for (auto& r : w.faith_log.rows) {
        yes(c, "記録は5年ごと", r[0] % 5 == 0);
        for (int64_t k = 0; k < r[1]; k++, i++) f[w.back[cell[i]]] = now[i];
    }
    for (int64_t k = 0; k < w.K; k++) c.number("マスの宗教", f[k], w.faith_f[k], 0), some += w.faith_f[k] > 0;
    yes(c, "宗教が広がる", w.faith_count > 2 && some > 0.1 * w.K);
    for (int64_t k = 1; k < w.faith_count; k++)
        if (int64_t up = w.faith_up[k]; up > 0) yes(c, "分派は、もとの教えより後", up < k && w.faith_born[up] <= w.faith_born[k]);
    std::map<int64_t, int64_t> has;
    for (auto& [u, y, v] : w.faith_slog) has[u] = v, yes(c, "国教の記録", realm(w, u).from <= y && v >= 0 && v < w.faith_count);
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s]) c.number("国教", has.count(w.uid[s]) ? has[w.uid[s]] : 0, w.faith_sf[s], 0);
    yes(c, "宗教の近さと対立", faith::near(w, 1, 1) == 1 && faith::near(w, 0, 0) == 0 && faith::clash(w, 1, 1) == 0 && faith::clash(w, 0, 1) == 0);
});

static Test causes("history.causes", [](Check& c) {                        // 国境・征服・資源・朝貢の戦争は、口実を整えるか、前の口実を使うか、大義のないまま始める
    const State& w = toy_history();
    const std::regex made_re("^(?:(\\d+)年)?(?:(\\d+)か月)?かけて口実を整えた"), old_re("^前に整えた口実を使った"), none_re("^大義のないまま攻めこんだ");
    std::map<Two, double> made;
    std::set<int> seen;
    for (int64_t i = 0; i < w.events.size(); i++) {
        const Event& e = w.events.rows[i];
        const double t = e.y + w.evm.rows[i] / 12.0;
        if (e.kind == Kind("正当化").no) yes(c, "口実の要る目的", is_in((int64_t)e.val, {wars::BORDER, wars::CONQUEST, wars::RESOURCE, wars::TRIBUTE})), made[{e.a, e.b}] = t;
        if (e.kind != Kind("宣戦").no || !is_in((int64_t)e.val, {wars::BORDER, wars::CONQUEST, wars::RESOURCE, wars::TRIBUTE})) continue;
        const std::string& why = w.whys.rows[i].text;
        std::smatch m;
        if (std::regex_search(why, m, made_re)) {
            const double took = (m[1].matched ? std::stoi(m[1]) : 0) + (m[2].matched ? std::stoi(m[2]) : 0) / 12.0;
            seen.insert(1), yes(c, "口実づくりの年数: " + why, took >= 1 && took <= 10);
            if (made.count({e.a, e.b})) c.number("口実を作り始めてからの年数", t - made[{e.a, e.b}], took, 1e-6);      // 小さい国どうしのものは、年表に残さない
        } else if (std::regex_search(why, old_re)) seen.insert(2);
        else yes(c, "戦争の始め方: " + why, std::regex_search(why, none_re)), seen.insert(3);
    }
    yes(c, "3通りの始め方がある", seen.size() == 3 && made.size() > 100);
});

static Test claims("history.claims", [](Check& c) {                        // 整えた口実は、期限まではすぐ宣戦に使え、過ぎると作り直しになる
    auto p = toy_world(3, 400);
    const Store kept = p->save();
    Ints who;
    for (int64_t s = 0; s < p->S; s++)
        if (p->alive[s] && p->n[s] >= 3 && p->wars_lord[s] < 0) who.push_back(s);
    int tried = 0;
    for (size_t i = 0; i < who.size() && tried < 8; i++)
        for (int64_t d : wars::neighbors(*p, who[i])) {
            const int64_t a = who[i];
            if (p->n[d] < 3 || p->wars_lord[d] >= 0 || p->wars_plot.has(a)) continue;
            bool war[2], plot[2];
            for (int late : {0, 1}) {
                State w(kept);
                w.wars_claim[{w.uid[a], w.uid[d]}] = w.now() - late / 12.0;
                const size_t n = w.wars_id.size();
                wars::aim(w, a, d, w.y, 1.0);                               // 力の差が小さいので、大義のないまま攻めることはない
                war[late] = w.wars_id.size() > n, plot[late] = w.wars_plot.has(a);
            }
            if (!plot[1]) continue;                                         // 口実の要らない目的を選んだか、攻められない相手
            tried++, yes(c, "期限のうちは、すぐ宣戦する", war[0] && !plot[0]), yes(c, "期限が過ぎたら、作り直す", !war[1]);
            break;
        }
    yes(c, "試した組の数", tried >= 3);
});

static Test high("history.mountains", [](Check& c) {                       // 山には、小さな国が残る
    auto w = toy_world(2, 1201, {.mountains = true});
    double n[2] = {}, sum[2] = {};
    for (int64_t i = 0; i < w->K; i++)
        if (int64_t o = w->own[i]; o >= 0) {
            const int up = w->pos[i * 3 + 2] > 0;
            n[up]++, sum[up] += o < w->S ? w->n[o] : 1;
        }
    yes(c, "平地の国は、山の国の1.3倍より広い", sum[0] / n[0] > 1.3 * sum[1] / n[1]);
});

static Test same("history.same", [](Check& c) {                            // 種が同じなら、同じ歴史になる
    c.states("2度めの計算", toy_world(3, 300)->save(), toy_world(3, 300)->save(), true);
});

static Test emperor("history.emperor", [](Check& c) {                      // 近くに見劣りしない皇帝がいる間は、王は帝を名のれない
    for (bool rival : {true, false}) {
        auto p = toy_world(2, 60);
        State& w = *p;
        Ints a;
        for (int64_t s = 0; s < w.S; s++)
            if (w.alive[s] && w.n[s] >= 3) a.push_back(s), w.form[s] = KING;
        const int64_t s = a[0];
        int64_t e = a[1];
        for (int64_t t : a)
            if (t != s && km(w, w.cap[s], w.cap[t]) < km(w, w.cap[s], w.cap[e])) e = t;
        if (rival) w.form[e] = EMPIRE;
        bool got = false;
        for (int y = 60; y < 260; y++) {
            std::fill_n(w.alive, w.S, false);
            w.alive[s] = w.alive[e] = true;
            w.n[s] = w.n[e] = 120, w.leg[s] = .9, w.foreign[s] = .5, w.foreign[e] = 0;
            for (auto& m : w.agenda) m.clear();
            nations::govern(w, y);
            for (auto& m : w.agenda)
                for (const Plan_& q : std::vector<Plan_>(m))
                    if (q.s == s) run_act(w, y, {q.act, q.args});
            got |= w.form[s] == EMPIRE;
        }
        yes(c, rival ? "皇帝がいれば名のれない" : "いなければ名のれる", got != rival);
    }
});

static Test harvest("history.harvest", [](Check& c) {                      // 寒さが極端でも、収穫・歳入・国庫は負にならない
    auto w = toy_world(3, 80);
    w->eco_cold = 5;
    nations::step(*w, 80);
    yes(c, "収穫", *std::min_element(w->eco_harvest, w->eco_harvest + w->K) == 0);
    for (int64_t s = 0; s < w->S; s++)
        if (w->alive[s]) yes(c, "歳入と国庫", w->eco_rev[s] >= 0 && w->eco_gold[s] >= 0);
});

// ---- 街道 ----
static Test roads_("history.roads", [](Check& c) {                         // 街道は国の中で造られ、道のりは短くなるだけ。手入れをする国がなければ、荒れて消える
    auto p = toy_world(3, 501);
    State& w = *p;
    int64_t good = 0, mine = 0;
    double ease = 1;
    for (int64_t e = 0; e < w.E; e++) {
        const int64_t i = w.EI[e], j = w.EJ[e];
        good += w.roads_level[e] == 2;
        if (w.roads_level[e] == 2 && w.roads_keep[e] && w.own[i] == w.own[j] && w.is_state(w.own[i])) mine++, ease = std::min({ease, w.roads_ease[i], w.roads_ease[j]});
    }
    yes(c, "街道がある", good > 20 && mine > 10 && ease < 0.9), sound(c, "街道", w);
    for (auto& e : w.events.rows)
        if (e.kind == Kind("街道").no) yes(c, "年表に載る街道", e.val >= 600 && e.a >= 0);
    std::vector<int> level(w.E);                                            // 記録をたどると、最後の道になる
    for (size_t i = 0; auto& r : w.roads_log.rows)
        for (int64_t k = 0; k < r[1]; k++, i++) level[std::get<0>(w.roads_log.data)[i]] = std::get<1>(w.roads_log.data)[i];
    for (int64_t e = 0; e < w.E; e++) c.number("道の段階の記録", level[e], w.roads_level[e], 0);
    std::vector<double> q(w.roads_q, w.roads_q + w.E);
    std::fill_n(w.own, w.K, -1), std::fill_n(w.roads_keep, w.E, false);
    for (int y = 0; y < 160; y++) {
        roads::year(w, 1001 + 5 * y);                                       // 5で割れない年だけを使い、造り直させない
        for (int64_t e = 0; y == 79 && e < w.E; e++)
            if (q[e] > 0.9) yes(c, "80年で荒れる", w.roads_q[e] < q[e] && w.roads_level[e] <= 1);
    }
    yes(c, "160年で消える", std::all_of(w.roads_q, w.roads_q + w.E, [](double v) { return v == 0; }) && std::all_of(w.roads_hub, w.roads_hub + w.K, [](double v) { return v == 0; }));
});

static Test plain("history.noroads", [](Check& c) {                        // 効き目を0にすると、道のりは道のないときと同じ
    auto w = nations::begin(toy_input(3));
    w->roads_gain = 0;
    for (int y = 0; y <= 200; y++) nations::step(*w, y);
    for (int64_t i = 0; i < w->K; i++) c.number("道のりの倍率", w->roads_ease[i], 1, 1e-8);
    for (int64_t i : w->cs) c.number("都までの道のり", w->way[i], w->dist[i], 1e-5 * w->dist[i] + 1e-8);
});

// ---- 地震 ----
namespace quake { void strike(State& w, int64_t y, int64_t c, double M, double harsh, double wave, int mon); }
static Test shake("history.quake", [](Check& c) {                          // 大きな地震は人を死なせ、国庫を減らす。境目のない世界では起きない
    auto p = toy_world(3, 200);
    State& w = *p;
    yes(c, "境目がなければ起きない", w.quake_sum[w.K - 1] == 0 && count(w, "地震") == 0);
    int64_t s = -1;
    for (int64_t t = 0; t < w.S; t++)
        if (w.alive[t] && (s < 0 || w.pop_[t] > w.pop_[s])) s = t;
    const int64_t at = w.cap[s];
    std::fill_n(w.quake_kind, w.K, (int8_t)2);
    w.eco_gold[s] = 10;
    const double calm = w.unrest[s], here = w.eco_N[at];
    auto people = [&] { return std::accumulate(w.eco_N, w.eco_N + w.K, 0.0); };
    const double a = people();
    quake::strike(w, 200, at, 7.0, 1, 1, 3);
    const double b = people();
    yes(c, "M7", a - b > 0 && a - b < 0.05 * here && w.eco_N[at] < here);
    quake::strike(w, 200, at, 8.5, 2, 1, 3);
    yes(c, "M8.5", b - people() > 3 * (a - b) && *std::min_element(w.eco_N, w.eco_N + w.K) > 0);
    yes(c, "国庫と不満", w.eco_gold[s] < 10 && w.unrest[s] > calm);
    yes(c, "年表", count(w, "地震") > 0 && w.whys.rows.back().text.find("マグニチュード8.5") != std::string::npos);
});
