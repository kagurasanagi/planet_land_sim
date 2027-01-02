#include "names.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using language::kana;
using language::vowel;
using tongues::gloss;
using tongues::of;

namespace names {
const Set AVOID = set_of(R"(長江 黄河 漢江 淮河 黒海 紅海 黄海 青海 北海 東海 南海 死海 白海 大江 珠江 渭河 洛河 黒竜江 太湖 青湖 泰山 黄山 天山 長白山 白頭山 富士山 台湾 海南 ニホン ニッポン ヤマト エド キョウト ナラ オオサカ ナガサキ トウキョウ ナゴヤ フクオカ ヒロシマ カマクラ アヅチ チョソン ハングク シッラ シラ ペクチェ コグリョ コリョ パレ カヤ ソウル ピョンヤン プサン ケソン キョンジュ
チョングオ ペキン ベイジン ナンキン ナンジン トンキン シーアン チャンアン ルオヤン シャンハイ テンシン ホンコン タイペイ チベット ラサ タミルナードゥ チェンナイ マドゥライ タンジャーヴール ケーララ マイスール バーラト インド デリー ムンバイ コルカタ マガダ
ベトナム ハノイ フエ サイゴン タイ アユタヤ スコータイ バンコク カンボジア アンコール ビルマ パガン ラオス シャム スマトラ ジャワ マジャパヒト ジャカルタ マラッカ ペルシア イラン テヘラン バグダード バビロン ウル ウルク ニネヴェ アッシュール アッカド
エジプト テーベ メンフィス カイロ メッカ メディナ ダマスカス エルサレム イスラエル ユダ アテナイ スパルタ トロイ コリントス マケドニア ローマ カルタゴ コンスタンティノポリス イスタンブル アンカラ フランス パリ イギリス イングランド ロンドン ブリテン スコットランド アイルランド ドイツ ベルリン
プロイセン オーストリア ウィーン スペイン マドリード ポルトガル リスボン イタリア ヴェネツィア ジェノヴァ ナポリ シチリア ロシア モスクワ モスクヴァ キエフ キーウ ノヴゴロド ポーランド ワルシャワ プラハ ハンガリー ブダペスト マジャル デンマーク スウェーデン ノルウェー フィンランド スオミ
モンゴル カラコルム サマルカンド ブハラ ガーナ マリ ソンガイ トンブクトゥ エチオピア アクスム ズールー ジンバブエ ハワイ ホノルル アオテアロア トンガ メキシコ テノチティトラン アステカ マヤ インカ クスコ タワンティンスーヨ
北京 南京 東京 西京 中京 西安 長安 洛陽 広州 香港 上海 天津 大連 瀋陽 平壌 漢城 開城 慶州 日本 大和 中国 中華 高麗 百済 新羅 朝鮮 大韓 渤海 琉球 首里 江戸 京都 大阪 奈良 長崎 長野 高知 高松 山口 石川 福島 広島 鹿児島 千葉 岡山 富山 秋田 青森 岩手 宮城 山形 茨城 埼玉 神奈川 新潟
福井 山梨 岐阜 静岡 愛知 三重 滋賀 兵庫 和歌山 鳥取 島根 徳島 香川 愛媛 佐賀 熊本 大分 宮崎 沖縄 江南 江北 江東 江西 山東 山西 河南 河北 湖南 湖北 海南 青海 雲南 金沢 金陵 成都 杭州 蘇州 台湾 台北 大都 上都)");
const Set SECTS = set_of("シャマン マニ イエス シク ブッダ ムハンマド モーセ アブラハム イブラヒム イブラーヒーム シャンカラ シャンカラン マルティン ヤン ヨハン ジャン アリー アリ ハサン ハサニ ウマル イスマイル ザイド ドナトゥス アリウス ラーマ ラーマン クリシュナン ムスタファ ルカ マルコ マッテオ トマ トマス ペドロ ピエトロ ペトル ペトロ ペタル ペーテル シモナス サイモン ゴーヴィンダン ヴィシュヌミトラ シヴァン シヴァ シヴァッパ バサヴァ ムルガン ソロモン ダウィト ダヴィト ダウダ ダウディ イェンゲ カオダイ ユースフ ユスフ ムーサー ムサ トゥパ テンジン ツォンカパ");
const Set FAMOUS = set_of("カエサル アウグストゥス ナポレオン クレオパトラ アレクサンドロス ダレイオス キュロス アショーカ アクバル チンギス テムジン フビライ クビライ サラディン スレイマン メフメト シャルルマーニュ ヴラド ネロ");
const std::map<std::string, double> STAY = {{"大河", 1.3}, {"川", -0.3}, {"湖", 0.8}, {"海", 0.8}, {"洋", 0.8}, {"山脈", -0.8}, {"大都市", 0.3}, {"町", -2.8}};
const Texts TEMPLE = split("太宗 高宗 世宗 仁宗 成宗 宣宗 明宗 景宗 文宗 武宗 孝宗 英宗 順宗 徳宗 穆宗 恵宗 定宗 光宗 顕宗 靖宗 粛宗 睿宗 毅宗 神宗 哲宗 理宗 度宗 憲宗 玄宗 昭宗 康宗 元宗 章宗 熙宗");

namespace {
using Words = std::map<std::string, Texts>;
// 飾りに使う語: 地形ごとの好み
const Words MODS = {{"山", split("白 黒 高 雪 神 赤 鷲 雷 銀 聖 炎 大 天 鉄 石")}, {"砂", split("赤 金 火 塩 静 苦 長 大 風 日")}, {"海", split("青 深 大 風 静 霧 塩 北 南 東 西 遠")}, {"川", split("大 長 母 青 黒 甘 聖 深 金 白 強")},
                    {"湖", split("青 静 深 月 塩 聖 魚 天 鳥")}, {"氷", split("白 雪 静 北 遠 風")}, {"森", split("深 黒 古 青 霧 大 熊 狼 鹿")}, {"沼", split("黒 霧 深 魚 蛇 静 鳥")}, {"国", split("大 東 西 南 北 日 高 遠 新 古 神 金 良 強")},
                    {"島", split("遠 火 鷲 花 青 静 三 七 鳥 石")}, {"野", split("大 風 馬 草 平 金 長 日")}};
const Words SITE = {{"港", split("海 塩 魚 風 白 青 鳥 星")}, {"川", split("水 大 甘 魚 橋 草 長 母")}, {"山", split("石 鷲 雪 高 鉄 銀 金 熊 雷")}, {"野", split("麦 花 馬 草 平 風 鹿 日")}};
const Words HEAD = {{"港", split("岸 門 海")}, {"川", split("川 橋 水")}, {"山", split("山 谷 石")}, {"野", split("野 村 森")}};
const Texts ANY = split("大 新 新 古 黒 白 赤 青 日 月 星 神 王 石 風 北 南 東 西 金 塩 馬 狼 鷲 聖 高 花 三 七 天 良 木 人 強 牛 根 剣 家"), PLACE = split("都 村 家");
// 日本語などでは、後ろに「山脈」「川」が付くので、主な語を重ねない
const std::map<std::string, std::vector<std::pair<const char*, const char*>>> JTAIL = {
    {"山", {{"根", "ne"}, {"尾", "o"}, {"嶺", "mine"}}}, {"川", {{"瀬", "se"}, {"沢", "sawa"}, {"田", "ta"}, {"野", "no"}}}, {"湖", {{"沢", "sawa"}, {"江", "e"}}}, {"海", {{"波", "nami"}, {"津", "tsu"}}}, {"島", {{"崎", "saki"}, {"津", "tsu"}}},
    {"砂", {{"原", "hara"}, {"野", "no"}}}, {"氷", {{"原", "hara"}, {"野", "no"}}}, {"森", {{"木", "ki"}, {"野", "no"}}}, {"沼", {{"田", "ta"}, {"江", "e"}}}, {"野", {{"野", "no"}, {"原", "hara"}}}, {"国", {{"津", "tsu"}, {"原", "hara"}}}};
const std::map<std::string, const char*> STATE = {{"中国語", "jou"}, {"広東語", "jau"}, {"韓国語", "ju"}};       // 大陸の名に付ける「州」の音
// 漢字の名の終わりの字が、後ろに付ける語と重なるもの
const std::map<std::string, const char*> SAME = {{"川", "川河江水"}, {"湖", "湖沢"}, {"塩湖", "湖沢"}, {"海", "海"}, {"湾", "海湾"}, {"島", "島"}, {"山脈", "山"}, {"山", "山"}, {"大森林", "森林"}, {"平原", "原"}, {"砂漠", "砂沙"}};

// 2つの語をつなぐ。日本語の連濁、韓国語の有声化を入れる
std::string join(const Tongue& t, std::string a, std::string b, Rng& g) {
    const auto soften = [&b](std::initializer_list<std::pair<const char*, const char*>> v) {
        for (auto [from, to] : v)
            if (b.starts_with(from)) {
                b.replace(0, strlen(from), to);
                return;
            }
    };
    if (t.family == "日本" && !b.empty() && b.find_first_of("bdgzj") == b.npos) {
        size_t i = a.size();                                      // 前の語の最後の音節が濁っていれば、濁らせない
        while (i && vowel(a[i - 1])) i--;
        if (!(i && i < a.size() && any("bdgzj", {a[i - 1]})) && g.random() < 0.5) soften({{"sh", "j"}, {"ts", "z"}, {"ch", "j"}, {"k", "g"}, {"s", "z"}, {"t", "d"}, {"h", "b"}});
    }
    if (t.family == "朝鮮" && !a.empty() && (any("aeiounml", {a.back()}) || a.ends_with("ng"))) soften({{"ch", "j"}, {"k", "g"}, {"t", "d"}, {"p", "b"}});
    if (a.empty() || b.empty() || !vowel(a.back()) || !vowel(b[0])) return a + b;
    if (a.back() == b[0] && t.kind != "架空") return t.family == "日本" ? a + "'" + b : a + b.substr(1);
    if (t.family != "日本" && t.family != "シナ・チベット" && a.size() >= 4) a.pop_back();      // 母音が並ぶ所は、間を詰める
    return a + b;
}

// 長い語を、音の切れ目（3音節まで）で縮める
std::string brief(const std::string& w, size_t n = 7) {
    if (w.size() <= n) return w;
    size_t end = 0;
    for (int k = 0; k < 3; k++) {
        size_t i = end;
        while (i < w.size() && !vowel(w[i])) i++;
        if (i == w.size()) break;
        while (i < w.size() && vowel(w[i])) i++;
        end = i;
    }
    if (end && end < w.size() && any("nmrls", {w[end]}) && !(end + 1 < w.size() && vowel(w[end + 1]))) end++;
    return w.substr(0, end >= 3 ? end : n);
}

// 飾る語 a と主な語 b から名前を作る。front: 飾る語が前に来るか
struct Parts { std::string mod, head, a, b; bool front = true; std::string ka, kb, mean; };
Name make(const Tongue& t, const Parts& p, Rng& g) {
    const std::string a = brief(p.a), b = brief(p.b), w = p.front ? join(t, a, b, g) : join(t, b, a, g), yomi = kana(w);
    const bool han = !p.ka.empty() && !p.kb.empty();
    return {han ? p.front ? p.ka + p.kb : p.kb + p.ka : yomi, han ? yomi : "", p.mean, w, p.mod, p.head, t.id};
}
const std::string& word(const Tongue& t, const std::string& c) { return *t.words.find(c); }
std::string han(const Tongue& t, const std::string& c) {
    auto i = t.kanji.find(c);
    return i == t.kanji.end() ? "" : i->second;
}
// 飾る語だけの名
Name alone(const Tongue& t, const std::string& mod, Rng& g) {
    auto adj = tongues::ADJ.find(mod);
    return make(t, {mod, "", word(t, mod), "", true, "", "", adj == tongues::ADJ.end() ? gloss(mod) : adj->second}, g);
}
// 決まった語尾（-プラム、-ブルク、マディーナト- など）を付ける
Name ended(const Tongue& t, const std::string& mod, const std::vector<tongues::Ending>& ends, const std::string& noun, Rng& g) {
    auto& e = pick(g, ends);
    return make(t, {mod, noun, word(t, mod), e.sound, !e.front, han(t, mod), e.kanji, of(mod) + gloss(noun)}, g);
}

bool good(const Name& n, size_t most = 8) {
    const std::string& y = n.yomi.empty() ? n.text : n.yomi;
    const size_t k = length(y);
    return k >= 2 && k <= most && !any("ンッー", head(y)) && !AVOID.count(n.text) && !AVOID.count(y);
}
// 条件に合う名前が出るまで引き直す
Name fit(const std::function<Name()>& make, const Has& used, size_t most = 8) {
    std::optional<Name> best;
    const auto rank = [&](const Name& n) { return std::pair(used(n.text), length(n.yomi.empty() ? n.text : n.yomi)); };
    Name n;
    for (int i = 0; i < 40; i++) {
        n = make();
        if (good(n, most) && !used(n.text)) return n;
        if (!AVOID.count(n.text) && !AVOID.count(n.yomi) && (!best || rank(n) < rank(*best))) best = n;
    }
    return best ? *best : n;
}
}  // namespace

std::string label(const Name& n, const std::string& suffix) {
    const std::string &t = n.text, last = tail(t);
    if (n.head.empty() && length(t) > 1 && t.ends_with(suffix)) return t;       // 白川＋川 → 白川
    auto s = SAME.find(suffix);
    if (!n.yomi.empty() && !n.head.empty() && s != SAME.end() && any(s->second, last))      // 一般名詞の名（主な語がない）は、そのまま後ろに付ける
        return any("川湖海島山湾", suffix) ? t : t.substr(0, t.size() - last.size()) + suffix;
    return t + suffix;
}
std::string number(int n) {
    static const char* const dig[] = {"〇", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
    return n < 10 ? dig[n] : std::string(n < 20 ? "" : dig[n / 10]) + "十" + (n % 10 ? dig[n % 10] : "");
}

Rng Namer::rng(std::initializer_list<int64_t> k) const {
    std::vector<uint64_t> v = {seed_, 21};
    for (int64_t x : k) v.push_back(x + 1);
    return Rng(v);
}

Name Namer::compound(const Tongue& t, const std::string& mod, const std::string& head, Rng& g) {
    if (auto j = JTAIL.find(head); t.family == "日本" && j != JTAIL.end() && g.random() < 0.8) {
        auto [k, r] = pick(g, j->second);
        return make(t, {mod, head, word(t, mod), r, true, han(t, mod), k, of(mod) + gloss(head)}, g);
    }
    if (auto s = STATE.find(t.seat); head == "国" && s != STATE.end())          // 大陸の名: 〇州
        return make(t, {mod, head, word(t, mod), s->second, true, han(t, mod), "州", of(mod) + "土地"}, g);
    return make(t, {mod, head, word(t, mod), word(t, head), t.order[tongues::ADJ.count(mod) ? 0 : 1] > 0, han(t, mod), han(t, head), of(mod) + gloss(head)}, g);
}

// ---- 町と地形 -------------------------------------------------------------------
Name Namer::town(const Tongue& t, Rng& g, const std::string& kind, const Has& used) {
    return fit([&] {
        const std::string mod = t.pick(g, g.random() < 0.4 ? SITE.at(kind) : ANY);
        const double r = g.random();
        if (!t.style.city.empty() && r < 0.72) return ended(t, mod, t.style.city, "都", g);
        if (r >= 0.93 && word(t, mod).size() >= 4) return alone(t, mod, g);
        const std::string head = t.pick(g, g.random() < 0.6 ? HEAD.at(kind) : PLACE);
        return compound(t, mod, head, g);
    }, used);
}
Name Namer::feature(const Tongue& t, Rng& g, const std::string& head, const Has& used) {
    return fit([&] {
        const std::string mod = t.pick(g, MODS.at(head)), h = t.pick(g, {head});
        return g.random() < 0.3 && word(t, mod).size() > 3 && t.kanji.empty() ? alone(t, mod, g) : compound(t, mod, h, g);
    }, used);
}

// ---- 民族と国 -------------------------------------------------------------------
Name Namer::folk(const Tongue& t, Rng& g, const Has& used) {
    static const Texts kind = split("民 日 山 川 海 狼 鷲 馬 星 石 風 森 神 熊 鹿 火 月 平 高 良 野 剣 北 南 東 西 花 根"), men = {"人", "民"};
    return fit([&] {
        const std::string mod = t.pick(g, kind), w = word(t, mod), mean = mod == "民" ? "人々" : of(mod) + "人々";
        if (w.size() < 5 || g.random() < 0.25)
            if (const std::string h = t.pick(g, men); h != mod) return make(t, {mod, h, w, word(t, h), t.order[1] > 0, "", "", mean}, g);
        return make(t, {mod, "", w, "", true, "", "", mean}, g);
    }, used, 7);
}

Name Namer::land(const Tongue& t, Rng& g, const Founding& f) {
    static const Texts add = split("東 西 南 北 大 高 新 古 平 白 金 天 良"), country = {"国"}, heads = split("国 野 山");
    const auto& ends = t.style.land;
    const Name n = fit([&]() -> Name {
        const double r = g.random();
        if (!t.kanji.empty() && !ends.empty() && t.family != "日本") {          // 漢字1字の国名
            const tongues::Ending e = pick(g, ends);
            const Name one{e.kanji, kana(e.sound), "", e.sound, "", "", t.id};
            if (!f.used(e.kanji) && r < 0.85) return one;
            const std::string m = t.pick(g, add);                 // 2字の国名: 方角や形容の字か、もう1つの国の字
            std::string p = word(t, m), q = han(t, m);
            if (r < 0.5) {
                auto& x = pick(g, ends);
                p = x.sound, q = x.kanji;
            }
            return q == e.kanji ? one : Name{q + e.kanji, kana(join(t, p, e.sound, g)), "", p + e.sound, "", "", t.id};
        }
        if (r < 0.45 && f.folk && t.kanji.empty() && (!ends.empty() || t.words.has("国"))) {
            std::string a = f.folk->roman;
            if (a.size() > 5 && vowel(a.back())) a.pop_back();
            const std::string mean = f.folk->text + "人の国";
            if (ends.empty()) return make(t, {"", "", a, word(t, t.pick(g, country)), t.order[1] > 0, "", "", mean}, g);
            auto& e = pick(g, ends);
            return make(t, {"", "", a, e.sound, !e.front, "", "", mean}, g);
        }
        if (r < 0.70 && f.town) {
            Name x = *f.town;
            if (!x.mean.empty()) x.mean += "（都の名）";
            return x;
        }
        const std::string mod = t.pick(g, MODS.at("国"));
        if (!ends.empty()) return ended(t, mod, ends, "国", g);
        const std::string head = t.pick(g, heads);
        return compound(t, mod, head, g);
    }, f.used);
    if (!f.used(n.text)) return n;
    if (f.town && !f.used(f.town->text)) {
        Name x = *f.town;
        x.mean += "（都の名）";
        return x;
    }
    Texts one, two = {n.text};                                    // 前にあった国の名を受けつぐ
    for (auto& p : split("新 北 南 東 西 後 上 下 奥")) one.push_back(p + n.text);
    two.insert(two.end(), one.begin(), one.end());
    for (auto& p : split("東 西 南 北"))
        for (int i : {0, 5, 6, 7, 8}) two.push_back(p + one[i]);
    for (auto [block, list] : {std::pair{&f.used, &one}, std::pair{&f.living, &two}})      // 使い切ったら、滅びた国の名をそのまま使う
        for (auto& x : *list) {
            const std::string first = head(x);
            if ((*block)(x) || FAMOUS.count(x) || AVOID.count(x) || first == head(x.substr(first.size()))) continue;
            Name r = n;
            r.text = x;
            return r;
        }
    return n;
}

// ---- 人と宗教 -------------------------------------------------------------------
std::pair<std::string, std::string> Namer::person(const Tongue& t, Rng& g, bool woman) {
    static const Texts he = split("狼 鷲 熊 鉄 石 日 星 雷 火 剣 良 強 馬 天 風 神"), she = split("月 花 星 銀 鳥 雪 甘 静 良 水"), ends = split("人 王 強 良 大 父");
    const tongues::Style& S = t.style;
    if (woman && !S.women.empty()) {
        const std::string x = pick(g, S.women);
        if (S.sur.empty()) return {x, ""};
        const std::string k = pick(g, S.sur);
        return {k + x, k};
    }
    if (!S.pre.empty()) {
        const std::string a = pick(g, S.pre);
        return {a + pick(g, S.post), ""};
    }
    if (!S.sur.empty()) {
        const std::string k = pick(g, S.sur);
        return {k + pick(g, S.given), k};
    }
    if (!S.men.empty() && g.random() < 0.35 + 0.05 * S.men.size()) return {pick(g, S.men), ""};
    std::string k;
    for (int i = 0; i < 20; i++) {                                // 名簿のない言葉では、強いものや吉いものの名を付ける
        std::string w = brief(word(t, t.pick(g, woman ? she : he)), 6);
        if (w.size() < 4 || g.random() < 0.3) {
            const std::string b = brief(word(t, t.pick(g, ends)), 4);
            w = join(t, w, b, g);
        }
        k = kana(w);
        const size_t n = length(k);
        if (n >= 2 && n <= 6 && !any("ンッー", head(k)) && !FAMOUS.count(k)) return {k, ""};
    }
    while (any("ンッー", head(k))) k.erase(0, head(k).size());
    return {head(k, 6), ""};
}
std::pair<std::string, std::string> Namer::faith(const Tongue& t, Rng& g, bool branch) {
    std::string x, k;
    for (int i = 0; i < 60; i++) {
        auto [all, s] = person(t, g);
        x = all, k = x.substr(s.size());
        if (!SECTS.count(k) && !FAMOUS.count(k) && !faiths_.count(k) && length(k) > 1) break;
    }
    faiths_.insert(k);
    return {k + (branch ? "派" : "教"), x};
}

// ---- 言葉が替わった時 ------------------------------------------------------------
namespace {
// w の i から、2字で1つの子音が始まるか。ng は、別に調べる
bool two(const std::string& w, size_t i) {
    static const Texts all = split("sh ch zh ts ny kh th");
    return std::any_of(all.begin(), all.end(), [&](auto& t) { return !w.compare(i, 2, t); });
}
// w の中の子音のうち、次の字が ok に合うものを集める。2字の子音で合わなければ、1字の子音として調べる
template <class F> void gather(const std::string& w, bool ng, Set& to, F ok) {
    for (size_t i = 0; i < w.size();) {
        const auto next = [&](size_t k) { return ok(k < w.size() ? w[k] : '|'); };
        const int n = (two(w, i) || ng && !w.compare(i, 2, "ng")) && next(i + 2) ? 2 : any("bcdfghjklmnprstvwyz", {w[i]}) && next(i + 1) ? 1 : 0;
        if (n) to.insert(w.substr(i, n));
        i += n ? n : 1;
    }
}
}

std::string Namer::adapt(const std::string& w, const Tongue& t) {
    auto [at, fresh] = sounds_.try_emplace(t.id);
    Sounds& s = at->second;
    if (fresh) {
        s.end = {"n"};
        for (auto& [c, x] : t.words.items) {
            gather(x, false, s.start, vowel);
            gather(x, true, s.end, [](char c) { return !any("aeiouhy", {c}); });
            for (char v : x)
                if (vowel(v)) s.vowels += v;
        }
    }
    static const Words near = {{"f", {"h", "p"}}, {"v", {"b", "w"}}, {"z", {"j", "s"}}, {"sh", {"s"}}, {"ch", {"t", "s"}}, {"ts", {"ch", "s"}}, {"l", {"r"}}, {"r", {"l"}}, {"th", {"t", "s"}}, {"kh", {"k", "h"}}, {"zh", {"j", "z"}}, {"b", {"p"}}, {"p", {"b"}},
                               {"d", {"t", "r"}}, {"g", {"k"}}, {"k", {"g"}}, {"j", {"z", "ch", "d"}}, {"ny", {"n"}}, {"w", {"b", "v"}}, {"t", {"d"}}, {"s", {"sh", "h"}}, {"m", {"n"}}, {"n", {"m"}}, {"ng", {"n"}}};
    const auto find = [&](const std::string& c, const Set& ok) -> std::string {      // c に一番近い、この言葉にある音
        Texts line = {c};
        for (size_t i = 0; i < line.size(); i++) {
            if (ok.count(line[i])) return line[i];
            if (auto q = near.find(line[i]); q != near.end())
                for (auto& x : q->second)
                    if (std::find(line.begin(), line.end(), x) == line.end()) line.push_back(x);
        }
        return "";
    };
    const std::string v = without(w, '\'');
    Texts tok;
    for (size_t i = 0; i < v.size();) {
        const int n = two(v, i) || !v.compare(i, 2, "ng") && !(i + 2 < v.size() && vowel(v[i + 2])) ? 2 : v[i] >= 'a' && v[i] <= 'z';
        if (n) tok.push_back(v.substr(i, n));
        i += n ? n : 1;
    }
    std::string out, r;
    for (size_t i = 0; i < tok.size(); i++) {
        const std::string& c = tok[i];
        if (vowel(c[0])) out += any(s.vowels, c) ? c : c == "e" ? "i" : c == "o" ? "u" : "a";
        else if (i + 1 < tok.size() && vowel(tok[i + 1][0])) out += find(c, s.start);
        else if (const std::string x = c == "n" || c == "m" || c == "ng" || s.end.count(c) ? find(c, s.end) : ""; !x.empty()) out += x;
        else if (const std::string y = find(c, s.start); !y.empty()) out += y + (y == "t" || y == "d" ? "o" : "u");
    }
    for (size_t i = 0; i < out.size(); i++)                       // 同じ母音の続きは、2つまで
        if (!(i > 1 && vowel(out[i]) && out[i - 1] == out[i] && out[i - 2] == out[i])) r += out[i];
    return r.size() > 2 && std::any_of(r.begin(), r.end(), vowel) ? r : w;
}

Name Namer::keep(const Name& n, const Tongue& to) {
    Name r = n;
    r.lang = to.id;
    if (n.lang == to.id || !to.seat.empty() && to.seat == t.find(n.lang)->seat) return r;      // 近い姉妹の言葉どうしなら、文字も音もほぼそのまま
    r.roman = adapt(n.roman, to), r.text = kana(r.roman), r.yomi = "";
    return r;
}
std::optional<Name> Namer::translate(const Name& n, const Tongue& t, Rng& g) {
    if (t.words.has(n.mod) && t.words.has(n.head)) return compound(t, n.mod, n.head, g);
    return {};
}

std::vector<Past> Namer::history(const std::vector<Spoken>& line, const Make& make, double stay, Rng& g) {
    std::vector<Past> out = {{line[0].y, make(*t.find(line[0].lang), g), 0}};
    for (size_t i = 1; i < line.size(); i++) {
        auto& [y, l, rep, wri] = line[i];
        const Tongue& to = *t.find(l);
        const Name n = out.back().n;
        if (l == n.lang) continue;
        const bool close = !to.seat.empty() && to.seat == t.find(n.lang)->seat;
        Name q;
        int how = 1;
        if (close || g.random() < 1 / (1 + std::exp(-(stay + 5 * wri - rep)))) q = keep(n, to);
        else {
            std::optional<Name> x;
            if (g.random() < 0.12) x = translate(n, to, g);
            how = x && good(*x, 9) ? 2 : 3;
            q = how == 2 ? *x : make(to, g);
        }
        if (q.text != n.text) out.push_back({y, q, how});
        else out.back().n = q;
    }
    return out;
}
}
