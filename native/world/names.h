// 名前づけ: 町・国・民族・君主・地形。その土地で話されている言語の単語を組み合わせて作る（planet/names.py）
//
// 名前は、意味（大きな川、など）と部品（飾る語と主な語）を持つ。だから、言葉が替わった時に訳すことができる。
// 住む人の言葉が替わると、地名は、残って音だけ変わるか、訳されるか、新しく付けられる。
// 残りやすさは、大きな川 > 海と湖 > 大きな町 > 小さな川 > 山 > 平原 > 小さな町。文字のある国では残りやすく、大勢が移り住むと残りにくい。
// （川の名が一番古くまで残ることは、地名の研究でよく知られている。率そのものは、ここで決めた値）
#pragma once
#include <optional>

#include "tongues.h"

namespace names {
using tongues::Tongue;

struct Name {
    std::string text, yomi, mean, roman, mod, head;               // 表示名、よみ（表示がカタカナなら空）、意味、つづり、部品（飾る語と主な語）
    int64_t lang = 0;                                             // 言語の番号
};
struct Past { int64_t y; Name n; int how; };                      // 年、名、起こり: 0 最初の名、1 音が変わって残った、2 訳した、3 新しく付けた、4 都や大きな町になって「村」などが取れた
struct Spoken { int64_t y, lang; double rep, wri; };              // 言葉の移り変わり: 年、言語、移住で入れ替わった割合、文字の度合い

extern const Set AVOID;                                           // 地球の有名な国・都・君主の名。偶然できても使わない
extern const Set SECTS, FAMOUS;                                   // 宗教を開いた人など、有名な人の名
extern const std::map<std::string, double> STAY;                  // 名の残りやすさ。ほかは -1.8
extern const Texts TEMPLE;                                        // 廟号

std::string label(const Name& n, const std::string& suffix);      // 地形の名の表示。黒河＋川 → 黒河、大山＋山脈 → 大山脈
std::string number(int n);                                        // 漢数字（〇世用）

struct Founding {                                                 // 国の名を付けるときの、まわりの様子
    const Name *folk = nullptr, *town = nullptr;                  // 民族の名、都の名
    Has used, living;                                             // これまでに使った名、今ある国の名（こちらとは決して重ねない）
    // 下の3つは、一般名詞の名（nouns.cpp）だけが使う
    std::vector<Name> kin;                                        // 名を受けつげる滅びた国の名（栄えた順）
    Has folks;                                                    // 民族の名か
    std::map<std::string, Texts> side;                            // 同じ名をいまほかの国が使っている（または同じ年に使う）ときの、その名 → 付ける方角の語
};

class Namer {
public:
    Namer(const tongues::Table& tongues, uint64_t seed) : t(tongues), seed_(seed) {}
    virtual ~Namer() = default;
    Rng rng(std::initializer_list<int64_t> k) const;              // (種, 種類, 番号) から作る乱数。だから、1つの名の付け方を変えても、ほかの名は変わらない

    virtual Name town(const Tongue& t, Rng& g, const std::string& kind, const Has& used);
    virtual Name grown(const Name& n, const Has&) { return n; }   // 都になった町の名。この方式の名には「村」などが付かないので、変わらない
    virtual Name feature(const Tongue& t, Rng& g, const std::string& head, const Has& used);      // 地形の名。head: 山 砂 海 川 湖 氷 森 沼 国 島 野
    virtual Name folk(const Tongue& t, Rng& g, const Has& used);  // 民族の名（自分たちの言葉での呼び名）。後ろに「人」を付けて表示する
    virtual Name land(const Tongue& t, Rng& g, const Founding& f);       // 国の名（後ろに「王国」などを付けて表示する）
    virtual std::pair<std::string, std::string> person(const Tongue& t, Rng& g, bool woman = false);      // 人名: (表示, 姓のある言葉なら姓)
    std::pair<std::string, std::string> faith(const Tongue& t, Rng& g, bool branch);      // 宗教の名と、開いた人。開いた人の名に「教」、分かれたものは「派」を付ける

    using Make = std::function<Name(const Tongue&, Rng&)>;
    std::vector<Past> history(const std::vector<Spoken>& line, const Make& make, double stay, Rng& g);      // 言葉の移り変わりから、名の履歴を作る

protected:
    const tongues::Table& t;
    virtual Name keep(const Name& n, const Tongue& t);            // 名を残し、音だけ変える
    virtual std::optional<Name> translate(const Name& n, const Tongue& t, Rng& g);

private:
    struct Sounds { Set start, end; std::string vowels; };        // その言語で、母音の前に来る子音、音節の終わりに来る子音、母音
    uint64_t seed_;
    Set faiths_;
    std::map<int64_t, Sounds> sounds_;

    Name compound(const Tongue& t, const std::string& mod, const std::string& head, Rng& g);
    std::string adapt(const std::string& w, const Tongue& t);     // よその言葉の名を、この言葉の音に合わせる
};
}
