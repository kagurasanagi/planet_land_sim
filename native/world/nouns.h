// 名前づけの別の方式: 日本語の一般名詞から、民族・国・町・地形・君主・宗教の名を作る（初期設定の naming = 1。planet/nouns.py）
//
// 表は native/data/nouns.txt（手書き）と japan.txt（日本の旧国名・都道府県名・市区町村名。大分類の1つ「日本の地名」になる）。
// 語族に大分類（食べ物、日用品、…）、言語に小分類（和食、文房具、…）を割り当てる。君主の名は、国の名とは別の大分類から選ぶ。歯ブラシ帝国で、コロッケが即位する。
// 名前は歴史の計算の後で付けるので、どちらの方式でも、同じ惑星の同じ歴史になる。
#pragma once
#include "names.h"

namespace nouns {
using names::Name;
using tongues::Tongue;
using tongues::Word;

constexpr const char* PLACE = "日本の地名";                       // この大分類は、君主の名には使わない
constexpr const char* PEOPLE = "民族";                            // 民族の名の後ろに付ける語（ふつうの方式では「人」）
extern const Texts COMPASS;                                       // 「東:ひがし」などの方角と、最後に「中央」
using Kinds = Dict<std::string, std::vector<Word>>;               // 小分類 → 語
const Dict<std::string, Kinds>& table();                          // 大分類 → 小分類 → 語
const Set& avoid();                                               // この方式で使わない名。日本の地名は使ってよい

// 言語ごとに、名のもとにする語を割り当てる。戻り値: 言語と、語族（根の節） → 大分類の名
std::pair<tongues::Table, std::map<int64_t, std::string>> assign(const tongues::Tree& tree, const tongues::Table& tongues, const std::vector<double>& speak, uint64_t seed);
std::string say(const std::string& kind, const std::string& text);       // 出来事の文を、この方式の言い方にする

class NounNamer : public names::Namer {
public:
    using Namer::Namer;
    std::map<std::string, std::string> yomi;                      // 人名に使った語の読み
    std::map<std::string, Name> stem;                             // 「村」「町」などの付いた町の名 → 付ける前の名

    Name town(const Tongue& t, Rng& g, const std::string& kind, const Has& used) override;
    Name grown(const Name& n, const Has& used) override;
    Name feature(const Tongue& t, Rng& g, const std::string& head, const Has& used) override;
    Name folk(const Tongue& t, Rng& g, const Has& used) override;
    Name land(const Tongue& t, Rng& g, const names::Founding& f) override;
    std::pair<std::string, std::string> person(const Tongue& t, Rng& g, bool woman = false) override;

protected:
    Name keep(const Name& n, const Tongue& t) override;           // 話す言葉が替わっても、残った名は音を変えない
    std::optional<Name> translate(const Name&, const Tongue&, Rng&) override { return {}; }
};
}
