#include "language.h"

#include <array>
#include <cmath>
#include <cstring>

#include "num.h"

namespace language {
const Texts CONCEPTS = split("山 川 海 国 都 砦 野 森 砂 氷 湖 島 岸 谷 大 新 古 黒 白 赤 青 日 月 星 神 王 民 水 石 風 北 南 東 西 金 塩 馬 狼 鷲 熊 魚 木 麦 橋 門 "
                             "聖 高 低 長 深 火 雪 沼 平 母 父 狭 甘 苦 遠 静 炎 鉄 銀 花 草 鹿 蛇 霧 雷");
bool vowel(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }

namespace {
constexpr std::string_view VOWELS = "aeiou";
const Texts COMMON = split("p t k m n s r l h y w b d g"), RARE = split("f v z sh ch j ts ny kh th zh"), CODA = split("n r s l k m t");

// ---- 音の変化 ----------------------------------------------------------------
int consonant(const std::string& w, size_t i) {                   // i から始まる子音の長さ。なければ0
    static const Texts two = split("sh ch zh ts ny kh th");
    for (auto& t : two)
        if (!w.compare(i, 2, t)) return 2;
    return i < w.size() && any("ptkmnsrlhywbdgfvzj", {w[i]});
}
bool sound(const std::string& w, size_t i) { return i < w.size() && vowel(w[i]); }      // i が母音か

// 前や後ろの音の条件: "^" 語頭、"$" 語末、"V" 母音、"^V" 語頭か母音の後、"Ci" 子音と i、"!…" 続く字のどれでもない、ほかは、その字のどれか
bool fits(std::string_view want, const std::string& w, size_t i) {       // i: 前の条件では1つ前の字（語頭なら大きな数）、後ろの条件では次の字
    const bool out = i >= w.size();
    if (want.empty()) return true;
    if (want == "^" || want == "$") return out;
    if (want == "V") return sound(w, i);
    if (want == "^V") return out || vowel(w[i]);
    if (want == "Ci") {
        const int n = out ? 0 : consonant(w, i);
        return n && !w.compare(i + n, 1, "i");
    }
    if (want[0] == '!') return out || want.find(w[i], 1) == want.npos;
    return !out && want.find(w[i]) != want.npos;
}
struct Step { const char *from, *to, *before = "", *after = ""; };

std::string swap(const Step& s, const std::string& w) {
    std::string r;
    const size_t n = strlen(s.from);
    for (size_t i = 0; i < w.size();) {
        if (!w.compare(i, n, s.from) && fits(s.before, w, i - 1) && fits(s.after, w, i + n)) r += s.to, i += n;
        else r += w[i++];
    }
    return r;
}
std::string last_vowel(const std::string& w) {                    // 語末の母音が落ちる。母音と n r l s k m t の後だけ
    const size_t n = w.size();
    return n >= 3 && vowel(w[n - 1]) && any("nrlskmt", {w[n - 2]}) && vowel(w[n - 3]) ? w.substr(0, n - 1) : w;
}
std::string add_a(const std::string& w) {
    if (w.empty()) return w;
    return any("ptkbdgszfvj", {w.back()}) || w.ends_with("sh") || w.ends_with("ch") || w.ends_with("th") || w.ends_with("kh") ? w + "a" : w;
}
template <char V> std::string broken(const std::string& w) {      // 語頭の子音の後の i や u が割れて、ai や au に
    const size_t n = consonant(w, 0);
    return w.size() > n && w[n] == V && consonant(w, n + 1) ? w.substr(0, n) + "a" + w.substr(n) : w;
}
std::string second_vowel(const std::string& w) {                  // 第2母音が落ちる
    const int c = consonant(w, 0);
    const size_t i = c + 2;                                       // 第2母音の所
    if (!sound(w, c) || i >= w.size() || !any("rlns", {w[c + 1]}) || !sound(w, i)) return w;
    const int n = consonant(w, i + 1);
    return n && sound(w, i + 1 + n) ? w.substr(0, i) + w.substr(i + 1) : w;
}

struct Rule {
    const char* name;
    std::vector<Step> steps;
    std::string (*other)(const std::string&) = nullptr;           // steps で書けない変化
};
const std::array<Rule, RULES>& rules() {
    static const std::array<Rule, RULES> all = {{
        {"語頭と母音間の p が f に", {{"p", "f", "^V", "V"}}},
        {"母音間の無声音が有声に", {{"p", "b", "V", "V"}, {"t", "d", "V", "V"}, {"k", "g", "V", "V"}}},
        {"k が前舌母音の前で ch に", {{"k", "ch", "", "ie"}}},
        {"t が i の前で ts に", {{"t", "ts", "", "i"}}},
        {"s が i の前で sh に", {{"s", "sh", "", "i"}}},
        {"母音間の b が v に", {{"b", "v", "V", "V"}}},
        {"語頭の s が h に", {{"s", "h", "^", "V"}}},
        {"h が消える", {{"h", "", "!skctz"}}},
        {"k が母音間で h に", {{"k", "h", "V", "V"}}},
        {"g が母音間で消える", {{"g", "", "V", "V"}}},
        {"語末の母音が落ちる", {}, last_vowel},
        {"語末に a がつく", {}, add_a},
        {"e が i に、o が u に上がる", {{"e", "i"}, {"o", "u"}}},
        {"a が o に", {{"a", "o", "", "mnlr"}}},
        {"a が e に", {{"a", "e", "", "Ci"}}},
        {"ai が e に、au が o に", {{"ai", "e"}, {"au", "o"}}},
        {"i が割れて ai に", {}, broken<'i'>},
        {"u が割れて au に", {}, broken<'u'>},
        {"l が r に", {{"l", "r"}}},
        {"r が l に", {{"r", "l"}}},
        {"w が v に", {{"w", "v"}}},
        {"y が j に", {{"y", "j", "!n"}}},
        {"d が z に", {{"d", "z", "V", "V"}}},
        {"d が r に", {{"d", "r", "V", "V"}}},
        {"語末の t が消える", {{"t", "", "", "$"}}},
        {"語末の無声化", {{"b", "p", "", "$"}, {"d", "t", "", "$"}, {"g", "k", "", "$"}, {"z", "s", "", "$"}}},
        {"kh が h に", {{"kh", "h"}}},
        {"k が kh に", {{"k", "kh", "^", "!h"}}},
        {"th が s に", {{"th", "s"}}},
        {"ch が sh に", {{"ch", "sh"}}},
        {"n が子音の前で同化", {{"n", "m", "", "pb"}}},
        {"m が語末で n に", {{"m", "n", "", "$"}}},
        {"第2母音が落ちる", {}, second_vowel},
    }};
    return all;
}
}  // namespace

const char* rule_name(int k) { return rules()[k].name; }

std::string change(int k, const std::string& w) {
    const Rule& r = rules()[k];
    std::string x = w, y;
    for (auto& s : r.steps) x = swap(s, x);
    if (r.other) x = r.other(x);
    for (size_t i = 0; i < x.size(); i++)                         // 同じ母音の続きは1つ、違う母音の続きは2つまで
        if (!(vowel(x[i]) && i && x[i - 1] == x[i])) y += x[i];
    x.clear();
    for (size_t i = 0; i < y.size(); i++)
        if (!(i > 1 && vowel(y[i]) && vowel(y[i - 1]) && vowel(y[i - 2]))) x += y[i];
    x = swap_all(swap_all(x, "yi", "i"), "wu", "u");
    return x.size() > 1 && x.find_first_of(VOWELS) != x.npos ? x : w;
}

// ---- カタカナ ------------------------------------------------------------------
namespace {
// 音の切れ目。' は、同じ母音をのばさない印
Texts sounds_of(const std::string& w) {
    Texts r;
    for (size_t i = 0; i < w.size();) {
        int n = consonant(w, i);
        if (w[i] == '\'' || vowel(w[i])) n = 1;
        if (!w.compare(i, 2, "ng") && !sound(w, i + 2)) n = 2;
        if (any("kghbpmrltdszvf", {w[i]}) && !w.compare(i + 1, 1, "y") && sound(w, i + 2)) n = 2;
        if (n) r.push_back(w.substr(i, n));
        i += n ? n : 1;
    }
    return r;
}
using Row = std::array<const char*, 5>;                           // a e i o u
const std::map<std::string, Row> ROW = {
    {"", {"ア", "エ", "イ", "オ", "ウ"}}, {"k", {"カ", "ケ", "キ", "コ", "ク"}}, {"g", {"ガ", "ゲ", "ギ", "ゴ", "グ"}}, {"s", {"サ", "セ", "シ", "ソ", "ス"}}, {"z", {"ザ", "ゼ", "ジ", "ゾ", "ズ"}},
    {"t", {"タ", "テ", "ティ", "ト", "トゥ"}}, {"d", {"ダ", "デ", "ディ", "ド", "ドゥ"}}, {"n", {"ナ", "ネ", "ニ", "ノ", "ヌ"}}, {"h", {"ハ", "ヘ", "ヒ", "ホ", "フ"}}, {"b", {"バ", "ベ", "ビ", "ボ", "ブ"}},
    {"p", {"パ", "ペ", "ピ", "ポ", "プ"}}, {"m", {"マ", "メ", "ミ", "モ", "ム"}}, {"r", {"ラ", "レ", "リ", "ロ", "ル"}}, {"l", {"ラ", "レ", "リ", "ロ", "ル"}},
    {"y", {"ヤ", "イェ", "イ", "ヨ", "ユ"}}, {"w", {"ワ", "ウェ", "ウィ", "ウォ", "ウ"}}, {"th", {"サ", "セ", "シ", "ソ", "ス"}}, {"kh", {"ハ", "ヘ", "ヒ", "ホ", "フ"}},
    {"f", {"ファ", "フェ", "フィ", "フォ", "フ"}}, {"v", {"ヴァ", "ヴェ", "ヴィ", "ヴォ", "ヴ"}}, {"ts", {"ツァ", "ツェ", "ツィ", "ツォ", "ツ"}}};
const std::map<std::string, const char*> YOON = {{"sh", "シ"}, {"ch", "チ"}, {"j", "ジ"}, {"zh", "ジ"}, {"ny", "ニ"}, {"ky", "キ"}, {"gy", "ギ"}, {"hy", "ヒ"}, {"by", "ビ"}, {"py", "ピ"}, {"my", "ミ"}, {"ry", "リ"}, {"ly", "リ"},
                                                 {"ty", "チ"}, {"dy", "ジ"}, {"sy", "シ"}, {"zy", "ジ"}, {"vy", "ヴィ"}, {"fy", "フィ"}};
// 母音の続かない子音。ここにないものは、ウ段の字
const std::map<std::string, const char*> LONE = {{"n", "ン"}, {"t", "ト"}, {"d", "ド"}, {"m", "ム"}, {"sh", "シュ"}, {"ch", "チ"}, {"j", "ジ"}, {"zh", "ジュ"}, {"ny", "ニ"}, {"ts", "ツ"}, {"th", "ス"},
                                                 {"kh", "フ"}, {"y", "イ"}, {"w", "ウ"}, {"f", "フ"}, {"v", "ヴ"}, {"h", "フ"}};
}  // namespace

std::string kana(const std::string& word) {
    std::string low = word, out;
    for (char& c : low)
        if (c >= 'A' && c <= 'Z') c += 32;
    const Texts t = sounds_of(low);
    for (size_t i = 0; i < t.size(); i++) {
        const std::string &c = t[i], v = i + 1 < t.size() ? t[i + 1] : "";
        if (c == "'") continue;
        if (c == "ng") out += "ン";
        else if (vowel(c[0])) out += !out.empty() && i && t[i - 1] == c ? "ー" : ROW.at("")[VOWELS.find(c)];
        else if (!v.empty() && vowel(v[0])) {
            const size_t k = VOWELS.find(v);
            if (auto y = YOON.find(c); y != YOON.end()) out += std::string(y->second) + Row{"ャ", any("by py my vy fy", c) ? "エ" : "ェ", "", "ョ", "ュ"}[k];
            else out += ROW.at(c)[k];
            i++;
        } else if (c == "m" && any("pbm", v)) out += "ン";
        else if (v == c && !any("nmywh", c) || c + v == "tch" || c + v == "tts" || c + v == "ssh") out += "ッ";
        else {
            auto l = LONE.find(c);
            out += l != LONE.end() ? l->second : ROW.at(c)[4];
        }
    }
    return swap_all(swap_all(out, "ンン", "ン"), "ーー", "ー");
}

// ---- 祖語と枝分かれ -------------------------------------------------------------
struct Sounds {
    Texts cons, vowels, coda;
    std::vector<double> p, pv;                                    // 子音と母音の、出やすさ
    double pc, long2, dip;                                        // 閉じた音節、2音節の語、二重母音の割合

    std::string syllable(Rng& g, bool first) const {
        std::string s = first && g.random() < 0.15 ? "" : cons[g.choice(p)];
        s += vowels[g.choice(pv)];
        if (g.random() < dip && s.back() == 'a') s += g.integers(2) ? "u" : "i";
        else if (g.random() < pc) s += pick(g, coda);
        return s;
    }
    std::string root(Rng& g) const {
        while (true) {
            const int n = g.random() < long2 ? 2 : g.random() < 0.4 ? 1 : 3;
            std::string w;
            for (int i = 0; i < n; i++) w += syllable(g, i == 0);
            if (w.size() > 2 && w.size() < 8) return w;
        }
    }
};

Lang Lang::proto(Rng& g, double age) {
    auto s = std::make_shared<Sounds>();
    for (auto& c : COMMON)
        if (g.random() < 0.85) s->cons.push_back(c);
    const size_t common = s->cons.size();
    for (int64_t i : g.pick(RARE.size(), g.integers(1, 5))) s->cons.push_back(RARE[i]);
    for (size_t i = 0; i < s->cons.size(); i++) s->p.push_back(i < common ? g.gamma(2) : g.gamma(1) * 0.6);
    const double sum = np_sum(s->p);
    for (double& x : s->p) x /= sum;
    s->vowels = {"a", "i", "u"};
    for (auto v : {"e", "o"})
        if (g.random() < 0.75) s->vowels.push_back(v);
    s->pv = g.dirichlet(std::vector<double>(s->vowels.size(), 3.0));
    for (auto& c : CODA)
        if (g.random() < 0.45) s->coda.push_back(c);
    if (s->coda.empty()) s->coda = {"n"};
    s->pc = g.uniform(0.1, 0.45), s->long2 = g.uniform(0.5, 0.85), s->dip = g.uniform(0, 0.12);
    Lang r;
    Set seen;
    for (auto& c : CONCEPTS) {
        std::string w;
        do w = s->root(g);
        while (!seen.insert(w).second);
        r.words[c] = w;
    }
    r.order = g.random() < 0.6, r.age = age;
    for (int i = 0; i < 3; i++) s->root(g);                       // 前に、国・都・民の語尾に使っていた分。乱数の順を変えないために引く
    r.sounds = s;
    return r;
}

Lang Lang::drift(Rng& g, double dt, double when) const {
    const int64_t n = g.poisson(1.6 * dt / 1000);
    Lang r = *this;
    r.rules.clear();
    if (n)
        for (int64_t i : g.pick(RULES, std::min<int64_t>(n, 12))) r.rules.push_back((int)i);
    const double lost = 1 - std::pow(0.86, dt / 1000);
    for (auto& [c, w] : r.words.items)
        if (g.random() < lost) w = sounds->root(g);
    for (int k : r.rules)
        for (auto& [c, w] : r.words.items) w = change(k, w);
    r.order = g.random() > 0.04 * dt / 1000 ? order : 1 - order;
    r.age = when;
    return r;
}
Lang Lang::daughter(Rng& g, double when) const { return drift(g, std::max(age - when, 0.0), when); }
Lang Lang::modern(Rng& g) const {
    Lang r = drift(g, age, 0);
    r.age = age;
    return r;
}
}
