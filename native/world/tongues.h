// 惑星の言語に、地球の実在の言語を割り当てる（planet/tongues.py）
//
//   1. 惑星の語族に、地球の語族を割り当てる。日本・シナ・チベット・朝鮮・ドラヴィダは、必ず人の多い語族の中に入れる
//   2. 語族の中では、分かれた古さが合うように、実在の言語の席を決める
//   3. 席のない言語は、一番近い席の言語から、規則的な音の変化で作る（分かれて間もなければ「東タミル語」、古ければ自分たちの言葉で付けた名）
//   4. 地球の語族が足りない小さな語族は、架空の言語にする
// 単語は native/data/words.json（公開の語彙データから作ったもの。出典は tools/make_words.py）と、hand.txt（手書き）。
// 都市や国の名の語尾と人名は names.txt（手書き。記憶で書いたもので、資料とは照らし合わせていない）。
#pragma once
#include <array>
#include <map>
#include <memory>

#include "language.h"

namespace tongues {
struct Ending {                                                   // 都市や国の名の語尾
    std::string sound, kanji;
    bool front = false;                                           // 前に付く
};
struct Style {                                                    // 都市や国の名の語尾と、人名
    std::vector<Ending> city, land;
    Texts men, women, pre, post, sur, given;                      // 男、女、2字の名の前と後ろ、姓、名
};
struct Word { std::string text, yomi; };                          // 表記と、よみ（漢字がなければ空）
using Nouns = std::shared_ptr<const std::vector<Word>>;

struct Tongue {                                                   // 惑星の言語1つ
    int64_t id = 0;
    std::string name, family;
    language::Words words;                                        // 概念 → 単語（ローマ字）
    std::map<std::string, std::string> kanji;                     // 概念 → 漢字（漢字を書く言語だけ）
    std::array<int, 2> order{1, 1};                               // 形容詞、名詞が、前に来るか
    Style style;
    std::string seat, kind = "実在";                              // もとにした実在の言語、実在・派生・架空・一般名詞
    Texts rules;                                                  // もとの言語からの音変化
    // 日本語の一般名詞から名を付けるとき（nouns.cpp）: 言語の名、小分類、小分類の語、大分類の語、人名の小分類と大分類の語
    Word noun;
    std::string sub;
    Nouns near, wide, names, more;

    std::string pick(Rng& g, const Texts& cs) const;              // 概念の一覧から、単語のあるものを1つ選ぶ
};
using Table = Dict<int64_t, Tongue>;                              // 言語の節 → 言語

extern const std::map<std::string, std::string> ADJ;              // 大 → 大きな
std::string gloss(const std::string& c);                          // 概念の、日本語での言い方
std::string of(const std::string& c);                             // 飾る語としての言い方。大 → 大きな、狼 → 狼の

struct Tree {                                                     // 言語の系統樹
    std::vector<int64_t> par, root;                               // 親（なければ -1）、根
    std::vector<double> age;                                      // 分かれた年代（年前）
    Tree() = default;
    Tree(std::vector<int64_t> par, std::vector<double> age);
    std::vector<std::pair<int64_t, double>> line(int64_t k) const;       // k から根までの (節, そこへ入った年代)
    double split(int64_t a, int64_t b) const;                     // a と b が分かれた年代（年前）。別の語族なら無限大。親から子が分かれた後も、親は続く
};

struct Assigned {
    Tree tree;
    Table tongues;
    std::map<int64_t, std::string> family;                        // 惑星の語族（根の節） → 地球の語族
};
// folk_tongue, folk_pop: 民族ごとの言語と、最後の人口（消えた民族は0）。pos: 節 → 話される場所の中心（単位ベクトル。方角の名に使う）
Assigned assign(Tree tree, const std::vector<int64_t>& folk_tongue, const std::vector<double>& folk_pop, const std::map<int64_t, std::array<double, 3>>& pos, uint64_t seed);

// 費用の合計が一番小さい、行と列の組（行の番号の順）。n×m の費用を、行ごとに並べて渡す
std::vector<std::pair<int64_t, int64_t>> match(const std::vector<double>& cost, int64_t n, int64_t m);
}
