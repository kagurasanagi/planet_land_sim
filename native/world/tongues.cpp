#include "tongues.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

#include "data.h"
#include "json.h"
#include "num.h"

using language::kana;

namespace tongues {
const std::map<std::string, std::string> ADJ = {{"大", "大きな"}, {"新", "新しい"}, {"古", "古い"}, {"黒", "黒い"}, {"白", "白い"}, {"赤", "赤い"}, {"青", "青い"}, {"聖", "聖なる"}, {"高", "高い"}, {"低", "低い"}, {"長", "長い"}, {"深", "深い"},
                                                {"平", "平らな"}, {"狭", "狭い"}, {"甘", "甘い"}, {"苦", "苦い"}, {"遠", "遠い"}, {"静", "静かな"}, {"良", "良い"}, {"強", "強い"}};
std::string gloss(const std::string& c) {
    static const std::map<std::string, std::string> noun = {{"日", "太陽"}, {"民", "人々"}, {"天", "空"}, {"三", "三つ"}, {"七", "七つ"}, {"砂", "砂地"}, {"都", "町"}};
    auto i = noun.find(c);
    return i == noun.end() ? c : i->second;
}
std::string of(const std::string& c) {
    auto i = ADJ.find(c);
    return i == ADJ.end() ? gloss(c) + "の" : i->second;
}

std::string Tongue::pick(Rng& g, const Texts& cs) const {
    Texts has;
    for (auto& c : cs)
        if (words.has(c)) has.push_back(c);
    return has.empty() ? words.items[g.integers(words.size())].first : ::pick(g, has);
}

// ---- 系統樹 --------------------------------------------------------------------
Tree::Tree(std::vector<int64_t> p, std::vector<double> a) : par(std::move(p)), root(par.size()), age(std::move(a)) {
    for (size_t k = 0; k < par.size(); k++)
        for (root[k] = k; par[root[k]] >= 0;) root[k] = par[root[k]];
}
std::vector<std::pair<int64_t, double>> Tree::line(int64_t k) const {
    std::vector<std::pair<int64_t, double>> r;
    for (double t = 0; k >= 0; k = par[k]) r.push_back({k, t}), t = std::max(t, age[k]);
    return r;
}
double Tree::split(int64_t a, int64_t b) const {
    const auto A = line(a);
    for (auto& [k, t] : line(b))
        for (auto& [q, s] : A)
            if (q == k) return std::max(t, s);
    return std::numeric_limits<double>::infinity();
}

namespace {
const Texts MUST = split("日本 シナ・チベット 朝鮮 ドラヴィダ");       // 必ず出す語族
// 話し手の多い語族は、ここでも大きくなりやすくする。前の4つは MUST
const Texts KNOWN = split("日本 シナ・チベット 朝鮮 ドラヴィダ 印欧 アフロ・アジア テュルク オーストロネシア ニジェール・コンゴ タイ・カダイ オーストロアジア モンゴル ウラル マヤ ケチュア ツングース");
const std::map<std::string, double> AGE = {{"日本", 2200}, {"朝鮮", 1500}, {"シナ・チベット", 7200}, {"ドラヴィダ", 4500}, {"印欧", 6500}, {"アフロ・アジア", 9000}, {"オーストロネシア", 5200}, {"ニジェール・コンゴ", 7500}, {"テュルク", 2100},
                                          {"ウラル", 4500}, {"タイ・カダイ", 3500}, {"オーストロアジア", 6000}, {"モンゴル", 900}, {"ツングース", 2000}, {"マヤ", 4000}, {"ユト・アステカ", 5000}, {"北東コーカサス", 6000}};
// 飾る語の順。形容詞も名詞も後ろの言語と、名詞だけが前の言語。書いていない言語は、どちらも前
const Set AFTER = set_of("ラテン語 イタリア語 フランス語 スペイン語 ポルトガル語 カタルーニャ語 ルーマニア語 アイルランド語 ウェールズ語 ブルトン語 アルバニア語 アラビア語 ヘブライ語 ハウサ語 ベルベル語 スワヒリ語 ズールー語 ヨルバ語 "
                         "タイ語 シャン語 チワン語 スイ語 ベトナム語 クメール語 ワ語 チュウォン語 インドネシア語 ジャワ語 マダガスカル語 ハワイ語 マオリ語 トンガ語 ラパヌイ語 ロトゥマ語 タキア語 グアラニー語 モン語 ペルシア語 クルド語 イラクゥ語 シュメール語 エラム語"),
          MIXED = set_of("チベット語 ビルマ語 マナン語 バスク語 ナバホ語 ツォツィル語 ケクチ語 アヴァル語 ラク語 アブハズ語 アディゲ語 ヌビア語 カヌリ語");
const Set MAIN = set_of("日本語 中国語 韓国語 タミル語 チベット語 テルグ語 ヒンディー語 英語 ロシア語 アラビア語 スワヒリ語 インドネシア語 トルコ語");      // 手書きの主な言語

struct Earth {                                                    // 実在の言語
    std::string family;
    Texts branch;
    language::Words words;
    std::map<std::string, std::string> kanji;
};
struct Data {
    Dict<std::string, Earth> langs;
    Dict<std::string, Style> styles;
};
std::pair<std::string, std::string> halves(const std::string& s, char by, bool last = false) {      // by の前と後ろ。by がなければ、last なら全部が後ろ
    size_t i = last ? s.rfind(by) : s.find(by);
    if (i == s.npos) return last ? std::pair{std::string(), s} : std::pair{s, std::string()};
    return {s.substr(0, i), s.substr(i + 1)};
}

const Data& load() {
    static const Data data = [] {
        Data d;
        const Json all = Json::parse(std::string(data_file("words.json")));
        for (auto& [name, v] : all.obj) {
            const auto& words = v.find("words")->obj;
            if (words.empty()) continue;
            Earth& e = d.langs[name];
            e.family = v.find("family")->s, e.branch = split(v.find("branch")->s, "/");
            for (auto& [c, w] : words) e.words[c] = w.s;
        }
        Earth* cur = nullptr;
        bool han = false;
        for (auto& line : split(data_file("hand.txt"), "\r\n")) {
            if (line[0] == '#') continue;
            if (line[0] == '[') {                                 // [言語|語族|枝|漢字]
                auto [name, rest] = halves(line.substr(1, line.size() - 2), '|');
                auto [family, more] = halves(rest, '|');
                auto [branch, how] = halves(more, '|');
                cur = &(d.langs[name] = {family, split(branch, "/"), {}, {}});
                han = how.find("漢字") != how.npos;
                continue;
            }
            for (auto& t : split(line)) {
                auto [c, w] = halves(t, '=');
                auto [k, sound] = halves(w, ':', true);
                cur->words[c] = sound;
                if (han) cur->kanji[c] = k.empty() ? c : k;
            }
        }
        Style* s = nullptr;
        for (auto& line : split(data_file("names.txt"), "\r\n")) {
            if (line[0] == '#') continue;
            if (line[0] == '[') {
                s = &d.styles[line.substr(1, line.size() - 2)];
                continue;
            }
            auto [key, v] = halves(line, '=');
            if (key == "都" || key == "国") {
                for (auto& t : split(v)) {
                    auto [h, r] = halves(t, ':', true);
                    const bool front = r.size() > 1 && r.back() == '-';
                    if (std::string w = without(r, '-'); !w.empty()) (key == "都" ? s->city : s->land).push_back({w, h, front});
                }
            } else if (key == "女")
                s->women = split(v);
            else if (key == "男") {
                Texts* now = &s->men;
                for (auto& t : split(v)) {
                    auto [k, x] = halves(t, ':');
                    Texts* to = k == "前" ? &s->pre : k == "後" ? &s->post : k == "姓" ? &s->sur : k == "名" ? &s->given : nullptr;
                    if (to && t.size() > k.size()) now = to;
                    now->push_back(to && t.size() > k.size() ? x : t);
                }
            }
        }
        return d;
    }();
    return data;
}

// 音の変化を dt 年ぶん掛ける
language::Words drift(Rng& g, const language::Words& words, double dt, std::vector<int>& rules) {
    const int64_t n = std::min<int64_t>(g.poisson(1.0 * dt / 1000), 12);
    language::Words r = words;
    if (!n) return r;
    for (int64_t k : g.pick(language::RULES, n)) rules.push_back((int)k);
    for (auto& [c, w] : r.items) {
        w = without(w, '\'');
        for (int k : rules) w = language::change(k, w);
    }
    return r;
}

// もとの言語から見た方角。近い順に3つ
Texts direct(const std::map<int64_t, std::array<double, 3>>& pos, int64_t k, int64_t near) {
    auto a = pos.find(near), b = pos.find(k);
    if (a == pos.end() || b == pos.end()) return {};
    const auto &p = a->second, &q = b->second;
    double e[3] = {-p[1], p[0], 0}, d[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]};
    const double len = std::sqrt(dot3(e, e)) + 1e-9;
    for (double& x : e) x /= len;
    const double n[3] = {p[1] * e[2] - p[2] * e[1], p[2] * e[0] - p[0] * e[2], p[0] * e[1] - p[1] * e[0]};
    const double turn = std::atan2(dot3(d, n), dot3(d, e)) * (180 / M_PI);
    const std::pair<const char*, double> way[] = {{"東", 0}, {"北東", 45}, {"北", 90}, {"北西", 135}, {"西", 180}, {"南西", -135}, {"南", -90}, {"南東", -45}};
    Texts r;
    for (int64_t i : np_argsort(8, [&](int64_t i) {
             double x = std::fmod(way[i].second - turn + 180, 360);
             return std::abs((x < 0 ? x + 360 : x) - 180) + 12 * (length(way[i].first) > 1);
         })) r.push_back(way[i].first);
    r.resize(3);
    return r;
}

// 名の付け方。書いていない言語は、同じ語族の一番近い言語から人名だけを借りる
Style style_of(const std::string& v, const Earth& d, const Data& D) {
    if (auto* s = D.styles.find(v)) return *s;
    int best = 0;
    const Style* s = nullptr;
    for (auto& [k, x] : D.styles.items)
        if (auto* l = D.langs.find(k); l && l->family == d.family) {
            int n = 1;
            for (size_t i = 0; i < std::min(l->branch.size(), d.branch.size()); i++) n += l->branch[i] == d.branch[i];
            if (n > best) best = n, s = &x;
        }
    Style r;
    if (best >= 2) r.men = s->men, r.women = s->women;
    return r;
}

// 語族の中の席決め: 惑星の言語どうしの分かれた古さと、地球の枝分かれの深さが合うように入れ替える。戻り値: ks と同じ順の、実在の言語
Texts seats(const Tree& T, const std::vector<int64_t>& ks, const Texts& names, const Data& data, Rng& g) {
    const size_t n = ks.size(), m = names.size();
    std::vector<double> D(n * n), E(m * m), gap(n * n);
    for (size_t i = 0; i < n * n; i++) D[i] = i / n == i % n ? 0 : T.split(ks[i / n], ks[i % n]);
    const double most = std::max(*std::max_element(D.begin(), D.end()), 1.0);
    for (double& x : D) x /= most;
    for (size_t i = 0; i < m * m; i++) {
        const Texts &a = data.langs.find(names[i / m])->branch, &b = data.langs.find(names[i % m])->branch;
        size_t same = 0;
        while (same < std::min(a.size(), b.size()) && a[same] == b[same]) same++;
        E[i] = i / m == i % m ? 0 : same == 0 ? 1.0 : same == 1 ? 0.55 : 0.3;
    }
    // はじめの席: 手書きの主な言語を、人の多い所へ
    std::vector<int64_t> big, rest, p;
    for (size_t i = 0; i < m; i++) (MAIN.count(names[i]) ? big : rest).push_back(i);
    const auto order = [&](const std::vector<int64_t>& v) {
        std::vector<int64_t> r;
        for (int64_t i : g.permutation(v.size())) r.push_back(v[i]);
        return r;
    };
    rest = order(rest);
    p = big.size() > 1 ? order(big) : big;
    p.insert(p.end(), rest.begin(), rest.end());
    auto cost = [&] {
        for (size_t i = 0; i < n * n; i++) gap[i] = std::abs(D[i] - E[p[i / n] * m + p[i % n]]);
        return np_sum(gap);
    };
    double c = cost();
    for (size_t k = 0; k < (m > 2 ? 60 * m : 0); k++) {
        const size_t i = g.integers(n), j = g.integers(m);
        if (i == j || (j >= n && MAIN.count(names[p[i]]))) continue;      // 主な言語は、席を失わない
        std::swap(p[i], p[j]);
        const double d = cost();
        if (d <= c) c = d;
        else std::swap(p[i], p[j]);
    }
    Texts r;
    for (size_t i = 0; i < n; i++) r.push_back(names[p[i]]);
    return r;
}

std::string trimmed(std::string s) {                              // 先頭の ン、ッ、ー を除く
    while (any("ンッー", head(s))) s.erase(0, head(s).size());
    return s;
}
// 自分たちの言葉で付けた、言語の名
std::string own_name(const Tongue& x, Rng& g, const Set& taken) {
    static const Texts of_us = split("民 日 山 川 海 狼 鷲 馬 星 石 風 森 神 熊 鹿 火 月 平 高 人 良"), folk = {"人", "民"};
    std::string nm;
    for (int i = 0; i < 40; i++) {
        std::string w = without(*x.words.find(x.pick(g, of_us)), '\'');
        if (w.size() < 5 || g.random() < 0.3) w += without(*x.words.find(x.pick(g, folk)), '\'');
        const std::string nine = w.substr(0, 9);
        nm = kana(!nine.empty() && language::vowel(nine.back()) ? nine : w.substr(0, 10));
        const size_t n = length(nm);
        if (n >= 2 && n <= 6 && !any("ンッー", head(nm)) && !taken.count(nm + "語")) return nm;
    }
    nm = head(trimmed(nm), 6);
    return nm.empty() ? "ナ" : nm;
}

// 地球の語族が足りない小さな語族: 音の体系から作る
void fiction(const Tree& T, const std::vector<int64_t>& ks, Table& out, Rng& g, Set& taken) {
    std::map<int64_t, language::Lang> made;
    std::function<language::Lang&(int64_t)> build = [&](int64_t k) -> language::Lang& {
        if (auto i = made.find(k); i != made.end()) return i->second;
        language::Lang l = T.par[k] < 0 ? language::Lang::proto(g, std::max(T.age[k], 1.0)) : build(T.par[k]).daughter(g, T.age[k]);
        return made[k] = std::move(l);
    };
    std::string family;
    for (int64_t k : ks) {
        language::Lang& l = build(k);
        l.age = std::max(T.age[k], 1.0);
        Tongue x;
        x.id = k, x.kind = "架空", x.words = l.modern(g).words, x.order = {l.order, l.order};
        const std::string name = own_name(x, g, taken);
        x.name = name + "語";
        taken.insert(x.name);
        if (family.empty()) family = name;
        x.family = family;
        out[k] = std::move(x);
    }
}
}  // namespace

// 最短の増加路をくり返し探す方法（Crouse 2016）。同じ費用の組が2つ以上あるときに選ぶ組も、SciPy の linear_sum_assignment と同じになるように、調べる順をそろえてある
std::vector<std::pair<int64_t, int64_t>> match(const std::vector<double>& cost, int64_t n, int64_t m) {
    const bool flip = m < n;
    const int64_t R = std::min(n, m), C = std::max(n, m);
    const auto at = [&](int64_t i, int64_t j) { return flip ? cost[j * m + i] : cost[i * m + j]; };
    const double INF = std::numeric_limits<double>::infinity();
    std::vector<double> u(R), v(C), dist(C);
    std::vector<int64_t> col(R, -1), row(C, -1), up(C, -1), left(C);
    for (int64_t now = 0; now < R; now++) {
        std::vector<char> SR(R), SC(C);
        std::fill(dist.begin(), dist.end(), INF);
        int64_t many = C, i = now, sink = -1;
        for (int64_t k = 0; k < C; k++) left[k] = C - k - 1;
        double low = 0;
        while (sink < 0) {
            int64_t best = -1;
            double least = INF;
            SR[i] = 1;
            for (int64_t k = 0; k < many; k++) {
                const int64_t j = left[k];
                const double r = low + at(i, j) - u[i] - v[j];
                if (r < dist[j]) up[j] = i, dist[j] = r;
                if (dist[j] < least || (dist[j] == least && row[j] < 0)) least = dist[j], best = k;
            }
            low = least;
            if (best < 0) throw std::runtime_error("割り当てができません");
            const int64_t j = left[best];
            if (row[j] < 0) sink = j; else i = row[j];
            SC[j] = 1;
            left[best] = left[--many];
        }
        u[now] += low;
        for (int64_t k = 0; k < R; k++)
            if (SR[k] && k != now) u[k] += low - dist[col[k]];
        for (int64_t j = 0; j < C; j++)
            if (SC[j]) v[j] -= low - dist[j];
        for (int64_t j = sink, k = -1; k != now;) k = up[j], row[j] = k, std::swap(col[k], j);
    }
    std::vector<std::pair<int64_t, int64_t>> r;
    for (int64_t k = 0; k < R; k++) r.push_back(flip ? std::pair{col[k], k} : std::pair{k, col[k]});
    std::sort(r.begin(), r.end());
    return r;
}

Assigned assign(Tree tree, const std::vector<int64_t>& folk_tongue, const std::vector<double>& folk_pop, const std::map<int64_t, std::array<double, 3>>& pos, uint64_t seed) {
    Assigned A{std::move(tree), {}, {}};
    const Tree& T = A.tree;
    const Data& data = load();
    std::vector<double> pop(T.par.size());
    for (size_t e = 0; e < folk_tongue.size(); e++) pop[folk_tongue[e]] += folk_pop[e];
    Rng rng({seed, 11});
    std::map<int64_t, std::vector<int64_t>> fams;                 // 根 → その語族の言語（番号の順）
    for (int64_t k : std::set<int64_t>(folk_tongue.begin(), folk_tongue.end())) fams[T.root[k]].push_back(k);
    std::vector<int64_t> roots;
    std::map<int64_t, double> speak;
    for (auto& [r, ks] : fams) {
        std::vector<double> q;
        for (int64_t k : ks) q.push_back(pop[k]);
        roots.push_back(r), speak[r] = np_sum(q);
    }
    std::stable_sort(roots.begin(), roots.end(), [&](int64_t a, int64_t b) { return speak[a] > speak[b]; });
    std::map<std::string, Texts> earth;
    for (auto& [name, d] : data.langs.items) earth[d.family].push_back(name);
    Texts ef;                                                     // 言語の多い順。UTF-8 の順は、Python の文字列の順と同じ
    for (auto& [f, names] : earth) ef.push_back(f);
    std::stable_sort(ef.begin(), ef.end(), [&](auto& a, auto& b) { return earth[a].size() > earth[b].size(); });
    // 語族どうしの組: 言語の数と古さが近いほど良い。必ず出す語族は、上位12の中
    std::vector<double> cost(roots.size() * ef.size());
    for (size_t i = 0; i < roots.size(); i++) {
        int live = 0;
        for (int64_t k : fams[roots[i]]) live += pop[k] > 0;
        for (size_t j = 0; j < ef.size(); j++) {
            const std::string& f = ef[j];
            const auto age = AGE.find(f);
            const size_t known = std::find(KNOWN.begin(), KNOWN.end(), f) - KNOWN.begin();
            const bool must = known < MUST.size();
            double& c = cost[i * ef.size() + j];
            c = std::abs(std::log2(1 + live / 4.0) - std::log2(1.0 + earth[f].size())) + 0.5 * std::abs(std::log2(std::max(T.age[roots[i]], 500.0) / (age == AGE.end() ? 5000 : age->second)));
            if (must && i >= 12) c += 100;
            if (!must && i >= ef.size()) c += 5;                  // 小さい語族より、大きい語族を先に
            if (known < KNOWN.size()) c -= 3 * must + (2.2 - 0.02 * known) * std::max(1 - i / 24.0, 0.0);
        }
    }
    for (double& c : cost) c += rng.gumbel(0, 0.35);
    for (auto [i, j] : match(cost, roots.size(), ef.size())) A.family[roots[i]] = ef[j];
    Set taken;
    for (auto& [name, d] : data.langs.items) taken.insert(name);
    for (int64_t r : roots) {
        Rng g({seed, 12, (uint64_t)r});
        std::vector<int64_t> ks = fams[r];
        std::stable_sort(ks.begin(), ks.end(), [&](int64_t a, int64_t b) { return pop[a] > pop[b]; });
        if (!A.family.count(r)) {
            fiction(T, ks, A.tongues, g, taken);
            continue;
        }
        const Texts& names = earth[A.family[r]];
        const std::vector<int64_t> first(ks.begin(), ks.begin() + std::min(ks.size(), names.size()));
        const Texts seat = seats(T, first, names, data, g);
        for (size_t i = 0; i < first.size(); i++) {
            const Earth& d = *data.langs.find(seat[i]);
            Tongue x;
            x.id = first[i], x.name = x.seat = seat[i], x.family = d.family, x.words = d.words, x.kanji = d.kanji, x.style = style_of(seat[i], d, data);
            x.order = {!AFTER.count(seat[i]) && !MIXED.count(seat[i]), !AFTER.count(seat[i])};
            A.tongues[x.id] = std::move(x);
        }
        for (int64_t k : ks) {
            if (A.tongues.has(k)) continue;
            int64_t near = -1;
            double t = 0;
            for (int64_t q : first)
                if (double s = T.split(k, q); near < 0 || s < t || (s == t && q < near)) near = q, t = s;
            const Tongue& o = *A.tongues.find(near);
            Rng h({seed, 13, (uint64_t)k});
            Tongue x = o;
            std::vector<int> rules;
            x.id = k, x.name = "", x.kind = "派生", x.words = drift(h, o.words, pop[k] > 0 ? 2 * t : t, rules);
            for (int q : rules) x.rules.push_back(language::rule_name(q));
            std::sort(rules.begin(), rules.end());                // 語尾には、表の順に掛ける
            for (auto* v : {&x.style.city, &x.style.land})
                for (auto& e : *v)
                    for (int q : rules) e.sound = language::change(q, e.sound);
            const auto up = T.line(near);
            const bool above = std::any_of(up.begin(), up.end(), [&](auto& q) { return q.first == k; });
            if (above || t < 1400) {
                Texts heads = direct(pos, k, near);
                if (above && pop[k] <= 0) heads.insert(heads.begin(), "古代");
                for (auto& p : heads)
                    if (x.name.empty() && !taken.count(p + o.seat)) x.name = p + o.seat;
            }
            if (x.name.empty()) x.name = own_name(x, h, taken) + "語";
            taken.insert(x.name);
            A.tongues[k] = std::move(x);
        }
    }
    return A;
}
}
