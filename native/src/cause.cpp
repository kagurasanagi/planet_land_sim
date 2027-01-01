// 国家の出来事が、なぜ起きたか。起きた年の、国の状態の値から短い文にする。planet/cause.py と同じ文
//
// 起きる率を大きく押し上げた条件を、効いた順に2つか3つ書く。なければ、偶然と書く。文は Python と1字も違わないようにする。
#include "crown.h"
#include "text.h"

namespace {
constexpr int RULE = 0, CHANCE = 1, DICE = 2;                              // 条件がそろえば必ず、条件と乱数、乱数
constexpr const char* LUCKY = "目立った条件はなく、偶然";
constexpr const char* LAW[] = {"長子が継ぐ", "先代が指名する", "選挙で選ぶ", "年長の一族が継ぐ", "実力で争う", "選挙で選ぶ"};
using std::format;
using std::string;
using Row = std::pair<double, string>;                                     // 率を何倍にしたか、文

string pick(std::vector<Row> v, double least = 1.15, size_t most = 2) {
    std::erase_if(v, [&](const Row& r) { return !(r.first >= least); });
    std::stable_sort(v.begin(), v.end(), [](const Row& a, const Row& b) { return a.first > b.first; });
    string s;
    for (size_t i = 0; i < v.size() && i < most; i++) s += (i ? "、" : "") + v[i].second;
    return s;
}
string after(const string& t) { return t.empty() ? t : "。" + t; }
string part(double x) { return x < 2 ? percent(x) : format("{:.0f}倍", x); }

Row legit(const State& w, int64_t s, double k = 2.2) {
    double v = w.cause_leg[s];
    return {std::exp(-k * (v - 0.5)), format("正統性が低い（{:.0f}）", v * 100)};
}
Row custom(const State& w, int64_t s, std::initializer_list<double> rate, double usual) {      // 継承のしきたり
    int64_t k = w.cause_succ[s];
    return {rate.begin()[k] / usual, string(LAW[k]) + "しきたりで、争いになりやすい"};
}

// 君主が力ずくで倒される率（rulers::year の dep）を上げたもの
string fall(const State& w, int64_t s) {
    return pick({legit(w, s), {1.6 * w.cause_fell[s], "先代も力ずくで替わっていた"}, {1.25 * !w.cause_son[s], "成人した跡継ぎがいない"},
                 {std::exp(0.25 * (w.cause_elite[s] - 1)) * 1.1, "貴族が増えすぎ、地位を争う"}, {1.5 * (w.cause_civ[s] > 0), "内乱の最中"}, custom(w, s, {0.006, 0.020, 0.032, 0.050, 0.040, 0.010}, 0.02)});
}

// 離反・独立の率を上げたもの。a: 新しい国、b: もとの国
string breakaway(const State& w, int64_t a, int64_t b, bool alien) {
    int64_t c = w.cap[a];
    double d = arc_km(w.pos + c * 3, w.pos + w.cause_cap[b] * 3) * w.rough[c] * roads::cut(w, b, c);
    double far = d / std::max(w.cause_reach[b], 1.0), u = w.cause_unrest[b];
    return pick({{far, format("都から遠い（険しさと街道をふまえて約{:.0f}km。目の届くのは約{:.0f}km）", round100(d), round100(w.cause_reach[b]))}, {1.5 * alien, "支配層とは別の民族の土地"},
                 {(0.35 + 1.3 * u) / 0.7, format("国が不穏（{:.0f}）", u * 100)}, legit(w, b, 2.0), {1.6 * (w.cause_civ[b] > 0), "内乱の最中"}, {1.4 * (w.faith_odd[c] > 0.3f), "国教と違う教えの土地"}}, 1.15, 3);
}

// 不穏のもと（economy::year の goal）
string trouble(const State& w, int64_t s) {
    return pick({{0.35 * std::max(w.cause_elite[s] - 1, 0.0), "貴族の増えすぎ"}, {0.5 * w.eco_fd[s], "兵への給料の遅れ"}, {0.15 * (w.cause_tau[s] / 0.25 - 1), "重税"},
                 {0.15 * (0.95 - w.cause_coin[s]), "貨幣の質の低下"}, {0.15 * w.cause_rift[s], "国教と民の信仰の食い違い"}}, 0.03);
}

string declared(const State& w, int64_t y, int64_t a, int64_t b, const string& h) {
    double ratio = std::max(w.wars_P[a], 0.05) / std::max(w.wars_P[b], 0.05);
    string t = pick({{std::exp(1.1 * clip(std::log(ratio), -2, 2)), format("国力が相手の{:.1f}倍", ratio)}, {std::exp(0.8 * (double)w.rulers_eff[a * 6 + 3]), "君主の野心が強い"}, {std::exp(w.wars_gr0), "過去に領土を奪われた恨み"},
                     {std::exp(-1.5 * std::min(w.wars_fr0, 0.0)), "もともと仲が悪い"}, {1.65 * (w.hand[b] >= y - 1 || w.cause_civ[b] > 0), "相手の代替わりや内乱の隙"},
                     {std::exp(0.4 * faith::clash(w, w.faith_sf[a], w.faith_sf[b])), "宗教の対立"}, {2.0 * (w.wars_stance[a] == 0), "拡張の方針"}}, 1.2, 3);
    return h.empty() ? t : h + after(t);
}

string famine(const State& w, int64_t a) {
    std::vector<double> n, x, hv, dmg;
    for (int64_t c = 0; c < w.K; c++) {
        if (w.own[c] != a) continue;
        double v = w.eco_N[c];
        n.push_back(v), x.push_back(v * w.eco_x[c]), hv.push_back(v * w.eco_harvest[c]), dmg.push_back(v * w.eco_dmg[c]);
    }
    double all = std::max(np_sum(n), 1.0), X = np_sum(x) / all, H = np_sum(hv) / all, D = np_sum(dmg) / all;
    string s = pick({{(1 - H) / 0.06, "凶作（収穫が平年の" + percent(H) + "）"}, {(X - 0.80) / 0.10, "人口が土地の養える数の" + percent(X) + "に達していた"}, {w.eco_cold / 0.04, "寒い夏"}, {D / 0.25, "戦乱で田畑が荒れていた"}}, 1.0, 3);
    return s.empty() ? "地方ごとの不作が重なった" : s;
}

string broke(const State& w, int64_t a) {
    double rev = std::max(w.eco_rev[a], 1.0), army = w.eco_army[a] / rev, out = w.eco_out[a] / rev;
    return "赤字が4年続いた" + after(pick({{army / 0.45, "軍事費が歳入の" + part(army)}, {1 + 0.35 * (double)w.rulers_eff[a * 6 + 5], "宮廷のぜいたく"}, {1.3 * (w.cause_civ[a] > 0), "内乱で税が集まらない"},
                                           {1.2 * w.cause_atwar[a], "戦争の最中"}, {out, "歳出が歳入の" + part(out)}}, 1.1, 3));
}

string fallen(const State& w, int64_t y, int64_t a, int64_t b) {
    if (b < 0) return w.n[a] == 1 ? "領土が都だけに縮み、都市国家に戻った" : "町が次々に離れ、領土がなくなった";
    if (w.form[b] == KHAN && w.born[b] == y) return "草原の民に、領土をすべて攻め取られた";
    double r = std::max(w.wars_P[b], 0.05) / std::max(w.wars_P[a], 0.05);
    return string(w.cause_atwar[a] ? "戦争に負け" : "まわりの国の勢力に押され") + "、領土をすべて失った" + (r > 1.2 ? format("。相手の国力は{:.1f}倍", r) : "");
}

string crumbled(const State& w, int64_t a) {
    double leg = w.cause_leg[a], u = w.cause_unrest[a];
    string t = pick({{w.par_collapse * std::max(0.32 - leg, 0.0) / 0.32 / 0.0004, format("正統性が失われた（{:.0f}）", leg * 100)}, {0.010 * std::max(u - 0.75, 0.0) / 0.0004, format("不穏が極まった（{:.0f}）", u * 100)},
                     {0.004 * (w.cause_civ[a] > 0) / 0.0004, "内乱が続いた"}}, 0.5, 3);
    if (t.empty()) return t;
    string why = trouble(w, a);
    return why.empty() ? t : t + "。背景は" + why;
}

string heirs(const State& w, int64_t a) {                                  // 継承戦争
    return pick({{1.6 * (w.rulers_age[a] < 16), "跡継ぎが幼い"}, {1.4 * !is_in(w.rulers_how[a], {1, 0}), "子以外が継いだ"}, legit(w, a, 1.5), custom(w, a, {0.04, 0.10, 0.12, 0.16, 0.30, 0.01}, 0.10)});
}
}  // namespace

// 年の初めの状態を覚える。出来事そのもので値が変わる前の、率を決めた値を使うため
void cause::snap(State& w) {
#define COPY(to, from, n) std::copy_n(w.from, n, w.cause_##to);
#define KEEP(k) COPY(k, k, w.S)
    KEEP(leg) KEEP(unrest) KEEP(civ) KEEP(n) KEEP(foreign) KEEP(atwar) KEEP(form) KEEP(reach) KEEP(cap) KEEP(gain)
#undef KEEP
#define KEEP(k) COPY(k, eco_##k, w.S)
    KEEP(elite) KEEP(coin) KEEP(tau) KEEP(gold) KEEP(rev) KEEP(out) KEEP(army)
#undef KEEP
#define KEEP(k) COPY(k, rulers_##k, w.S)
    KEEP(son) KEEP(fell) KEEP(succ) KEEP(age) KEEP(how)
#undef KEEP
    COPY(x, eco_x, w.K)
    COPY(rift, faith_rift, w.S)
#undef COPY
}

// 戻り値: 文と、偶然の度合い
Why cause::why(State& w, int kind, int64_t y, int64_t a, int64_t b, int64_t, double v, const string& h) {
    if (w.cause_tau[0] == 0) return {h, CHANCE};                           // まだ snap をしていない。税率は、空いている席でも0にならない
    auto say = [](const string& t, int luck = CHANCE) { return Why{t, t == LUCKY ? DICE : luck}; };
    auto pass = [&](const string& t, const char* lead = "") { return Why{lead + (t.empty() ? LUCKY : t), t.empty() ? DICE : CHANCE}; };      // 条件がなければ、偶然
#define ON(name) case Kind(name).no: return
    switch (kind) {
    // ---- 君主 ----
    ON("暗殺") pass(fall(w, a));
    ON("王朝交代") pass(fall(w, a), "臣下が位を奪った。");
    ON("革命") say(format("建国から{:.0f}年たち、古い国ほど国号ごと替わりやすい", v) + after(fall(w, a)));
    ON("戦死") say(w.cause_at >= 0 ? format("会戦#{}で討たれた", w.cause_at) : "戦争中で、君主が陣中にいた");
    ON("会戦") say(armies::tell(w, (int64_t)v));
    ON("引き分け") say(armies::tell(w, (int64_t)v));
    ON("断絶") say("君主に子がなく、継げる一族もいなかった");
    ON("即位") {h, RULE};
    ON("幼君") {h, RULE};
    ON("女王") {h, RULE};
    ON("継承法") say("文字と法の制度が広まった（法の制度 " + percent(w.law[a]) + "）");
    ON("継承戦争") pass(heirs(w, a));
    // ---- 国のかたち ----
    ON("建国") say(w.form[a] == KHAN ? "草原の民が、攻め取った土地に建てた" : "町どうしの争いで勝った側が、まわりをまとめた");
    ON("称帝") [&] {
        std::vector<float> area;
        for (int64_t c : nations::cells_of(w, a)) area.push_back(w.area[c]);
        return say(format("領土が約{:.0f}万km²に広がり、異民族が人口の{}になった。3000km以内に、肩を並べる皇帝はいなかった", (double)(np_sum(area) / 1e4f), percent(w.foreign[a])));
    }();
    ON("議会") say("貴族の力が王を上回り、法の制度が広まっていた");
    ON("共和制") say(h.empty() ? "港をもつ小さな国で、商人の力が強かった" : h);
    ON("遷都") say("人口の中心に近く、栄えている町を選んだ");
    ON("首都陥落") say("戦争で都のまわりの軍が敗れた", RULE);
    ON("離反") pass(h.empty() ? breakaway(w, a, b, false) : h);
    ON("独立") pass(!h.empty() ? h : v == -2 ? "鎮圧の戦争がつかないまま終わり、もとの国が認めた" : breakaway(w, a, b, true));
    ON("崩壊") pass(crumbled(w, a));
    ON("滅亡") say(fallen(w, y, a, b));
    ON("分割相続") say("遊牧の国の、一族で領土を分けるならわし");
    // ---- 戦争と外交 ----
    ON("宣戦") pass(declared(w, y, a, b, h));
    case Kind("正当化").no:
        w.wars_gr0 = w.wars_gr[a * w.S + b], w.wars_fr0 = w.wars_fr[a * w.S + b];
        return pass(declared(w, y, a, b, ""));
    ON("合同") say(h.empty() ? "君主の家が絶え、婚姻でつながる国の君主が継いだ" : h);
    ON("同盟") say(h.empty() ? "同じ国をおそれていた" : h);
    ON("連合") say(format("相手が急に領土を広げ（{:+.0f}%）、まわりの国の半分を超える力をもった", (w.wars_grow.empty() ? 0.0 : w.wars_grow[b]) * 100));
    // ---- 社会 ----
    ON("飢饉") say(famine(w, a));
    ON("冷害") say("大噴火などによる寒い夏（収穫が最大" + percent(v * 0.84) + "減）。平均160年に1度で、時期も強さも乱数", DICE);
    ON("疫病") say(string("交易の盛んな港町から広がった。") + (w.eco_plague && w.eco_plague->big ? "大流行になる病で、" : "") + "起きる時期と強さは乱数。人口が密で、免疫のない世代が多いほど広がる", DICE);
    ON("破綻") say(broke(w, a), RULE);
    ON("技術") say("もとになる技術と材料がそろい、人の多い土地で生まれた。場所は乱数");
    // ---- 民族と宗教 ----
    ON("民族分岐") say("広く散らばり、別々の国に長く分かれて住んだ");
    ON("宮廷語") say("支配層が少数で（国民の" + percent(w.foreign[a]) + "が別の民族）、土地の言葉に替わった");
    ON("開教") [&] {
        double u = a >= 0 ? w.unrest[a] : 0.3;
        return say("文字のある大きな町で" + (u > 0.5 ? format("、世が乱れていた（不穏 {:.0f}）", u * 100) : "") + "。時期と教えの中身は乱数");
    }();
    ON("分派") say("教えが広がりすぎ、発祥の地から遠い国で考えが分かれた");
    }
#undef ON
    return say(h);                                                         // ほかの出来事は、起こした側が渡した理由をそのまま書く
}
