// 年表: 国の計算が終わった後で、言語・民族・国・君主・町に名を付け、アプリと地図で使う形にまとめる（planet/chronicle.py）
//
// 乱数は (種, 種類, 番号) から作る。だから、名前の付け方を変えても、歴史の計算は変わらない。
// 年は、すべて「国の計算の始まり（5000年前）からの年数」。町やマスの番号 k は、国の計算のマス（State の 0〜K-1）。
#pragma once
#include <functional>
#include <memory>
#include <span>
#include <unordered_map>

#include "json.h"
#include "names.h"
#include "state.h"

extern const char* const SUFFIX[12];                              // 政体の番号 → 国の名の後ろに付ける語（forms.h の Form の順）
namespace samurai { struct Maker; }

// 国の格子の陸のデータ（people.py の Land）のうち、ここで使うもの。Chronicle を使い終わるまで消さないこと
struct Ground {
    std::span<const double> pos;                                  // n×3。格子の点の向き（Mesh の pos）
    std::span<const double> relief, elev;                         // 土地の起伏と標高 m
    std::span<const uint8_t> land;                                // 陸か
};

class Chronicle {
public:
    using Name = names::Name;
    struct Crowned { std::string name, house; };                  // 君主の名と、王朝の名。家臣では、名と家名

    // st は計算が終わった状態（nations::close の後）。HERE の naming と people で、名の付け方を選ぶ。st と land は、使い終わるまで消さないこと
    Chronicle(const State& st, const Ground& land, uint64_t seed, const std::function<void(const std::string&)>& say = {});
    ~Chronicle();

    const int64_t end;                                            // 最後の年の次
    tongues::Tree tree;                                           // 言語の系統樹: root, par, age
    tongues::Table tongues;                                       // 言語の節 → 言語
    std::map<int64_t, std::string> family;                        // 語族（根の節） → 地球の語族か、一般名詞の大分類
    std::vector<double> speak;                                    // 言語の節ごとの、最後の話し手
    std::unique_ptr<names::Namer> N;
    std::vector<Name> fname;                                      // 民族の名
    std::vector<std::pair<std::string, std::string>> creed;       // 宗教の名と、開いた人
    Texts pope, bname;                                            // 教皇の呼び名、会戦の名
    std::map<int64_t, std::vector<std::pair<int64_t, Name>>> sname;      // 国の番号（uid） → [(年, 名)]
    std::vector<Crowned> rname, oname;                            // 君主の記録の行ごと、家臣の記録の行ごと
    std::map<int64_t, std::vector<std::pair<int64_t, int64_t>>> caps, forms;      // uid → [(年, 都のマス)]、[(年, 政体)]

    std::vector<names::Spoken> line(int64_t k) const;             // マス k で話される言葉の移り変わり
    int64_t folk_at(int64_t k, int64_t y) const;                  // マス k に、年 y に一番多かった民族
    const std::vector<names::Past>& town(int64_t k);              // マス k の町の、名の履歴
    const Name& town_at(int64_t k, int64_t y);
    const Name* name_at(int64_t u, int64_t y) const;              // 国 u の、年 y の名。なければ nullptr
    int64_t ruler_at(int64_t u, int64_t y, bool end = false) const;      // 国 u の、年 y の君主の行。end なら、その年に終わった君主。なければ -1
    std::string title(int64_t i) const;                           // 君主の行 i の称号
    std::string officer(int64_t i) const;                         // 家臣の行 i の、画面に出す名
    std::string read(int64_t i, bool man = false) const;          // 君主の行 i（man なら家臣の行 i）の名の読み。漢字のない名は、そのまま読めるので空にする
    Texts compass(int64_t k, const std::vector<int64_t>& others) const;      // 都 k が others の都（の真ん中）から見てどの方角か。合う順に、nouns::COMPASS の語を並べる

    // アプリに渡す形。国の番号は order（realms::history の並び）の順に 1〜。戻り値: 説明（story.json の中身。world は入れていない）と、配列（story.npz に足すもの）
    std::pair<Json, Store> pack(const std::vector<int64_t>& order);

private:
    struct Event;
    struct Packer;
    friend struct samurai::Maker;
    const State& st;
    const Ground L;
    const uint64_t seed;
    const bool plain;                                             // 日本語の一般名詞から名を付ける
    std::vector<double> size;                                     // 民族ごとの、最後の人口
    std::vector<int64_t> lp, ly, lc, lt, ld;                      // マスごとの言葉の移り変わり: マスの始まりの行、年、マス、言語、民族
    std::vector<float> lr, lw;                                    // 移住で入れ替わった割合、文字の度合い
    Set town_used;
    std::unordered_map<int64_t, std::vector<names::Past>> town_;
    std::map<int64_t, int64_t> seat;                              // マス → はじめて国の都になった年
    std::map<int64_t, std::vector<int64_t>> rows;                 // uid → 君主の記録の行
    bool warlords = false;                                        // 人名を、戦国武将風にした
    Texts ryomi, oyomi;                                           // そのときの、君主と家臣の名の読み
    struct Renamed { int64_t y, u; std::string old; };
    std::vector<Renamed> renamed;
    std::map<int64_t, std::string> hname;                         // 家臣の家の名

    void lines();
    void assign();
    const tongues::Tongue& speech(int64_t folk) const { return *tongues.find(st.folk_tongue[folk]); }
    std::vector<names::Past> grow(const std::vector<names::Past>& h, int64_t since);
    void folk_names();
    void faith_names();
    void state_names();
    void court_names();
    void ruler_names();
    void battle_names();
    const std::string& house(int64_t h);
    int64_t form_at(int64_t u, int64_t y) const;
    std::string told(const std::string& why) const;
    std::vector<Event> events();
    void pack_rulers(Packer& P, const std::vector<int64_t>& order);
    void pack_series(Packer& P) const;
    void pack_armies(Packer& P);
    void pack_unions(Packer& P);
    void pack_past(Store& A) const;
    void pack_places(Store& A) const;
    void pack_faiths(Packer& P) const;
    Json pack_folks(Packer& P) const;                             // 戻り値: 言語と語族の一覧
    std::vector<uint8_t> creed_colors() const;
    std::pair<std::vector<uint8_t>, std::vector<uint8_t>> colors(const std::vector<int64_t>& fam, int64_t families) const;      // 民族の色と、語族の色
};
