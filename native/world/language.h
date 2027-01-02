// 言語の音と単語（planet/language.py）。祖語の音の体系を作り、規則的な音の変化で娘の言語に枝分かれさせる
//
// 入れ替わる単語は1000年で14%（Swadesh の値）。地球の語族が足りないときの、架空の言語に使う（tongues.cpp）
#pragma once
#include <memory>

#include "records.h"
#include "utf8.h"

namespace language {
using Words = Dict<std::string, std::string>;                     // 概念 → 単語（ローマ字）。表の順を保つ

extern const Texts CONCEPTS;
constexpr int RULES = 33;
const char* rule_name(int k);                                     // 規則的な音変化の名前
std::string change(int k, const std::string& w);                  // 音変化 k を、単語に掛ける。単語の形をなくすときは、変えない
bool vowel(char c);
std::string kana(const std::string& w);                           // ローマ字の単語をカタカナにする

struct Sounds;                                                    // 祖語の音の体系
struct Lang {
    Words words;
    int order = 0;                                                // 飾る語が前に来るなら1
    double age = 0;
    std::vector<int> rules;                                       // 親から分かれた後の音変化
    std::shared_ptr<const Sounds> sounds;

    static Lang proto(Rng& g, double age);
    Lang daughter(Rng& g, double when) const;                     // when: 枝分かれした年代（何年前か）。親の年代との差だけ変化が積もる
    Lang modern(Rng& g) const;

private:
    Lang drift(Rng& g, double dt, double when) const;
};
}
