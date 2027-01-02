#include "nouns.h"

#include <algorithm>

#include "data.h"
#include "num.h"

namespace nouns {
const Texts COMPASS = split("東:ひがし 西:にし 南:みなみ 北:きた 北東:ほくとう 南東:なんとう 南西:なんせい 北西:ほくせい 中央:ちゅうおう");      // 同じ名の国が同時にあるときは、番号ではなく、都の方角を付ける

namespace {
const std::map<std::string, Texts> TOWN = {{"港", split("港:みなと 浜:はま 浦:うら 岬:みさき 津:つ")}, {"川", split("橋:ばし 川原:がわら 瀬:せ 渡し:わたし")}, {"山", split("峠:とうげ 坂:ざか 谷:だに 山:やま")}, {"野", split("原:はら 野:の 台:だい ヶ丘:がおか")}};
const Texts ANY = split("町:まち 村:むら 城:じょう 市場:いちば 本町:ほんまち 宿:じゅく");
const Texts GROWN = {"", "京:きょう", "城:じょう", "府:ふ"};      // 都になった町は、「村」「町」などの代わりにこれを付ける（前のものほど優先）
const Texts SIDE = split("北:きた 南:みなみ 東:ひがし 西:にし 上:かみ 下:しも 大:おお 小:こ");
const Texts LOOK = split("赤い:あかい 青い:あおい 白い:しろい 黒い:くろい 黄色い:きいろい 丸い:まるい 踊る:おどる 歌う:うたう 笑う:わらう 眠れる:ねむれる 空飛ぶ:そらとぶ 光る:ひかる 幻の:まぼろしの 伝説の:でんせつの 七色の:なないろの");
const Texts REALM = split("原:はら 野:の 台:だい ヶ丘:がおか 島:じま 山:やま 川:がわ 谷:だに 浜:はま 里:さと 森:もり 沢:さわ");      // 国の名にする語が足りないとき
// 前にあった国の名を受けつぐときに付ける語。「第3」は「第3帝国」になるので使わない。続きは第5から第9まで。その先は飾りの語を付ける
const Texts BEFORE = split("新:しん 後:ご 帰ってきた:かえってきた 元祖:がんそ 本家:ほんけ 続:ぞく"), AFTER = split("第5 第6 第7 第8 第9");

Word cut(const std::string& w) {
    const size_t i = w.find(':');
    return i == w.npos ? Word{w, ""} : Word{w.substr(0, i), w.substr(i + 1)};
}
// 名の前と後ろに「語:よみ」を付ける。よみは、もとの語に漢字があるときだけ持つ
Name put(Name n, const std::string& a = "", const std::string& b = "") {
    const Word x = cut(a), y = cut(b);
    if (!n.yomi.empty()) n.yomi = (x.yomi.empty() ? x.text : x.yomi) + n.yomi + (y.yomi.empty() ? y.text : y.yomi);
    n.text = x.text + n.text + y.text;
    return n;
}
// 使われていない名になるまで、飾りの語を付けかえる
Name other(Rng& g, const Name& n, const Has& used, int tries = 60) {
    Name x;
    for (int i = 0; i < tries; i++) {
        x = put(n, pick(g, g.random() < 0.6 ? SIDE : LOOK));
        if (i > tries / 2) x = put(x, pick(g, SIDE));
        if (!used(x.text) && !avoid().count(x.text)) break;
    }
    return x;
}
Name noun(const Tongue& t, Rng& g, double near = 0.6) {
    auto& w = pick(g, g.random() < near ? *t.near : *t.wide);
    return {w.text, w.yomi, "", "", "", "", t.id};
}
}  // namespace

const Dict<std::string, Kinds>& table() {
    static const Dict<std::string, Kinds> all = [] {
        Dict<std::string, Kinds> r;
        for (auto file : {"nouns.txt", "japan.txt"}) {
            Kinds* big = nullptr;
            for (auto& line : split(data_file(file), "\r\n")) {
                if (line[0] == '[') big = &r[line.substr(1, line.size() - 2)];
                else if (line[0] != '#') {
                    const size_t i = line.find(": ");
                    for (auto& w : split(line.substr(i + 2))) (*big)[line.substr(0, i)].push_back(cut(w));
                }
            }
        }
        return r;
    }();
    return all;
}
const Set& avoid() {
    static const Set all = [] {
        Set r = names::AVOID;
        for (auto& [k, v] : table().find(PLACE)->items)
            for (auto& w : v) r.erase(w.text);
        return r;
    }();
    return all;
}
std::string say(const std::string& kind, const std::string& text) {
    const std::string who = std::string("{C}") + PEOPLE;
    return kind == "離反" ? "{B}で" + who + "が反乱し、{A}が離反" : kind == "独立" ? "{B}で" + who + "が反乱し、{A}が独立" : swap_all(text, "{C}人", who);
}

std::pair<tongues::Table, std::map<int64_t, std::string>> assign(const tongues::Tree& tree, const tongues::Table& tongues, const std::vector<double>& speak, uint64_t seed) {
    const auto& T = table();
    Rng g({seed, 31});
    std::map<int64_t, std::vector<int64_t>> fams;                 // 語族 → 言語。話し手を足す順も、Python と同じにする
    for (auto& [k, t] : tongues.items) fams[tree.root[k]].push_back(k);
    std::map<int64_t, double> many;
    std::vector<int64_t> order;
    for (auto& [r, ks] : fams) {
        order.push_back(r);
        for (int64_t k : ks) many[r] += speak[k];
    }
    std::stable_sort(order.begin(), order.end(), [&](int64_t a, int64_t b) { return many[a] > many[b]; });
    Dict<std::string, int64_t> size;
    Texts bigs, head;
    for (auto& [b, kinds] : T.items) {
        bigs.push_back(b);
        for (auto& [s, v] : kinds.items) size[b] += v.size();
    }
    for (int64_t i : g.permutation(bigs.size())) head.push_back(bigs[i]);
    Texts rich;                                                   // 国の多い、大きな3つの語族には、語の多い大分類を当てる。1つは必ず日本の地名
    for (auto& b : head)
        if (rich.size() < 2 && size[b] >= 90 && b != PLACE) rich.push_back(b);
    rich.insert(rich.begin() + g.integers(3), PLACE);
    for (auto& b : head)
        if (std::find(rich.begin(), rich.end(), b) == rich.end()) rich.push_back(b);
    Dict<std::string, int64_t> left = size;
    std::map<int64_t, std::string> big, family;
    for (size_t i = 0; i < order.size(); i++) {                   // 話し手の多い語族から1つずつ。なくなったら、語の残りが多い大分類を分け合う
        const int64_t r = order[i];
        if (i < rich.size()) big[r] = family[r] = rich[i];
        else big[r] = std::max_element(left.items.begin(), left.items.end(), [](auto& a, auto& b) { return a.second < b.second; })->first;
        left[big[r]] -= fams[r].size();
    }
    using Kind = std::pair<std::string, std::string>;
    std::map<Kind, tongues::Nouns> pool;                         // 小分類の語を、でたらめな順に並べたもの
    std::map<Kind, std::vector<Word>> free;                       // まだ言語の名に使っていない語
    for (auto& [b, kinds] : T.items)
        for (auto& [s, v] : kinds.items) {
            auto w = std::make_shared<std::vector<Word>>();
            for (int64_t j : g.permutation(v.size())) w->push_back(v[j]);
            pool[{b, s}] = w, free[{b, s}] = *w;
        }
    std::map<int64_t, std::string> kin;                           // 言語 → 小分類。近い言語どうしは同じ小分類にする
    for (int64_t r : order) {
        std::map<int64_t, std::vector<int64_t>> path;
        for (int64_t k : fams[r]) {
            for (int64_t q = k; q >= 0; q = tree.par[q]) path[k].push_back(q);
            std::reverse(path[k].begin(), path[k].end());
        }
        auto ks = fams[r];
        std::stable_sort(ks.begin(), ks.end(), [&](int64_t a, int64_t b) { return path[a] < path[b]; });
        const Kinds& kinds = *T.find(big[r]);
        Texts subs;
        for (int64_t i : g.permutation(kinds.size())) subs.push_back(kinds.items[i].first);
        for (size_t i = 0; i < ks.size(); i++) {
            size_t j = 0;
            int64_t sum = kinds.find(subs[0])->size();
            while (j + 1 < subs.size() && (double)sum / size[big[r]] < (i + 0.5) / ks.size()) sum += kinds.find(subs[++j])->size();
            kin[ks[i]] = subs[j];
        }
    }
    std::map<int64_t, std::string> royal;                         // 語族 → 人名に使う大分類
    for (int64_t r : order) {
        Texts q;
        for (auto& b : bigs)
            if (b != big[r] && b != PLACE) q.push_back(b);
        royal[r] = pick(g, q);
    }
    std::map<std::string, tongues::Nouns> wide, more;             // 大分類の語の全部。wide では、旧国名と都道府県名は数が少ないので、選ばれやすくする
    for (auto& [b, kinds] : T.items) {
        auto w = std::make_shared<std::vector<Word>>(), m = std::make_shared<std::vector<Word>>();
        for (auto& [s, v] : kinds.items) {
            auto& p = *pool[{b, s}];
            m->insert(m->end(), p.begin(), p.end());
            for (int i = s == "旧国名" || s == "都道府県名" ? 4 : 1; i--;) w->insert(w->end(), p.begin(), p.end());
        }
        wide[b] = w, more[b] = m;
    }
    std::vector<int64_t> ids;
    for (auto& [k, t] : tongues.items) ids.push_back(k);
    std::sort(ids.begin(), ids.end());
    std::stable_sort(ids.begin(), ids.end(), [&](int64_t a, int64_t b) { return speak[a] > speak[b]; });
    tongues::Table out;
    Set taken;
    for (int64_t k : ids) {                                       // 飾りのない語は、話し手の多い言語から
        const int64_t r = tree.root[k];
        const std::string b = big[r];
        const Kinds& kinds = *T.find(b);
        Tongue t;
        t.id = k, t.family = b, t.kind = "一般名詞", t.sub = kin[k];
        std::vector<Word>* q = &free[{b, t.sub}];
        for (size_t i = 0; q->empty() && i < kinds.size(); i++)
            if (auto& f = free[{b, kinds.items[i].first}]; !f.empty()) q = &f, t.sub = kinds.items[i].first;
        Name n{"", "", "", "", "", "", k};
        if (q->empty()) {
            const Word& w = pick(g, *pool[{b, t.sub}]);
            n.text = w.text, n.yomi = w.yomi;
            n = other(g, n, in(taken));
        } else
            n.text = q->back().text, n.yomi = q->back().yomi, q->pop_back();
        taken.insert(n.text);
        t.name = n.text + "語", t.noun = {n.text, n.yomi};
        t.near = pool[{b, t.sub}], t.wide = wide[b];
        const std::string& c = royal[r];
        t.names = pool[{c, pick(g, T.find(c)->items).first}], t.more = more[c];
        out[k] = std::move(t);
    }
    return {std::move(out), std::move(family)};
}

// ---- 名前 --------------------------------------------------------------------
Name NounNamer::folk(const Tongue& t, Rng& g, const Has& used) {
    Name n{t.noun.text, t.noun.yomi, "", "", "", "", t.id};
    for (int i = 0; i < 60 && used(n.text); i++) n = i < 59 ? noun(t, g, 0.8) : other(g, noun(t, g, 0.8), used);
    n.mean = t.sub + "の民";
    return n;
}

Name NounNamer::town(const Tongue& t, Rng& g, const std::string& kind, const Has& used) {
    Name n;
    for (int i = 0; i < 20; i++) {
        n = noun(t, g);
        if (g.random() > (t.family == PLACE ? 0.7 : 0.2)) {       // 日本の地名は、そのまま町の名にすることが多い
            const Name w = n;
            const std::string b = pick(g, g.random() < 0.55 ? TOWN.at(kind) : ANY);
            n = put(w, "", b);
            if (b != "城:じょう" && std::find(ANY.begin(), ANY.end(), b) != ANY.end()) stem[n.text] = w;
        }
        if (!used(n.text) && !avoid().count(n.text)) return n;
    }
    return other(g, n, used);
}

// 町の名 n から「村」「町」などを取った名。都になった町と、人の多い町に使う
Name NounNamer::grown(const Name& n, const Has& used) {
    auto w = stem.find(n.text);
    if (w == stem.end()) return n;
    Name r = w->second;                                           // どれも使われていれば、同じ名の町ができてもよい
    for (auto& b : GROWN)
        if (Name x = put(w->second, "", b); !used(x.text) && !avoid().count(x.text)) {
            r = x;
            break;
        }
    r.lang = n.lang;
    return r;
}

Name NounNamer::feature(const Tongue& t, Rng& g, const std::string&, const Has& used) {
    Name n;
    for (int i = 0; i < 20; i++) {
        n = noun(t, g);
        if (!used(n.text)) return n;
    }
    return other(g, n, used);
}

// 国の名。民族の名、都の名、ほかの名詞のどれか。民族の名は、自分の民族のものしか使わない
Name NounNamer::land(const Tongue& t, Rng& g, const names::Founding& f) {
    const std::string own = f.folk ? f.folk->text : "";
    const auto famous = [](const std::string& x) { return avoid().count(x) || names::FAMOUS.count(x); };
    const auto busy = [&](const Name& n) { return f.used(n.text) || f.living(n.text) || famous(n.text) || f.folks(n.text) && n.text != own; };
    if (!f.kin.empty() && g.random() < 0.5)                       // 昔の国の権威を借りる
        for (auto& n : f.kin) {
            std::optional<Name> x;
            const auto use = [&](const Name& q, bool ok) { if (!x && ok) x = q; };
            if (auto s = f.side.find(n.text); s != f.side.end()) {      // 方角の名は、前に使った国が滅びて100年たてば、また使える。番号は、国が順に続いたときだけ付ける
                for (auto& a : s->second)
                    if (const Name q = put(n, a); !f.living(q.text) && !f.folks(q.text) && !famous(q.text)) use(q, true);
            } else {
                const Name second = put(n, "", "第2:だいに");
                use(second, !busy(second));
                for (auto& a : BEFORE) { const Name q = put(n, a); use(q, !busy(q)); }
                for (auto& a : AFTER) { const Name q = put(n, "", a); use(q, !busy(q)); }
            }
            if (x) {
                x->mean = "昔の" + n.text + "を継ぐ国";
                return *x;
            }
        }
    Name n;
    for (int i = 0; i < 12; i++) {
        const double r = g.random();
        if (r < 0.45 && f.folk) n = *f.folk, n.mean = "";
        else if (r < 0.65 && f.town) n = *f.town, n.mean = "都の名";
        else n = noun(t, g);
        if (i > 5 && n.text != own) {                             // 語が足りなければ、土地を表す語を付ける
            n = noun(t, g);
            n = put(n, "", pick(g, REALM));
        }
        if (!busy(n)) return n;
    }
    return other(g, n, [&](const std::string& x) { return f.used(x) || f.living(x) || f.folks(x); }, 400);
}

std::pair<std::string, std::string> NounNamer::person(const Tongue& t, Rng& g, bool) {
    auto& w = pick(g, g.random() < 0.6 ? *t.names : *t.more);
    yomi[w.text] = w.yomi;
    return {w.text, ""};
}
Name NounNamer::keep(const Name& n, const Tongue& t) {
    Name r = n;
    r.lang = t.id;
    return r;
}
}
