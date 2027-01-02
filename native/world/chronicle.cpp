#include "chronicle.h"

#include <algorithm>
#include <format>
#include <set>

#include "forms.h"
#include "nouns.h"
#include "npz.h"
#include "num.h"
#include "parts.h"
#include "samurai.h"
#include "setting.h"
#include "tables.h"

using names::Past;
using tongues::Tongue;

const char* const SUFFIX[12] = {"首長国", "王国", "帝国", "共和国", "教国", "汗国", "公国", "侯国", "教皇領", "連邦", "合衆国", "連合王国"};

namespace {
const char* const TITLE[] = {"首長", "国王", "皇帝", "元首", "教主", "汗", "公", "侯", "教皇", "代表", "大統領", "国王"};
const char* const QUEEN[] = {"", "女王", "女帝", "", "", "", "女公", "女侯", "", "", "", "女王"};      // 空なら、男と同じ
const Texts POPE = {"法王", "大導師", "大祭司", "聖座", "大司教", "座主", "大教長", "聖父"};      // 一般名詞から名を付けるときの、教皇の呼び名

// 出来事の文と、年表での大きさ。{A}{B}=国、{C}=そえる語、{N}=数
struct Saying {
    std::string_view kind, text;
    double weight = 1;
};
constexpr Saying SAY[] = {
    {"建国", "{A}が建国される。都は{C}", 1.5}, {"滅亡", "{A}が滅びる（{N}年続いた）", 1.5}, {"滅ぼす", "{B}が{A}を滅ぼす（{N}年続いた）", 2}, {"即位", "{A}で{C}が即位", 0.8},
    {"幼君", "{A}で幼い{C}が即位", 0.8}, {"女王", "{A}で{C}が女王になる"}, {"王朝交代", "{A}で{C}が位を奪う", 1.2}, {"共和制", "{A}が共和国になる"}, {"断絶", "{A}の王家が絶える"},
    {"暗殺", "{A}の{C}が暗殺される", 0.7}, {"戦死", "{A}の{C}が戦死"}, {"継承法", "{A}の継承が{C}に変わる"}, {"継承戦争", "{A}で継承戦争"}, {"称帝", "{A}の{C}が皇帝を名のる", 2.5},
    {"政体", "{A}が{C}になる"}, {"遷都", "{A}が{C}に都を移す"}, {"離反", "{A}が{B}から離反"}, {"独立", "{A}が{B}から独立"}, {"独立戦", "{A}が{B}との戦いに勝ち、独立を守る"},
    {"崩壊", "{A}が{N}つに割れる", 2}, {"分割相続", "{A}が{N}人に分けて継がれる"}, {"宣戦", "{A}が{B}に宣戦（{C}）", 0.5}, {"参戦", "{A}が{B}の側で参戦", 0.25},
    {"講和", "{A}と{B}が講和。{A}が{N}地方を得る", 0.6}, {"白紙", "{A}と{B}が講和。境は変わらず", 0.3}, {"首都陥落", "{A}が{B}の都を落とす", 1.5}, {"同盟", "{A}と{B}が同盟", 0.25},
    {"朝貢", "{A}が{B}に朝貢する", 0.6}, {"属国", "{A}が{B}の属国になる"}, {"併合", "{A}が{B}を併合"}, {"革命", "{C}が{B}を倒し、{A}をおこす（{B}は{N}年続いた）", 2.5},
    {"合同", "{A}の君主が{B}の位も継ぐ"}, {"連合", "{A}など{N}か国が{B}に対して連合"}, {"破綻", "{A}の財政が破綻"}, {"飢饉", "{A}で飢饉（人口の{N}%が死ぬ）"}, {"疫病", "疫病で{N}万人が死ぬ", 2},
    {"冷害", "冷害で各地が不作"}, {"技術", "{C}が生まれる", 3}, {"大移動", "{C}人が攻め込み、{A}を建てる", 3}, {"侵入", "{C}人が{B}に攻め込む"}, {"民族分岐", "{C}人がいくつかに分かれる"},
    {"言語消滅", "{C}の話し手がいなくなる"}, {"宮廷語", "{A}の宮廷で{C}が話されるようになる"}, {"改名", "{C}が{A}と名を改める", 2}, {"会戦", "{A}が{C}で{B}を破る"},
    {"引き分け", "{A}と{B}が{C}で戦い、引き分ける", 0.5}, {"寝返り", "{A}が{B}を裏切り、敵につく"}, {"占領", "{A}が{B}の都の{C}を占領する"}, {"地名", "{C}と呼ばれるようになる", 1},
    {"議会", "{A}に議会ができる"}, {"鎮圧", "{A}が{B}の反乱を鎮める"}, {"離脱", "{A}が{B}の支配から離れる", 0.4}, {"内乱終結", "{A}の内乱が終わる"}, {"開教", "{C}が起こる", 5},
    {"国教", "{A}が{C}を国教とする", 1.2}, {"分派", "{C}が分かれる", 3}, {"正当化", "{A}が{B}を攻める口実を作り始める（{C}）", 0.35}, {"断念", "{A}が{B}を攻める計画をやめる", 0.2},
    {"磁気嵐", "低緯度の空が、夜どおし赤く光る（オーロラ）"}, {"客星", "昼も見える明るい星が現れる（超新星）"}, {"封土", "{B}が、家臣に{A}を領地として任せる", 0.5}, {"連合王国", "{A}と{B}が、一つの国になる", 3},
    {"連邦", "{N}{C}が集まり、{A}になる", 2}, {"加盟", "{B}が{A}に州として加わる", 0.6}, {"脱退", "{A}が{B}から抜ける"}, {"教皇", "{C}が初めて選ばれ、座を定める", 4},
    {"寄進", "{A}が{C}に土地を贈り、{B}に加える", 1.5}, {"戴冠", "{C}が、{A}の皇帝の即位を認める", 0.7}, {"不承認", "{C}が、{A}の君主の即位を認めない"}, {"破門", "{A}の{C}が、教皇に破門される"},
    {"仲裁", "{C}が、{A}と{B}の戦争を仲裁する", 0.8}, {"聖戦の呼びかけ", "{C}が{B}への聖戦を呼びかけ、{A}など{N}か国が応じる", 2}, {"対立教皇", "{A}が、もう1人の{C}を立てる", 2},
    {"教皇の合一", "2人いた{C}が、1人に戻る", 1.5}, {"街道", "{A}が、都と{C}を結ぶ街道を開く（約{N}km）", 1.2}, {"降伏", "{A}の軍{N}人が、{B}に降伏する", 5},
    {"捕虜の帰国", "{A}の捕虜{N}人が、{B}から帰る", 3}, {"捕虜の奴隷化", "{A}の捕虜{N}人が、{B}で奴隷にされる", 3}, {"地震", "{A}の{C}で大地震（約{N}人が死ぬ）", 6},
};
struct Say {                                                      // 出来事の種類の番号（SAY の行）。一覧にない名前は、ビルドのときにエラーになる
    int no;
    template <size_t N> consteval Say(const char (&name)[N]) : no(-1) {
        for (int i = 0; i < (int)std::size(SAY); i++)
            if (SAY[i].kind == std::string_view(name, N - 1)) no = i;
        if (no < 0) throw "知らない出来事";
    }
};
int saying(std::string_view kind) {                               // なければ -1
    for (int i = 0; i < (int)std::size(SAY); i++)
        if (SAY[i].kind == kind) return i;
    return -1;
}
enum { RULE, CHANCE, DICE };                                      // 出来事に、乱数がどう関わったか（planet/why.py）
constexpr int64_t EVER = 1 << 30;

// 2つめが年の並びから、年 y のときの値を選ぶ。最初の年より前なら、最初の値
template <class T> const T& when(const std::vector<std::pair<int64_t, T>>& v, int64_t y) {
    size_t i = 0;
    while (i + 1 < v.size() && v[i + 1].first <= y) i++;
    return v[i].second;
}
int64_t step_round(double v, double unit) {                       // unit の倍数にする。ちょうど真ん中なら、偶数のほう（Python の round(v, -n) と同じ）
    const double r = std::fmod(v, unit);
    double n = (v - r) / unit;
    if (r > unit / 2 || r == unit / 2 && std::fmod(n, 2) == 1) n++;
    return (int64_t)(n * unit);
}
std::string kana_of(const Tongue& t, const std::string& c) { return language::kana(*t.words.find(c)); }
std::array<double, 3> minus(const double* a, const double* b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double norm(const std::array<double, 3>& v) { return std::sqrt(dot3(v.data(), v.data())); }
}

Chronicle::Chronicle(const State& s, const Ground& land, uint64_t seed_, const std::function<void(const std::string&)>& say) : end(s.y + 1), st(s), L(land), seed(seed_), plain(HERE.naming) {
    size.resize(st.folk_count);
    for (int64_t i = 0; i < st.K * 4; i++)
        if (st.folk_E[i] >= 0) size[st.folk_E[i]] += st.folk_X[i] * st.eco_N[i / 4];
    lines();
    assign();
    N = plain ? std::make_unique<nouns::NounNamer>(tongues, seed) : std::make_unique<names::Namer>(tongues, seed);
    for (auto& [u, y, c] : st.caps_log.rows) {
        auto [i, fresh] = seat.try_emplace(st.back[c], y);
        if (!fresh) i->second = std::min(i->second, y);
    }
    for (size_t i = 0; i < st.rulers_reign.size(); i++) rows[st.rulers_reign[i].uid].push_back(i);
    folk_names();
    faith_names();
    state_names();
    if (HERE.people) {                                            // 人名だけを、戦国武将風にする
        samurai::People P(*this);
        rname = std::move(P.rulers), oname = std::move(P.men), ryomi = std::move(P.ruler_yomi), oyomi = std::move(P.man_yomi), warlords = true;
    } else {
        court_names();
        ruler_names();
    }
    battle_names();
    if (!say) return;
    std::map<int64_t, int> roots;
    int64_t n = 0, folks = 0;
    for (size_t i = 0; i < speak.size(); i++)
        if (speak[i] > 0) n++, roots[tree.root[i]]++;
    for (double x : size) folks += x > 0;
    say(std::format("名づけ: 言語 {}（語族 {}）、民族 {}、国 {}、君主 {}", n, roots.size(), folks, sname.size(), rname.size()));
}
Chronicle::~Chronicle() = default;

// ---- マスごとの言葉の移り変わり ----
void Chronicle::lines() {
    auto& [c, d, t, r, w] = st.folk_log.data;
    Ints y;
    for (auto& q : st.folk_log.rows) y.insert(y.end(), q[1], q[0]);
    for (int64_t i : np_argsort(y.size(), [&](int64_t i) { return std::pair(st.back[c[i]], y[i]); }))
        ly.push_back(y[i]), lc.push_back(st.back[c[i]]), ld.push_back(d[i]), lt.push_back(t[i]), lr.push_back(r[i]), lw.push_back(w[i]);
    for (int64_t k = 0; k <= st.K; k++) lp.push_back(std::lower_bound(lc.begin(), lc.end(), k) - lc.begin());
}

void Chronicle::assign() {
    const Ints tongue(st.folk_tongue, st.folk_tongue + st.folk_count);
    const size_t n = st.folk_par_.size();
    // 言語ごとの、話される場所の中心（最後に話されていた時）
    std::map<int64_t, std::array<double, 3>> pos;
    auto middle = [&](auto cell, auto lang, int64_t count) {
        std::vector<std::array<double, 3>> s(n);
        for (int64_t i = 0; i < count; i++)
            for (int a = 0; a < 3; a++) s[lang(i)][a] += st.pos[cell(i) * 3 + a];
        for (size_t q = 0; q < n; q++)
            if (const double r = norm(s[q]); r > 1e-6) pos[q] = {s[q][0] / r, s[q][1] / r, s[q][2] / r};
    };
    middle([&](int64_t i) { return lc[i]; }, [&](int64_t i) { return lt[i]; }, lc.size());
    middle([](int64_t k) { return k; }, [&](int64_t k) { return tongue[st.folk_dom[k]]; }, st.K);
    auto a = tongues::assign({st.folk_par_, st.folk_age_}, tongue, size, pos, seed);
    tree = std::move(a.tree), tongues = std::move(a.tongues), family = std::move(a.family);
    speak.assign(n, 0);
    for (size_t e = 0; e < tongue.size(); e++) speak[tongue[e]] += size[e];
    if (plain) std::tie(tongues, family) = nouns::assign(tree, tongues, speak, seed);
}

std::vector<names::Spoken> Chronicle::line(int64_t k) const {
    std::vector<names::Spoken> r;
    for (int64_t i = lp[k]; i < lp[k + 1]; i++)
        if (r.empty() || lt[i] != r.back().lang) r.push_back({ly[i], lt[i], lr[i], lw[i]});
    return r;
}

int64_t Chronicle::folk_at(int64_t k, int64_t y) const {
    auto a = ly.begin() + lp[k];
    return ld[lp[k] + std::max<int64_t>(std::upper_bound(a, ly.begin() + lp[k + 1], y) - a - 1, 0)];
}

// ---- 町 ----
const std::vector<Past>& Chronicle::town(int64_t k) {
    if (auto i = town_.find(k); i != town_.end()) return i->second;
    const bool big = st.eco_town[k] > 1e5;
    const int64_t c = st.cell[k];
    const char* kind = st.coast[k] ? "港" : st.river[k] ? "川" : L.relief[c] > 260 || L.elev[c] > 1500 ? "山" : "野";
    Rng g = N->rng({2, k});
    auto make = [&](const Tongue& t, Rng& g) {
        Name n = N->town(t, g, kind, in(town_used));
        town_used.insert(n.text);
        return n;
    };
    auto h = N->history(line(k), make, names::STAY.at(big ? "大都市" : "町"), g);
    // 「あわび村」は、都になると「あわび」になる。最後に10万人をこえる町は、はじめから「村」を付けない
    if (auto s = seat.find(k); s != seat.end()) h = grow(h, s->second);
    else if (big) h = grow(h, h[0].y);
    return town_[k] = std::move(h);
}

// 名の履歴 h を、since 年から、大きな町の名にする
std::vector<Past> Chronicle::grow(const std::vector<Past>& h, int64_t since) {
    std::vector<Past> r;
    for (size_t i = 0; i < h.size(); i++) {
        auto& [y, n, how] = h[i];
        if ((i + 1 < h.size() ? h[i + 1].y : EVER) <= since) {
            r.push_back(h[i]);
            continue;
        }
        const Name x = N->grown(n, in(town_used));
        town_used.insert(x.text);
        if (y < since && x.text != n.text) r.push_back(h[i]), r.push_back({since, x, 4});
        else if (r.empty() || r.back().n.text != x.text) r.push_back({y, x, how});
    }
    return r;
}

const names::Name& Chronicle::town_at(int64_t k, int64_t y) {
    auto& h = town(k);
    size_t i = h.size() - 1;
    while (i && h[i].y > y) i--;
    return h[i].n;
}

// ---- 民族と宗教 ----
void Chronicle::folk_names() {
    Set used;
    for (int64_t e = 0; e < st.folk_count; e++) {
        Rng g = N->rng({3, e});
        fname.push_back(N->folk(speech(e), g, in(used)));
        used.insert(fname.back().text);
    }
}

void Chronicle::faith_names() {
    creed.push_back({"土地の信仰", ""}), pope.push_back("");
    for (int64_t k = 1; k < st.faith_count; k++) {
        Rng g = N->rng({9, k});
        creed.push_back(N->faith(speech(st.faith_folk[k]), g, st.faith_up[k] > 0));
    }
    for (int64_t k = 1; k < st.faith_count; k++) {                // その教えが起こった土地の言葉で「日の人」「天の人」などと言う
        const Tongue& t = speech(st.faith_folk[k]);
        Rng g = N->rng({12, k});
        if (plain) {
            pope.push_back(pick(g, POPE));
            continue;
        }
        Texts a, b;
        for (const char* c : {"日", "天", "光", "火", "星", "山"})
            if (t.words.has(c)) a.push_back(c);
        for (const char* c : {"人", "父", "長"})
            if (t.words.has(c)) b.push_back(c);
        pope.push_back(a.empty() || b.empty() ? "教皇" : kana_of(t, pick(g, a)) + kana_of(t, b[0]));
    }
}

// ---- 国 ----
Texts Chronicle::compass(int64_t k, const std::vector<int64_t>& others) const {
    const double* P = L.pos.data();                               // マスの番号で引くので、本当は st.pos を使うべき所（Python と同じ動きにしてある）
    std::array<double, 3> c{};
    for (int64_t q : others)
        for (int a = 0; a < 3; a++) c[a] += P[q * 3 + a];
    for (double& x : c) x /= (double)others.size();
    const double l = norm(c);
    for (double& x : c) x /= l;
    std::array<double, 3> e = {-c[1], c[0], 0};
    const double f = std::max(norm(e), 1e-9);
    for (double& x : e) x /= f;
    const std::array<double, 3> n = {c[1] * e[2] - c[2] * e[1], c[2] * e[0] - c[0] * e[2], c[0] * e[1] - c[1] * e[0]}, v = minus(P + k * 3, c.data());
    const double x = dot3(v.data(), e.data()), y = dot3(v.data(), n.data()), r = std::hypot(x, y), s = std::sqrt(0.5);
    double far = 0;
    for (int64_t q : others) far = std::max(far, norm(minus(P + q * 3, c.data())));
    Texts w;
    if (others.size() > 2 && r < 0.4 * far || r < 1e-6) w.push_back(nouns::COMPASS.back());      // 3つ以上に分かれたときの、真ん中の国
    const double way[8][2] = {{1, 0}, {-1, 0}, {0, -1}, {0, 1}, {s, s}, {s, -s}, {-s, -s}, {-s, s}};
    for (int part : {0, 4}) {
        std::vector<std::pair<double, std::string>> fit;
        for (int i = part; i < part + 4; i++) fit.push_back({x * way[i][0] + y * way[i][1], nouns::COMPASS[i]});
        std::sort(fit.rbegin(), fit.rend());
        for (auto& [a, name] : fit)
            if (a > 0.5 * r) w.push_back(name);
    }
    return w;
}

void Chronicle::state_names() {
    struct Turn { int64_t y, late, u, e, k; auto operator<=>(const Turn&) const = default; };
    struct Gone { int64_t top, y; Name n; };                      // 滅びた国: 最大の広さ、滅びた年、もとの名
    struct Using { int64_t until, top, cap, from; };              // 名を使っている国: 使わなくなる年、広さ、都、使いはじめた年
    std::vector<Turn> turns;
    std::map<int64_t, Ints> born;                                 // 年 → その年にできた国
    std::map<int64_t, std::vector<Gone>> past, place;             // 民族 → 国、都のマス → 国
    std::map<std::string, std::map<int64_t, Using>> lived;        // もとの名 → 国
    std::map<std::string, int64_t> until;                         // 名 → 使われなくなる年
    std::map<int64_t, std::vector<Name>> plan;                    // その年にできる国の、受けつげる名。年の初めにまとめて調べる
    std::map<int64_t, Rng> dice;
    std::map<int64_t, int64_t> last;
    std::map<int64_t, std::string> now;                           // 国 → いま使っている、もとの名
    Set used, folks;
    for (auto& [u, y, c] : st.caps_log.rows) caps[u].push_back({y, st.back[c]});
    for (auto& [u, y, f] : st.forms_log.rows) forms[u].push_back({y, f});
    for (auto& n : fname) folks.insert(n.text);
    for (auto& [u, q] : st.states.items) {
        born[q.from].push_back(u);
        turns.push_back({q.from, 0, u, q.folk, caps.at(u)[0].second});
    }
    std::map<int64_t, int> seen;
    for (auto& [u, y, e, k, h] : st.rulers_dynasty)
        if (seen[u]++ && st.states.has(u)) turns.push_back({y, 1, u, e, k});
    std::sort(turns.begin(), turns.end());                        // 名づけは、起きた年の順に行う。同じ年の中では、国ができるほうを、名を改めるほうより先にする

    // 同じ民族か同じ都の国で、栄えて、滅びてから1000年たっていないものの名
    auto heir = [&](int64_t e, int64_t k, int64_t y) {
        Dict<std::string, std::pair<int64_t, Name>> kin;
        for (auto* v : {&past[e], &place[k]})
            for (auto& [t, z, n] : *v)
                if (t >= 12 && y - 1000 < z && z <= y) {
                    auto& q = kin[n.text];
                    q = {std::max(q.first, t), n};
                }
        std::stable_sort(kin.items.begin(), kin.items.end(), [](auto& a, auto& b) { return a.second.first > b.second.first; });
        std::vector<Name> r;
        for (auto& x : kin.items)
            if (r.size() < 3) r.push_back(x.second.second);
        return r;
    };
    // 同じ名を使う国が同時にあるとき、その名 → 都の方角の語（合う順）
    auto crowd = [&](const std::vector<Name>& kin, int64_t u, int64_t k, int64_t y) {
        std::map<std::string, Texts> r;
        std::map<std::string, Ints> twin;
        if (!plain || kin.empty()) return r;
        if (y == st.states.find(u)->from)                         // 同じ年にできて、同じ名を継ぐ国。継ぐかどうかは、land の最初の乱数と同じ値で先に見る
            for (int64_t v : born[y])
                if (auto& h = plan[v]; v != u && !h.empty() && N->rng({4, v}).random() < 0.5) twin[h[0].text].push_back(caps.at(v)[0].second);
        for (auto& n : kin) {
            std::pair<int64_t, int64_t> big{-1, -1};
            for (auto& [v, q] : lived[n.text])
                if (v != u && q.until > y) big = std::max(big, {q.top, q.cap});
            auto t = twin.find(n.text);
            if (big.first >= 0) r[n.text] = compass(k, {big.second});
            else if (t != twin.end()) {
                Ints o = {k};
                o.insert(o.end(), t->second.begin(), t->second.end());
                r[n.text] = compass(k, o);
            }
        }
        return r;
    };
    int64_t at = -1;
    for (auto [y, late, u, e, k] : turns) {
        const Realm& S = *st.states.find(u);
        const int64_t top = S.top, gone = S.to >= 0 ? S.to : EVER;
        Rng& g = dice.try_emplace(u, N->rng({4, u})).first->second;
        if (e < 0 && !late) e = folk_at(k, y);
        if (y != at) {
            at = y;
            for (int64_t v : born[y]) {
                const int64_t q = st.states.find(v)->folk, c = caps.at(v)[0].second;
                plan[v] = heir(q >= 0 ? q : folk_at(c, y), c, y);
            }
        }
        auto make = [&] {
            // 同じ年に、ほかの国が使いはじめた名は継がない。一番に継ぎたい名が同じときだけ、方角で分ける
            const auto from = late ? heir(e, k, y) : plan[u];
            std::vector<Name> kin;
            for (size_t i = 0; i < from.size(); i++) {
                bool taken = false;
                for (auto& [v, q] : lived[from[i].text]) taken |= v != u && q.from == y;
                if (!taken || !late && !i) kin.push_back(from[i]);
            }
            names::Founding f;
            f.folk = &fname[e], f.town = &town_at(k, y);
            f.living = [&](const std::string& x) { auto i = until.find(x); return i != until.end() && i->second > y - 100; };
            f.used = top >= 3 || plain ? in(used) : f.living;
            f.kin = kin, f.folks = in(folks), f.side = crowd(kin, u, k, y);
            const Name n = N->land(speech(e), g, f);
            Name base = n;
            for (auto& q : kin)
                if (n.mean == "昔の" + q.text + "を継ぐ国") {
                    base = q;
                    break;
                }
            for (auto* v : {&past[e], &place[k]}) v->push_back({top, gone, base});
            if (late) lived[now[u]][u].until = y;                 // 名を改めたら、前の名は使わない
            now[u] = base.text;
            lived[base.text][u] = {gone, top, k, y};
            if (top >= 3) used.insert(n.text);
            auto& z = until[n.text];
            z = std::max(z, gone);
            return n;
        };
        if (!late) sname[u] = {{y, make()}}, last[u] = e;
        else if (auto& h = sname[u]; e >= 0 && e != last[u] && y > h.back().first + 20) {
            if (g.random() < 0.25 && folk::near(st, e, last[u]) < 0.8) {
                h.push_back({y, make()});
                if (top >= 12) renamed.push_back({y, u, h[h.size() - 2].second.text});
            }
            last[u] = e;
        }
    }
}

int64_t Chronicle::form_at(int64_t u, int64_t y) const {
    auto i = forms.find(u);
    return i == forms.end() || i->second[0].first > y ? CHIEF : when(i->second, y);
}
const names::Name* Chronicle::name_at(int64_t u, int64_t y) const {
    auto i = sname.find(u);
    return i == sname.end() ? nullptr : &when(i->second, y);
}

// ---- 家臣 ----
// 家名は家ごとに1つで、代々使う。同じ人の行は、同じ名になる
void Chronicle::court_names() {
    std::map<int64_t, Texts> near;                                // 国 → ほぼ同じころの家臣。同じ名にしない
    for (size_t i = 0; i < st.court_people.size(); i++) {
        const Person& p = st.court_people[i];
        if (p.same >= 0) {                                        // 国号が替わっても、同じ人
            oname.push_back(Crowned(oname[p.same]));
            continue;
        }
        Rng g = N->rng({10, (int64_t)i});
        const std::string& h = house(p.house);
        Texts& v = near[p.uid];
        std::string x;
        for (int n = 0; n < 20; n++) {
            auto [name, sur] = N->person(speech(p.folk), g);
            x = name.substr(sur.size());
            if (x != h && std::find(v.begin(), v.end(), h + x) == v.end()) break;
        }
        v.push_back(h + x);
        if (v.size() > 12) v.erase(v.begin());
        oname.push_back({x, h});
    }
}

const std::string& Chronicle::house(int64_t h) {                  // 姓のない言葉では、空
    auto [i, fresh] = hname.try_emplace(h);
    if (fresh) {
        Rng g = N->rng({11, h});
        auto [x, s] = N->person(speech(st.court_houses[h][3]), g);
        i->second = plain ? x : s;
    }
    return i->second;
}

std::string Chronicle::officer(int64_t i) const {
    auto& [x, h] = oname[i];
    return plain && !warlords ? x + "・" + h : h + x;
}

std::string Chronicle::read(int64_t i, bool man) const {
    if (warlords) return (man ? oyomi : ryomi)[i];
    if (!plain) return "";
    std::string x = man ? officer(i) : rname[i].name, rest, r;
    if (x.ends_with("世")) {                                      // 「二世」などの前まで
        size_t j = x.size() - 3;
        while (j >= 3 && any("二三四五六七八九十", x.substr(j - 3, 3))) j -= 3;
        if (j < x.size() - 3) rest = x.substr(j), x.resize(j);
    }
    auto& yomi = static_cast<const nouns::NounNamer&>(*N).yomi;
    for (size_t a = 0, b; a != x.npos; a = b == x.npos ? b : b + 3) {
        b = x.find("・", a);
        const std::string w = x.substr(a, b == x.npos ? b : b - a);
        auto y = yomi.find(w);
        r += (a ? "・" : "") + (y == yomi.end() ? w : y->second);
    }
    return r + rest;
}

// ---- 君主 ----
// 同じ国で同じ名が2度目からは「〇世」。中国語・韓国語などでは廟号を付ける。
// 一般名詞の名では「名・家名」とし、家名は王朝の間ずっと同じで、王朝の名にもなる。選ばれた元首や教主は、人ごとに違う家名を持つ
void Chronicle::ruler_names() {
    using Key = std::pair<int64_t, std::string>;                  // 国と名
    std::map<Key, int> count, many;
    std::set<Key> houses;
    std::map<int64_t, std::string> sur, line, clan;               // 王朝 → 姓、いまの君主、家名
    std::map<int64_t, Texts> temple, said;                        // 王朝 → 残りの廟号、国 → これまでの名
    std::map<int64_t, size_t> first;                              // 王朝 → 最初の君主の行
    std::map<int64_t, std::string> given;
    std::map<int64_t, Ints> before;                               // 国 → これまでの君主の行
    for (size_t i = 0; i < st.rulers_reign.size(); i++) {
        const Reign& r = st.rulers_reign[i];
        const int64_t u = r.uid, dyn = r.dyn;
        Ints& prev = before[u];
        prev.push_back(i);
        const bool fresh = !first.count(dyn), crown = !elected(r.form);
        if (r.how == 6 && !fresh) {                               // 同君連合: 上の国の君主
            rname.push_back({line[dyn], rname[first[dyn]].house});
            continue;
        }
        const Tongue& t = r.folk >= 0 ? speech(r.folk) : tongues.items[0].second;
        const bool family_first = !t.style.sur.empty();
        Rng g = N->rng({5, (int64_t)i});
        std::string x, s;
        auto person = [&] { std::tie(x, s) = N->person(t, g, r.sex); };
        const Crowned* was = r.who >= 0 ? &oname[r.who] : nullptr;      // 家臣だった人は、そのときの名と家名のまま
        if (was) {
            x = was->name;
            if (family_first && !was->house.empty()) x = was->house + x, s = was->house;
            if (plain) clan.try_emplace(dyn, was->house);
        } else if (g.random() < 0.2 && !said[u].empty())
            x = pick(g, said[u]);
        else
            person();
        for (int n = 0; n < 8 && !was && fresh && houses.count({u, s.empty() ? x : s}); n++) person();      // 新しい王朝は、その国で前にあった王朝と違う名にする
        if (family_first && !(was && s.empty())) {
            auto& s0 = sur.try_emplace(dyn, s).first->second;
            if (crown) x = s0 + x.substr(s.size());
        }
        if (!was && !(family_first && !plain)) {                  // 同じ国で、前の2人と同じ名と、3度目になる名は避ける
            auto near = [&] {
                for (size_t q = prev.size() > 3 ? prev.size() - 3 : 0; q + 1 < prev.size(); q++)
                    if (auto v = given.find(prev[q]); v != given.end() && v->second == x) return true;
                return false;
            };
            for (int n = 0; n < 12; n++) {
                auto m = many.find({u, x});
                if (!near() && (m == many.end() || m->second < 2)) break;
                x = N->person(t, g, r.sex).first;
            }
        }
        many[{u, x}]++;
        given[i] = x;
        std::string own = x;
        if (plain) {
            std::string c = crown && clan.count(dyn) ? clan[dyn] : "";
            for (int n = 0; n < 20 && (c.empty() || c == x); n++) {
                if (!c.empty()) own = x = N->person(t, g, r.sex).first;
                else if (auto q = N->person(t, g).first; q != x && !houses.count({u, q})) c = q;
            }
            if (c.empty()) c = N->person(t, g).first;
            if (crown) clan[dyn] = c;
            x += "・" + c;
        }
        std::string nm;
        const bool han = (t.seat == "中国語" || t.seat == "広東語" || t.seat == "韓国語" || t.seat == "ベトナム語") && is_in(r.form, {KING, EMPIRE, UNITED}) && !r.sex;
        if (han) {
            auto pop = [&] {
                Texts& q = temple[dyn];
                std::string v = q.empty() ? "末主" : q[0];
                if (!q.empty()) q.erase(q.begin());
                return v;
            };
            if (fresh || !temple.count(dyn)) {
                Texts q;
                if (fresh) q.push_back(names::TEMPLE[0]);
                for (int64_t j : g.permutation(names::TEMPLE.size() - 1)) q.push_back(names::TEMPLE[j + 1]);
                temple[dyn] = q;
                nm = fresh ? "太祖" : pop();
            } else
                nm = pop();
            nm += " " + x;
        } else {
            const int k = ++count[{u, x}];
            if (!family_first) said[u].push_back(own);
            nm = x + (k > 1 && crown && !family_first ? names::number(k) + "世" : "");
        }
        std::string home;
        auto s0 = sur.find(dyn), c0 = clan.find(dyn);
        if (fresh) {
            first[dyn] = i;
            houses.insert({u, s0 != sur.end() && !s0->second.empty() ? s0->second : c0 != clan.end() ? c0->second : x});
            if (!crown) home = "";
            else if (s0 != sur.end()) home = head(x, length(s0->second)) + "氏";
            else if (t.family == "日本") home = town_at(st.rulers_dynasty[dyn][3], r.from).text + "家";
            else home = x + "朝";
        } else
            home = rname[first[dyn]].house;
        if (plain) home = crown ? clan[dyn] + "朝" : "";           // 政体が替わると、同じ王朝の番号のまま選ばれた元首になることがある
        line[dyn] = nm;
        rname.push_back({nm, home});
    }
}

int64_t Chronicle::ruler_at(int64_t u, int64_t y, bool end) const {
    int64_t best = -1;
    if (auto v = rows.find(u); v != rows.end())
        for (int64_t i : v->second) {
            const int64_t a = st.rulers_reign[i].from, b = st.rulers_reign[i].to;
            if (end && b == y) return i;
            if (a <= y && (b < 0 || y <= b)) best = i;
        }
    return best;
}

std::string Chronicle::title(int64_t i) const {
    const Reign& r = st.rulers_reign[i];
    return r.sex && *QUEEN[r.form] ? QUEEN[r.form] : TITLE[r.form];
}

// ---- 会戦 ----
// 近くの町の名から「○○の戦い」。同じ名の土地での2度目からは「第2次」を付ける
void Chronicle::battle_names() {
    std::map<std::string, int> n;
    for (auto& b : st.armies_battles) {
        const std::string& t = town_at(st.back[b.cell], b.t / 12).text;
        const int k = ++n[t];
        bname.push_back((k > 1 ? std::format("第{}次", k) : "") + t + "の戦い");
    }
}

// 理由の文の中の「会戦#番号」を、会戦の名に替える
std::string Chronicle::told(const std::string& why) const {
    const std::string mark = "会戦#";
    std::string r;
    size_t i = 0;
    for (size_t j; (j = why.find(mark, i)) != why.npos;) {
        size_t k = j + mark.size(), no = 0;
        r += why.substr(i, j - i);
        for (; k < why.size() && isdigit((unsigned char)why[k]); k++) no = no * 10 + (why[k] - '0');
        r += k > j + mark.size() ? bname[no] : mark;
        i = k;
    }
    return r + why.substr(i);
}

// ---- 出来事 ----
struct Chronicle::Event {
    int64_t y;
    int kind;                                                     // SAY の行
    int64_t a, b, cell;                                           // 国の番号（uid。なければ -1）、全球のマス
    std::string c;                                                // そえる語
    int64_t n;                                                    // 数
    std::string why;
    int64_t luck, mon;
    double size;
};

std::vector<Chronicle::Event> Chronicle::events() {
    constexpr size_t MOST = 60000;                                // 年表にのせる数
    std::vector<Event> r;
    auto ruler = [&](int64_t i) { return i >= 0 ? rname[i].name : "君主"; };
    auto joins = [](std::string_view k) { return k == "併合" || k == "連合王国" || k == "加盟"; };      // B の国が、A の一部になる出来事
    std::set<std::tuple<int64_t, int, int64_t>> same;             // ほかの行と同じことを、2度書かないため
    for (auto& e : st.events.rows)
        if (const auto k = KINDS[e.kind]; k == "王朝交代" || k == "革命" || joins(k)) same.insert({e.y, saying(k), joins(k) ? e.b : e.a});
    for (size_t j = 0; j < st.events.rows.size(); j++) {
        const auto& [y, kind, a, b, cell, val, sz] = st.events.rows[j];
        const Why& why = st.whys.rows[j];
        std::string_view k = KINDS[kind];
        auto is = [&](auto... x) { return ((k == x) || ...); };
        auto also = [&](Say s) { return same.count({y, s.no, a}) > 0; };
        if (is("即位", "幼君", "女王") && (also("王朝交代") || also("革命")) || k == "滅亡" && (also("併合") || also("連合王国") || also("加盟"))) continue;
        if (a >= 0 && !sname.count(a) || b >= 0 && !sname.count(b)) continue;      // 都市国家が関わるものは、のせない
        std::string c;
        double n = 0;
        auto here = [&] { return town_at(st.back[cell], y).text; };
        if (k == "建国") c = here();
        else if (k == "滅亡") k = b >= 0 ? "滅ぼす" : k, n = val;
        else if (is("即位", "幼君", "女王")) c = ruler(val >= 0 ? (int64_t)val : ruler_at(a, y));
        else if (is("王朝交代", "称帝")) c = ruler(ruler_at(a, y));
        else if (k == "革命") c = ruler(ruler_at(a, y)), n = val;
        else if (is("暗殺", "戦死")) c = ruler(ruler_at(a, y, true));
        else if (k == "継承法") c = tables::SUCC[(int64_t)val];
        else if (k == "政体") c = SUFFIX[(int64_t)val];
        else if (is("会戦", "引き分け")) c = bname[(int64_t)val], n = val;
        else if (is("遷都", "占領", "街道")) c = here(), n = k == "街道" ? step_round(val, 10) : 0;
        else if (is("崩壊", "分割相続", "連合", "降伏", "捕虜の帰国", "捕虜の奴隷化")) n = val;
        else if (k == "独立" && val == -2) k = "独立戦";
        else if (is("宣戦", "正当化")) c = tables::CB[(int64_t)val];
        else if (k == "講和") n = (int64_t)val, k = n ? "講和" : "白紙";
        else if (k == "飢饉") n = std::nearbyint(val * 100);
        else if (k == "地震") c = here(), n = val >= 1e4 ? step_round(val, 1e4) : std::stod(std::format("{:.1e}", val));
        else if (k == "疫病") n = std::nearbyint(val / 1e4);
        else if (k == "連邦") c = val > 0 ? "か国" : "地方", n = std::abs(val);
        else if (k == "破門") c = ruler((int64_t)val);
        else if (is("教皇", "寄進", "戴冠", "不承認", "仲裁", "聖戦の呼びかけ", "対立教皇", "教皇の合一")) {
            const int64_t q = (int64_t)val % 1000;
            n = (int64_t)val / 1000, c = creed[q].first + "の" + pope[q];
        } else if (k == "技術") c = tables::TECH[(int64_t)val];
        else if (is("大移動", "侵入", "民族分岐")) c = fname[(int64_t)val].text;
        else if (is("開教", "国教", "分派")) {
            c = creed[(int64_t)val].first;
            if (k == "分派") c = creed[st.faith_up[(int64_t)val]].first + "から" + c;
        } else if (k == "宮廷語") c = speech((int64_t)val).name;
        if (plain && is("離反", "独立")) {                        // 反乱した民族
            const int64_t e = st.states.find(a)->folk;
            c = fname[e >= 0 ? e : folk_at(caps.at(a)[0].second, y)].text;
        }
        const int s = saying(k);
        if (s < 0 || k == "侵入" && b < 0) continue;
        r.push_back({y, s, a, b, cell, c, (int64_t)n, told(why.text), why.luck, st.evm.rows[j], (double)sz});
    }
    for (auto& [y, u, old] : renamed) r.push_back({y, Say("改名").no, u, -1, -1, old, 0, "国を治める民族が替わり、その言葉で名を付け直した", CHANCE, 11, 40});
    // 話し手のいなくなった、大きな言語
    struct Last { int64_t many = 0, y = -1, cell = -1; };
    std::vector<Last> q(speak.size());
    for (size_t i = 0; i < lt.size(); i++) {
        const int64_t till = i + 1 < lt.size() && lc[i + 1] == lc[i] ? ly[i + 1] : end;
        Last& l = q[lt[i]];
        l.many++;
        if (till > l.y) l.y = till, l.cell = st.cell[lc[i]];
    }
    for (size_t t = 0; t < q.size(); t++)
        if (q[t].many >= 25 && speak[t] <= 0 && q[t].y < end)
            r.push_back({q[t].y, Say("言語消滅").no, -1, -1, q[t].cell, tongues.find(t)->name, 0, "話し手が、まわりの大きな言語に乗り換えた", CHANCE, 11, (double)q[t].many});
    // 文字ができてからの、空の記録。歴史には影響しないので、専用の乱数で後から足す
    int64_t read = EVER;
    for (auto& e : st.events.rows)
        if (KINDS[e.kind] == "技術" && tables::TECH[(int64_t)e.val] == "文字") read = std::min(read, e.y);
    Rng g{seed, 9};
    auto sky = [&](Say k, double p, const char* why) {
        for (int64_t y = 0; y < end; y++)
            if (const double u = g.random(); u < p && y > read) r.push_back({y, k.no, -1, -1, -1, "", 0, why, DICE, (int64_t)(u / p * 12), 50});
    };
    sky("磁気嵐", 1 / 151., "恒星の表面の大爆発で、惑星の磁場が大きく乱れた（平均150年に1度の強さ）。電気を使わない時代なので、暮らしへの影響はほとんどない。時期は乱数");
    sky("客星", 1 / 200., "銀河の中の、遠い恒星の爆発。平均200年に1度で、数か月から3年ほど見える。暮らしへの影響はない。時期は乱数");
    // 大きいものから残して、年と月の順に並べる
    for (auto& e : r) e.size *= SAY[e.kind].weight;
    auto big = np_argsort(r.size(), [&](int64_t i) { return -r[i].size; });
    if (big.size() > MOST) big.resize(MOST);
    std::sort(big.begin(), big.end());
    std::stable_sort(big.begin(), big.end(), [&](int64_t a, int64_t b) { return std::pair(r[a].y, r[a].mon) < std::pair(r[b].y, r[b].mon); });
    std::vector<Event> v;
    for (int64_t i : big) v.push_back(std::move(r[i]));
    return v;
}

// ---- アプリに渡す形 ----
struct Chronicle::Packer {
    Store A;
    Texts all{""};                                                // 文字列の表。同じ文字列は1つにまとめる
    std::unordered_map<std::string, int64_t> no{{"", 0}};
    std::unordered_map<int64_t, int64_t> at, rgi, wri, bti;       // 国の番号 → 1〜、君主の記録の行 → 表の行、戦争、会戦

    int64_t operator()(const std::string& s) {
        auto [i, fresh] = no.try_emplace(s, (int64_t)all.size());
        if (fresh) all.push_back(s);
        return i->second;
    }
    static int64_t of(const std::unordered_map<int64_t, int64_t>& m, int64_t k, int64_t other) {
        auto i = m.find(k);
        return i == m.end() ? other : i->second;
    }
    int64_t state(int64_t u) const { return of(at, u, 0); }
    template <class T> void put(const std::string& name, const std::vector<T>& v) { A[name] = make_array(v); }
    // 行の並びを、列ごとに分けて書く（差分をとると、よく縮む）
    void table(const std::string& name, std::string_view cols, const Ints& rows) {
        const Texts c = split(cols);
        for (size_t i = 0; i < c.size(); i++) {
            std::vector<int32_t> v;
            for (size_t j = i; j < rows.size(); j += c.size()) v.push_back((int32_t)rows[j]);
            put(name + "_" + c[i], v);
        }
    }
};

namespace {
void add(Ints& v, std::initializer_list<int64_t> row) { v.insert(v.end(), row); }
// 書いた年（月）の並び y の、step ごとの始まりの行。n 個
std::vector<uint32_t> starts(const Ints& y, int64_t n, int64_t step) {
    std::vector<uint32_t> r;
    for (int64_t i = 0; i < n; i++) r.push_back(std::lower_bound(y.begin(), y.end(), i * step) - y.begin());
    return r;
}
template <class R> Ints years(const R& log) {                     // 記録の行の年を、中の数だけ並べる
    Ints y;
    for (auto& r : log.rows) y.insert(y.end(), r[1], r[0]);
    return y;
}
template <class T, class S> std::vector<T> as(const std::vector<S>& v) {
    std::vector<T> r;
    for (auto x : v) r.push_back((T)x);
    return r;
}
}

std::pair<Json, Store> Chronicle::pack(const std::vector<int64_t>& order) {
    for (int64_t k = 0; k < st.K; k++) town(k);                   // どのマスにも、地名の履歴を持たせる
    Packer S;
    Ints v;
    for (size_t i = 0; i < order.size(); i++) S.at[order[i]] = i + 1;
    for (int64_t u : order) {
        auto& r = *st.states.find(u);
        add(v, {r.from, r.to, S.state(r.parent), S.state(r.into), r.folk, r.top});
    }
    S.table("st", "born died parent killer folk top", v), v.clear();
    for (int64_t u : order)
        for (auto& [y, n] : sname.at(u)) add(v, {S.at[u], y, S(n.text), S(n.yomi), S(n.mean)});
    S.table("nm", "state y text yomi mean", v), v.clear();
    for (int64_t u : order)
        if (auto f = forms.find(u); f != forms.end())
            for (auto& [y, x] : f->second) add(v, {S.at[u], y, x});
    S.table("fm", "state y form", v), v.clear();
    for (int64_t u : order)
        for (auto& [y, k] : caps.at(u)) add(v, {S.at[u], y, st.cell[k]});
    S.table("cp", "state y cell", v), v.clear();
    for (int64_t k = 0; k < st.K; k++)
        for (auto& [y, n, h] : town_[k]) add(v, {st.cell[k], y, S(n.text), S(n.yomi), S(n.mean), h});
    S.table("tw", "cell y text yomi mean how", v), v.clear();
    pack_rulers(S, order);
    pack_series(S);
    for (auto& w : st.wars_wlog.rows)
        if (const size_t i = &w - st.wars_wlog.rows.data(); S.at.count(w.ua) && S.at.count(w.ud)) S.wri[i] = S.wri.size();
    pack_armies(S);
    pack_unions(S);
    pack_places(S.A);
    pack_past(S.A);
    for (auto& e : events()) {
        const bool fight = e.kind == Say("会戦").no || e.kind == Say("引き分け").no;      // この2つの「数」は、会戦の表の行
        const int64_t n = fight ? S.of(S.bti, e.n, -1) : e.n;
        add(v, {e.y, e.kind, S.state(e.a), S.state(e.b), e.cell, S(e.c), n, S(e.why), e.luck, e.mon, (int64_t)std::nearbyint(e.size * 10)});
    }
    S.table("ev", "y kind a b cell c n why luck mon size", v), v.clear();
    auto month = [](double t) { return (int64_t)std::nearbyint(t * 12); };      // 年の小数 → 月
    for (auto& w : st.wars_wlog.rows)
        if (S.at.count(w.ua) && S.at.count(w.ud)) {
            const int64_t a = month(w.from), b = month(w.to);
            add(v, {S.at[w.ua], S.at[w.ud], a / 12, a % 12, b / 12, b % 12, w.cb, (int64_t)std::nearbyint(w.score * 100), w.na, w.nd, w.sides});
        }
    S.table("wr", "a d from fm to tm goal score na nd parts", v), v.clear();
    for (auto& p : st.wars_pacts.rows)
        if (S.at.count(p.a) && S.at.count(p.b)) {
            const int64_t a = month(p.from), b = month(p.to);
            add(v, {p.kind, S.at[p.a], S.at[p.b], a / 12, a % 12, b / 12, b % 12});
        }
    S.table("pc", "kind a b from fm to tm", v);
    pack_faiths(S);
    Json folks = pack_folks(S), says = Json::array(), kinds = Json::array(), title = Json::array(), queen = Json::array(), suffix = Json::array();
    for (auto& s : SAY) kinds.push(std::string(s.kind)), says.push(plain ? nouns::say(std::string(s.kind), std::string(s.text)) : std::string(s.text));
    for (int i = 0; i < 12; i++) suffix.push(SUFFIX[i]), title.push(TITLE[i]), queen.push(*QUEEN[i] ? QUEEN[i] : TITLE[i]);
    Json m = Json::object();
    m["start"] = st.start, m["end"] = end, m["tongues"] = folks["tongues"], m["families"] = folks["families"];
    m["says"] = says, m["seats"] = 1, m["people"] = plain ? nouns::PEOPLE : "人", m["kinds"] = kinds, m["forms"] = suffix, m["titles"] = title, m["queens"] = queen;
    m["roles"] = tables::ROLE, m["leaves"] = tables::OUT, m["modes"] = tables::MODE, m["battles"] = tables::TYPE, m["skies"] = tables::SKY, m["lands"] = tables::LAND;
    m["goods"] = tables::RES, m["stance"] = tables::STANCE, m["goals"] = tables::CB, m["pacts"] = tables::PACT, m["creeds"] = tables::CREED, m["hows"] = tables::HOW, m["exits"] = tables::EXIT;
    m["strings"] = S.all.size();
    std::vector<uint8_t> text;
    for (auto& s : S.all) {
        if (&s != S.all.data()) text.push_back('\n');
        text.insert(text.end(), s.begin(), s.end());
    }
    S.put("text", text);
    return {std::move(m), std::move(S.A)};
}

void Chronicle::pack_rulers(Packer& S, const std::vector<int64_t>& order) {
    Ints v;
    for (int64_t u : order)
        if (auto q = rows.find(u); q != rows.end())
            for (int64_t i : q->second) {
                const Reign& r = st.rulers_reign[i];
                S.rgi[i] = S.rgi.size();
                add(v, {S.at[u], r.from, r.to, S(rname[i].name), S(rname[i].house), r.age, r.sex});
                v.insert(v.end(), r.ab, r.ab + 6);
                add(v, {r.how, r.out, r.gen, r.form, r.folk, r.month, r.last, S(read(i))});
            }
    S.table("rg", "state from to name house age sex adm mil dip amb tol lux how exit gen form folk fm tm yomi", v);
}

// 国の移り変わりの数。10年ごと
void Chronicle::pack_series(Packer& S) const {
    // 人口は千人、お金は百石、兵は十人、面積はkm2、街道はkmの単位
    static const std::pair<const char*, float> COLS[] = {{"n", 1}, {"pop", 1e-3f}, {"gold", 1e-2f}, {"rev", 1e-2f}, {"men", 1e-1f}, {"leg", 1}, {"unrest", 1}, {"stance", 1}, {"rul", 1}, {"foreign", 1}, {"out", 1e-2f}, {"land", 1e-2f}, {"trade", 1e-2f}, {"mine", 1e-2f}, {"pay", 1e-2f}, {"army", 1e-2f}, {"area", 1}, {"road", 1}};
    const auto& v = std::get<0>(st.series.data);                  // 1行に20個: 年、国の番号、COLS の順の数
    auto key = [&](int64_t i) { return std::pair(S.state(v[i * 20 + 1]), v[i * 20]); };
    Ints keep;
    for (int64_t i : np_argsort(v.size() / 20, key))
        if (key(i).first && (int64_t)v[i * 20] % 10 == 0) keep.push_back(i);
    std::vector<int32_t> x;
    for (int64_t i : keep) x.push_back(key(i).first);
    S.put("sr_state", x), x.clear();
    for (int64_t i : keep) x.push_back(v[i * 20]);
    S.put("sr_y", x);
    for (size_t c = 0; c < std::size(COLS); c++) {
        x.clear();
        for (int64_t i : keep) x.push_back(std::nearbyint(v[i * 20 + 2 + c] * COLS[c].second));
        S.put(std::string("sr_") + COLS[c].first, x);
    }
}

// 家臣、軍の動き、会戦、国境の守備
void Chronicle::pack_armies(Packer& S) {
    auto& P = st.court_people;
    Ints men, v;
    for (size_t i = 0; i < P.size(); i++)
        if (S.at.count(P[i].uid)) men.push_back(i);
    std::sort(men.begin(), men.end(), [&](int64_t a, int64_t b) { return std::tuple(S.at[P[a].uid], P[a].from, a) < std::tuple(S.at[P[b].uid], P[b].from, b); });
    std::unordered_map<int64_t, int64_t> rti, hsi;
    for (size_t i = 0; i < men.size(); i++) rti[men[i]] = i;
    auto who = [&](int64_t i) { return S.of(rti, i, -1); };
    auto king = [&](int64_t i) { return S.of(S.rgi, i, -1); };
    for (int64_t i : men) {
        const Person& p = P[i];
        add(v, {S.at[p.uid], p.role, p.from, p.to, p.born, S(officer(i)), S(oname[i].house), p.gen, p.folk});
        v.insert(v.end(), p.ab, p.ab + 7);
        add(v, {p.loy, p.out, king(p.row), who(p.same), S(read(i, true))});
    }
    S.table("rt", "state role from to birth name house gen folk lead att def cun adm dip amb loy exit king prev yomi", v), v.clear();
    for (size_t i = 0; i < st.armies_hosts.size(); i++)
        if (auto& h = st.armies_hosts[i]; S.wri.count(h[0]) && S.at.count(h[1])) {
            hsi[i] = hsi.size();
            add(v, {S.wri[h[0]], S.at[h[1]], h[2], h[3], h[4]});
        }
    S.table("hs", "war state side from to", v), v.clear();
    for (auto& r : st.armies_track.rows)
        if (auto h = hsi.find(r.id); h != hsi.end()) add(v, {r.t, h->second, r.cell, r.men, r.mode, who(r.gid), king(r.king)});      // men は10人の単位
    S.table("ar", "t host cell men mode gen king", v), v.clear();
    auto& [cell, own] = st.held_log.data;
    const Ints t = years(st.held_log);                            // 占領: 1年ごとの始まりの行。oc_t は始まりからの月
    std::vector<uint16_t> state;
    for (int64_t u : own) state.push_back(S.state(u));
    S.put("oc_at", starts(t, end + 1, 12)), S.put("oc_t", as<int32_t>(t)), S.put("oc_cell", as<uint16_t>(cell)), S.put("oc_state", state);
    auto boss = [&](int64_t g) { return g >= 0 ? who(g) : g <= -2 && S.rgi.count(-2 - g) ? -2 - S.rgi[-2 - g] : -1; };      // 軍を率いた人。-2 以下なら君主
    for (size_t i = 0; i < st.armies_battles.size(); i++) {
        const Battle& b = st.armies_battles[i];
        if (!S.wri.count(b.war) || !S.at.count(b.a) || !S.at.count(b.b)) continue;
        S.bti[i] = S.bti.size();
        add(v, {S.wri[b.war], b.t, b.cell, S(bname[i]), b.kind, b.sky, b.land, S.at[b.a], S.at[b.b], b.na, b.nb, b.la, b.lb, boss(b.ga), boss(b.gb), king(b.ka), king(b.kb), b.win, b.da, b.db, S.state(b.turn), b.ca, b.cb, b.oa, b.ob, b.calm});
        for (size_t q = 0; q < 8; q++) q < b.steps.size() ? add(v, {b.steps[q][0], b.steps[q][1]}) : add(v, {-1, -1});
    }
    S.table("bt", "war t cell name kind sky land a b na nb la lb ga gb ka kb win da db turn ca cb oa ob calm p0 q0 p1 q1 p2 q2 p3 q3 p4 q4 p5 q5 p6 q6 p7 q7", v);
    std::vector<uint32_t> at{0};                                  // 10年ごと
    for (auto& r : st.armies_guards.rows) at.push_back(at.back() + r[1]);
    S.put("gd_at", at), S.put("gd_cell", as<uint16_t>(std::get<0>(st.armies_guards.data))), S.put("gd_men", std::get<1>(st.armies_guards.data));
}

// 国の中の州と、教皇の座
void Chronicle::pack_unions(Packer& S) {
    Ints v, uni(st.unions_units.size() + 1);                      // 州の番号 → 表の行 + 1。最後は「州でない」
    int64_t n = 0;
    for (size_t i = 0; i < st.unions_units.size(); i++) {
        const Unit& r = st.unions_units[i];
        if (!S.at.count(r.uid)) continue;
        uni[i] = ++n;
        const Name& name = sname.count(r.was) ? *name_at(r.was, r.from) : town_at(st.back[r.cell], r.from);
        add(v, {S.at[r.uid], S.state(r.was), r.from, r.to, r.cell, r.law, r.parl, r.army, S(name.text)});
    }
    S.table("un", "state was from to cell law parl army name", v), v.clear();
    auto& [cell, unit] = st.unions_log.data;
    std::vector<uint16_t> u;
    for (int64_t i : unit) u.push_back(i < 0 ? uni.back() : uni[i]);
    S.put("ul_at", starts(years(st.unions_log), end / 10 + 2, 10)), S.put("ul_cell", as<uint16_t>(cell)), S.put("ul_unit", u);      // 10年ごと
    std::vector<int32_t> p;
    for (auto& x : pope) p.push_back(S(x));
    S.put("ft_pope", p);
    for (auto& r : st.church_log) v.insert(v.end(), r.begin(), r.end());
    S.table("ps", "faith from to cell kind", v);
}

// 50年ごとの、マスの人口。最後の年との比を、16段で2倍になる数（128が同じ、0は人がいない）にする
void Chronicle::pack_past(Store& A) const {
    auto& n = std::get<0>(st.pop_log.data);
    std::vector<uint8_t> rate;
    for (size_t i = 0; i < n.size(); i++) {
        const double r = n[i] / std::max(st.eco_N[i % st.K], 1e-3);
        rate.push_back(n[i] < 1 ? 0 : clip(std::nearbyint(128 + 16 * std::log2(std::max(r, 1e-6))), 1, 255));
    }
    A["pn_cell"] = make_array(as<uint16_t>(Ints(st.cell, st.cell + st.K))), A["pn_rate"] = make_array(rate);
}

// マスごとの、月の気温（0.1℃）と雨（mm）、海岸までの距離（km）、近くで採れるもの、おもな収穫の月。海のマスは0
void Chronicle::pack_places(Store& A) const {
    const int64_t n = L.land.size();
    std::vector<int16_t> t(n * 12);
    std::vector<uint16_t> p(n * 12), far(n);
    std::vector<uint8_t> res(n), reap(n);
    Ints sea;
    for (int64_t i = 0; i < n; i++)
        if (!L.land[i]) sea.push_back(i);
    const double* P = L.pos.data();
    std::sort(sea.begin(), sea.end(), [&](int64_t a, int64_t b) { return P[a * 3 + 2] < P[b * 3 + 2]; });      // 一番近い海を探すとき、高さ（z）の近いものから見るため
    const float inset = 0.5f * std::sqrt(np_mean(std::vector<float>(st.area, st.area + st.K)));
    for (int64_t k = 0; k < st.K; k++) {
        const int64_t c = st.cell[k];
        for (int m = 0; m < 12; m++) {
            t[c * 12 + m] = std::nearbyint(st.season_T[m * st.K + k] * 10.f);
            p[c * 12 + m] = std::nearbyint(std::max(st.season_P[m * st.K + k], 0.f) * 30.4f);
        }
        for (int r = 0; r < 7; r++) res[c] |= (st.eco_res[k * 7 + r] > 0) << r;
        reap[c] = st.season_reap[k] + 1;
        if (sea.empty()) continue;
        const double* q = P + c * 3;
        double best = INFINITY;
        auto look = [&](int64_t s) {                              // これより先に、もっと近い海がありえなければ false
            const double* x = P + s * 3;
            if ((x[2] - q[2]) * (x[2] - q[2]) >= best) return false;
            auto d = minus(x, q);
            best = std::min(best, dot3(d.data(), d.data()));
            return true;
        };
        auto mid = std::lower_bound(sea.begin(), sea.end(), q[2], [&](int64_t s, double z) { return P[s * 3 + 2] < z; });
        for (auto i = mid; i != sea.end() && look(*i); i++) {}
        for (auto i = mid; i != sea.begin() && look(*--i);) {}
        far[c] = std::nearbyint(std::max(2 * std::asin(clip(std::sqrt(best) / 2, 0, 1)) * R_KM - inset, 0.));
    }
    A["pl_temp"] = make_array(t), A["pl_rain"] = make_array(p), A["pl_sea"] = make_array(far), A["pl_res"] = make_array(res), A["pl_reap"] = make_array(reap);
}

void Chronicle::pack_faiths(Packer& S) const {
    Ints n(st.faith_count), v;
    std::vector<double> pop(st.faith_count);
    for (int64_t k = 0; k < st.K; k++) n[st.faith_f[k]]++, pop[st.faith_f[k]] += st.eco_N[k];
    for (int64_t q = 0; q < st.faith_count; q++)
        add(v, {S(creed[q].first), S(creed[q].second), std::max<int64_t>(st.faith_up[q], 0), st.faith_kind[q], st.faith_born[q], st.faith_dead[q], q ? st.cell[st.faith_home[q]] : -1, st.faith_folk[q], n[q], (int64_t)(pop[q] / 1e3)});
    S.table("ft", "name by up kind y dead cell folk cells pop", v), v.clear();
    std::vector<Three> own;
    for (auto& [u, y, f] : st.faith_slog)
        if (S.at.count(u)) own.push_back({S.at[u], y, f});
    std::sort(own.begin(), own.end());
    for (auto& r : own) v.insert(v.end(), r.begin(), r.end());
    S.table("sf", "state y faith", v);
    auto& [cell, f] = st.faith_log.data;
    S.put("fh_at", starts(years(st.faith_log), end / 5 + 2, 5)), S.put("fh_cell", as<uint16_t>(cell)), S.put("fh_faith", as<uint16_t>(f));
    S.A["ft_rgb"] = make_array(creed_colors(), {st.faith_count, 3});
}

// 民族と言語
Json Chronicle::pack_folks(Packer& S) const {
    Ints ids, v;
    for (auto& x : tongues.items) ids.push_back(x.first);
    std::sort(ids.begin(), ids.end());
    std::map<int64_t, int64_t> ti, fi;                            // 言語、語族 → 番号
    Dict<int64_t, Ints> fams;
    for (int64_t t : ids) ti[t] = ti.size(), fams[tree.root[t]].push_back(t);
    std::vector<std::pair<double, int64_t>> fo;                   // 話し手の多い順の、語族
    for (auto& [r, q] : fams.items) {
        std::vector<double> s;
        for (int64_t t : q) s.push_back(speak[t]);
        fo.push_back({-np_sum(s), r});
    }
    std::stable_sort(fo.begin(), fo.end(), [](auto& a, auto& b) { return a.first < b.first; });
    Json langs = Json::array(), families = Json::array(), r = Json::object();
    for (auto& [s, root] : fo) {
        fi[root] = fi.size();
        std::string name;
        if (auto f = family.find(root); f != family.end()) name = f->second;
        if (name.empty()) {
            const Ints& q = *fams.find(root);
            name = tongues.find(*std::max_element(q.begin(), q.end(), [&](int64_t a, int64_t b) { return speak[a] < speak[b]; }))->name;
            name = head(name, length(name) - 1);                  // 「語」を除く
        }
        families.push(name + "語族");
    }
    for (int64_t t : ids) {
        const Tongue& x = *tongues.find(t);
        std::string words;
        for (const char* c : {"山", "川", "海", "水", "日", "人"})
            if (x.words.has(c)) words += (words.empty() ? "" : " ") + std::string(c) + "=" + kana_of(x, c);
        auto up = ti.find(tree.par[t]);
        Json j = Json::object();
        j["name"] = x.name, j["family"] = fi[tree.root[t]], j["kind"] = x.kind, j["seat"] = x.seat, j["up"] = up == ti.end() ? -1 : up->second;
        j["age"] = (int64_t)std::nearbyint(tree.age[t]), j["speakers"] = (int64_t)std::nearbyint(speak[t]), j["words"] = words;
        langs.push(j);
    }
    for (int64_t e = 0; e < st.folk_count; e++)
        add(v, {S(fname[e].text), S(fname[e].mean), ti[st.folk_tongue[e]], st.folk_born[e], st.folk_dead[e], (int64_t)(size[e] / 1e3)});
    S.table("fk", "name mean tongue born dead pop", v);
    const Ints y = years(st.folk_log);
    S.put("fc_at", starts(y, end / 5 + 2, 5)), S.put("fc_cell", as<uint16_t>(std::get<0>(st.folk_log.data))), S.put("fc_folk", as<uint16_t>(std::get<1>(st.folk_log.data)));
    Ints fam;                                                     // 民族 → 語族の番号
    for (int64_t e = 0; e < st.folk_count; e++) fam.push_back(fi[tree.root[st.folk_tongue[e]]]);
    auto [folk, base] = colors(fam, fo.size());
    S.A["fk_rgb"] = make_array(folk, {st.folk_count, 3}), S.A["fm_rgb"] = make_array(base, {(int64_t)fo.size(), 3});
    r["tongues"] = langs, r["families"] = families;
    return r;
}

// ---- 色 ----
namespace {
struct Shade { std::array<double, 3> rgb, lab; };
Shade oklab(double L, double C, double h) {                       // OKLCh → sRGB（0〜1）と OKLab
    const double a = C * std::cos(h), b = C * std::sin(h);
    const double l = std::pow(L + 0.3963377774 * a + 0.2158037573 * b, 3.), m = std::pow(L - 0.1055613458 * a - 0.0638541728 * b, 3.), s = std::pow(L - 0.0894841775 * a - 1.2914855480 * b, 3.);
    Shade r{{4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s, -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s}, {L, a, b}};
    for (double& v : r.rgb) v = clip(v, 0, 1), v = v < 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
    return r;
}
void paint(std::vector<uint8_t>& out, int64_t i, const Shade& c) {
    for (int k = 0; k < 3; k++) out[i * 3 + k] = std::nearbyint(c.rgb[k] * 255);
}
// 触れ合う相手と一番違う色を、重いものから順に選ぶ（planet/realms.py の colors の、時代を分けないとき）
std::vector<uint8_t> contrast(const std::vector<Ints>& touch, const std::vector<double>& weight) {
    constexpr int N = 120;
    Shade c[N];
    for (int i = 0; i < N; i++) {
        const double L = std::array{0.54, 0.66, 0.78, 0.86}[i % 4];
        c[i] = oklab(L, L > 0.8 ? 0.10 : L > 0.7 ? 0.13 : 0.145, i / 4 / 30. * 2 * M_PI + L * 7);
    }
    auto far = [&](int a, int b) { return norm(minus(c[a].lab.data(), c[b].lab.data())); };
    std::vector<int> pick(weight.size(), -1);
    std::vector<uint8_t> out(weight.size() * 3);
    double used[N] = {};
    for (int64_t i : np_argsort(weight.size(), [&](int64_t i) { return -weight[i]; })) {
        int k = 0;
        double best = -INFINITY;
        for (int q = 0; q < N; q++) {
            double s = 0.30;
            for (int64_t j : touch[i])
                if (pick[j] >= 0) s = std::min(s, far(pick[j], q));
            if (s -= 0.02 * used[q]; s > best) best = s, k = q;
        }
        for (int q = 0; q < N; q++) {                             // 似た色ばかりにならないように
            const double d = far(k, q) / 0.06;
            used[q] = (used[q] + std::exp(-(d * d))) * 0.97;
        }
        paint(out, i, c[pick[i] = k]);
    }
    return out;
}
std::vector<Ints> partners(std::vector<int64_t>& pair, int64_t n) {       // a×65536+b の並び → a ごとの b
    std::sort(pair.begin(), pair.end());
    pair.erase(std::unique(pair.begin(), pair.end()), pair.end());
    std::vector<Ints> r(n);
    for (int64_t v : pair) r[v / 65536].push_back(v % 65536);
    return r;
}
}

// 宗教の色。起こった順に色あいを離し、分派はもとの教えに近い色にする
std::vector<uint8_t> Chronicle::creed_colors() const {
    std::vector<uint8_t> out(st.faith_count * 3);
    out[0] = 150, out[1] = 146, out[2] = 138;
    std::map<int64_t, std::pair<double, int>> kids;               // もとの教え → 色あい、分派の数
    for (int64_t k = 1; k < st.faith_count; k++) {
        const int64_t r = st.faith_root[k];
        double h, L = 0.66;
        if (r == k) {
            h = 0.5 + 2.39996 * kids.size();
            kids[k] = {h, 0};
        } else {
            const int i = ++kids.at(r).second;
            h = kids[r].first + std::floor(0.22 * (i + 1) / 2) * (i % 2 ? -1 : 1);      // 切り捨てのため、9つめまで色あいは動かない（Python と同じ動きにしてある）
            L = std::array{0.52, 0.78, 0.60, 0.72}[i % 4];
        }
        paint(out, k, oklab(L, 0.125, h));
    }
    return out;
}

// 語族ごとに色あいを決め、となり合う民族は明るさを変える。fam: 民族 → 語族の番号
std::pair<std::vector<uint8_t>, std::vector<uint8_t>> Chronicle::colors(const std::vector<int64_t>& fam, int64_t families) const {
    const int64_t n = st.folk_count;
    Ints now(st.K, -1), pair, fpair;                              // pair: 隣り合ったことのある民族（語族）の組
    std::vector<double> area(n), farea(families);
    const Ints y = years(st.folk_log);
    auto& cell = std::get<0>(st.folk_log.data);
    auto& folk = std::get<1>(st.folk_log.data);
    size_t p = 0;
    for (int64_t t = 0; t < end + 200; t += 200) {
        for (; p < y.size() && y[p] <= t; p++) now[st.back[cell[p]]] = folk[p];
        for (int64_t e : now) area[e]++;
        for (int64_t i = 0; i < st.K * 6; i++) {
            if (st.nb[i] < 0) continue;
            const int64_t a = now[i / 6], b = now[st.nb[i]];
            if (a != b) pair.push_back(a * 65536 + b);
            if (fam[a] != fam[b]) fpair.push_back(fam[a] * 65536 + fam[b]);
        }
    }
    for (int64_t e = 0; e < n; e++) farea[fam[e]] += area[e];
    const auto base = contrast(partners(fpair, families), farea);
    const auto touch = partners(pair, n);
    std::vector<double> hue;                                      // 語族の色あい
    for (int64_t f = 0; f < families; f++) {
        double v[3], m[3];
        for (int k = 0; k < 3; k++) v[k] = base[f * 3 + k] / 255., v[k] = v[k] < 0.04045 ? v[k] / 12.92 : std::pow((v[k] + 0.055) / 1.055, 2.4);
        static const double M[3][3] = {{0.4122214708, 0.5363325363, 0.0514459929}, {0.2119034982, 0.6806995451, 0.1073969566}, {0.0883024619, 0.2817188376, 0.6299787005}};
        for (int k = 0; k < 3; k++) m[k] = std::cbrt(dot3(v, M[k]));
        static const double A[3] = {1.9779984951, -2.4285922050, 0.4505937099}, B[3] = {0.0259040371, 0.4505937099, -0.4766845491};
        hue.push_back(std::atan2(dot3(m, B), dot3(m, A)));
    }
    // 語族の色あいから、民族ごとの色をずらす。12とおり
    std::array<double, 12> dh, L;
    for (int i = 0; i < 12; i++) dh[i] = (i / 4 - 1) * 14 * (M_PI / 180), L[i] = std::array{0.52, 0.62, 0.72, 0.82}[i % 4];
    std::vector<int> pick(n, -1);
    std::vector<uint8_t> out(n * 3);
    for (int64_t e : np_argsort(n, [&](int64_t e) { return -area[e]; })) {
        double s[12];
        std::fill_n(s, 12, 0.3);
        bool near = false;
        for (int64_t o : touch[e])
            if (pick[o] >= 0 && fam[o] == fam[e])
                for (int i = 0; i < 12; i++) {
                    const double d = std::hypot(L[pick[o]] - L[i], 0.13 * (dh[pick[o]] - dh[i]));
                    s[i] = near ? std::min(s[i], d) : d;
                    if (i == 11) near = true;
                }
        int b = 0;
        for (int i = 0; i < 12; i++)
            if (s[i] -= 0.02 * ((i * 7 + e) % 12) / 12; s[i] > s[b]) b = i;
        pick[e] = b;
        paint(out, e, oklab(L[b], 0.115, hue[fam[e]] + dh[b]));
    }
    return {out, base};
}
