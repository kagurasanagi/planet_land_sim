// 国の歴史の関数のうち、ほかの部品から呼ぶもの。namespace と関数の名前は、planet/*.py の同じ名前のものと同じ
//
// 引数の順も Python と同じ（省ける引数は、構造体にまとめたものがある）。国は席の番号 s、マスは c、年は y。
#pragma once
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "forms.h"
#include "state.h"

constexpr double NONE = std::numeric_limits<double>::quiet_NaN();      // Python の None にあたる小数

// 君主になる人: 能力と性格（統治・軍事・外交・野心・寛容・奢侈）、年齢、家臣だったときの人の番号、家
struct Ruler {
    std::array<double, 6> ab{};
    double age = 0;
    int64_t id = -1, house = -1;
};

// ---- 短いので、どの部品からも使えるもの（shared.cpp） ----
namespace nations { Ints cells_of(const State& w, int64_t s); }
namespace folk { double near(const State& w, int64_t a, int64_t b); }       // 民族の近さ 0〜1
namespace faith {
double clash(const State& w, int64_t a, int64_t b);
double near(const State& w, int64_t a, int64_t b);
}
namespace roads { double cut(const State& w, int64_t s, int64_t c); }       // 道のりの倍率
namespace season { int hungry(State& w, int64_t c); }
namespace unions {
bool claims(const State& w, int64_t a, int64_t d);
bool modern(const State& w, int64_t s);
}
namespace wars {
Ints neighbors(const State& w, int64_t s);
bool touch(const State& w, int64_t a, int64_t b);
}
// 予定していたことを起こす（acts.cpp）
void run_act(State& w, int64_t y, const Act& a);

// ---- 国（nations.py） ----
namespace nations {
struct Note {
    int64_t a = -1, b = -1, cell = -1;
    double val = 0;
    int64_t size = -1;                                                      // -1 なら、国の広さ
    std::string hint;
    int mon = -1;                                                           // -1 なら、いまの月
};
void event(State& w, int64_t y, Kind kind, const Note& n = {});
struct Birth {
    int64_t parent = -1, form = -1, how = 0, rul = -1, cap = -1;            // form, rul, cap の -1 は、決まりどおりに選ぶ
    double leg = 0.45;
    const Ruler* who = nullptr;
};
int64_t create(State& w, const Ints& c, int64_t y, const Birth& b = {});    // 戻り値: 席。空きがなければ -1
void kill(State& w, int64_t s, int64_t y, int64_t by = -1);
void move_capital(State& w, int64_t s, int64_t y, double bias = 0.7);       // bias: NONE なら、いつもの選び方をしない
void quarrels(State& w, const std::vector<Two>& fights, int64_t y);         // fights: (国, 起き方)
void renew(State& w, int64_t s, int64_t y);
void set_form(State& w, int64_t s, int64_t f, int64_t y);
struct Split {
    int64_t how = 8;
    double war = 0.6, leg = 0.4;
    int64_t form = -1, rul = -1;
};
int64_t split_off(State& w, int64_t s, const Ints& c, int64_t y, const std::string& cause, const Split& o = {});
void transfer(State& w, const Ints& c, int64_t to, int64_t y, bool war = true);
enum Join { NO_JOIN, PERSONAL, MERGED };                                    // なし、合同、併合
Join union_(State& w, int64_t s, int64_t y);
void parliament(State& w, int64_t s, int64_t y);
void turn(State& w, int64_t s, int64_t what, int64_t y);
void revolt(State& w, int64_t s, int64_t y);
void collapse(State& w, int64_t s, int64_t y);
void seize(State& w, int64_t i, int64_t j, int64_t a, int64_t b);
// 1年の計算。step が、ほかの部品も順に呼ぶ
void activate(State& w, int64_t y);
void tally(State& w, int64_t y);
void govern(State& w, int64_t y);
void traits(State& w, int64_t y);
void skirmish(State& w, int64_t y);
void breakup(State& w, int64_t y);
void tidy(State& w, int64_t y);
void record(State& w, int64_t y);
void moved(State& w);
void step(State& w, int64_t y);
void close(State& w, int64_t y);                                          // 最後の年のあとに、続いている戦争や国の記録を締める
std::unique_ptr<State> begin(const Store& in);                             // はじめの状態。入力は begin.cpp の頭に書いてある
}

// ---- 組A: 軍（armies.py） ----
namespace armies {
void start_year(State& w, int64_t y);
void raise_(State& w, int64_t war);
void month(State& w, int64_t y, int64_t m);
void drop(State& w, int64_t war, int64_t k = -1);
void leave(State& w, int64_t war, int64_t s);
std::string tell(const State& w, int64_t k);
void turned(State& w, int64_t s, int64_t lead, int64_t war, int64_t k);
void slain(State& w, int64_t s, int64_t u, int64_t row, int64_t k);
void desert(State& w, int64_t t, int64_t l, int64_t k);
// 軍の道（A*）。gate: 国の席ごとの、軍が入れるか（planet/armies.py の gate）。goal が -1 なら、入れる国の一番近いマスへ。out に入るマスの数を返す
int way(const State& w, const int8_t* gate, int from, int goal, int most, int32_t* out);
int64_t holder(const State& w, int64_t c);                                 // マス c の持ち主（占領している国、なければ領土としている国）
int64_t land(const State& w, int64_t c);                                   // マス c がどの国の土地か。だれも住めない荒れ地は、地図と同じく、近くの国の土地とみなす
bool shut(const State& w, const int8_t* gate, int64_t c);                  // マス c へ入れないか
void captives(State& w);                                                   // 捕虜の行く末。1か月に1度
}

// ---- 組B: 外交と戦争（wars.py） ----
namespace wars {
void start(State& w, int64_t s, int64_t parent, int64_t y);
void end_state(State& w, int64_t s, int64_t y);
void rename(State& w, int64_t old, int64_t now, int64_t y);
void year(State& w, int64_t y);
void month(State& w, int64_t y, int64_t m);
void close(State& w, int64_t y);
int64_t begin(State& w, int64_t a, int64_t d, int64_t y, const std::string& cb, const Ints& goal, const std::string& why = "", const Ints& more = {});
void finish(State& w, int64_t war, int64_t y, double score, int64_t gone = -1);      // gone の -1 は None
void leave(State& w, int64_t war, int64_t s);
void bind(State& w, int64_t s, int64_t lord, int64_t kind, int64_t y);
void unbind(State& w, int64_t s, int64_t y);
void part_ways(State& w, int64_t a, int64_t b, int64_t y);
void tie(State& w, int64_t s, int64_t l, int64_t k, double x, int64_t what, int64_t y);
void submit(State& w, int64_t s, int64_t l, int64_t y);
void befriend(State& w, int64_t a, int64_t b, int64_t y, const std::string& hint = "", int64_t least = 8);
void coalition(State& w, int64_t h, int64_t y);
void aim(State& w, int64_t a, int64_t d, int64_t y, double r);
}

// ---- 組C: 経済、民族、宗教、季節、街道（economy.py, folk.py, faith.py, season.py, roads.py） ----
namespace economy {
void start(State& w, int64_t s, int64_t parent, const Ints& c);
void year(State& w, int64_t y);
std::vector<double> arms(const State& w);
void skills(State& w, int64_t y);                                          // 技術から、軍の強さと収容力を求める
}
namespace quake { void year(State& w, int64_t y); }
namespace folk {
void year(State& w, int64_t y);
void roots(State& w);                                                      // 言語ごとの、系統樹の根
void blend(State& w, const Ints& c, const Ints& j, const std::vector<double>& m);
void conquered(State& w, const Ints& c, int64_t to, const Ints& old, int64_t y, bool war);
}
namespace faith {
void start(State& w, int64_t s, int64_t parent);
void set(State& w, int64_t s, int64_t k, int64_t y);
void year(State& w, int64_t y);
}
namespace season { void quarter(State& w, int64_t m); }                     // Python の ratio は、いつも eco.ratio
namespace roads {
void year(State& w, int64_t y);
void opened(State& w, int64_t s, int64_t c, double km, int64_t n, int64_t why, int64_t y);
}

// ---- 組D: 君主、家臣、国どうしの結びつき、教皇、出来事の理由（rulers.py, court.py, unions.py, church.py, cause.py） ----
namespace rulers {
std::array<double, 6> fresh(State& w, bool founder = false);
std::array<double, 6> best(State& w, int64_t k, int64_t like = -1);
void new_dynasty(State& w, int64_t s, int64_t y, int64_t house = -1);
struct Crown {
    bool sex = false, son = false;
    int64_t who = -1;
};
void crown(State& w, int64_t s, int64_t y, const std::array<double, 6>& ab, double age, int64_t how, const Crown& o = {});
void found(State& w, int64_t s, int64_t y, int64_t how = 0, int64_t like = -1, const Ruler* who = nullptr);
void close(State& w, int64_t s, int64_t y, int64_t why = 0);
void end(State& w, int64_t s, int64_t y, int64_t why);
void enroll(State& w, int64_t y);
void share(State& w, int64_t s, int64_t y);
void year(State& w, int64_t y);
}
namespace court {
void year(State& w, int64_t y);
Ruler as_ruler(State& w, int64_t s, int64_t q);
int64_t best(const State& w, int64_t s, const Ints& what, int64_t role = 1, const Ints& but = {});
void leave(State& w, int64_t s, int64_t q, int64_t why, int64_t row = -1);
void praise(State& w, int64_t s, double v, int64_t q = -1);                 // q の -1 は None
void purge(State& w, int64_t s);
int64_t rebel(State& w, int64_t s, const Ints& c);
int64_t usurper(State& w, int64_t s);
void close(State& w, int64_t s, int64_t why = 7);
void rename(State& w, int64_t s);
}
namespace unions {
void year(State& w, int64_t y);
bool inherit(State& w, int64_t s, int64_t y, int64_t how);
void devolve(State& w, int64_t s, int64_t y, const Dict<int64_t, Ints>& lab);
void rename(State& w, int64_t old, int64_t now);
void rise(State& w, int64_t s, int64_t form, int64_t y, int64_t why);
void grant(State& w, int64_t s, int64_t y);
void unite(State& w, int64_t s, int64_t l, int64_t y);
void part(State& w, int64_t s, int64_t l, int64_t y);
void secede(State& w, int64_t s, int64_t i, int64_t y);
void one(State& w, int64_t s, int64_t y, const std::string& hint);
void join(State& w, int64_t s, int64_t t, int64_t y);
void league(State& w, const Ints& m, int64_t why, int64_t y);
}
namespace church {
void year(State& w, int64_t y);
void rename(State& w, int64_t old, int64_t now);
void give(State& w, int64_t k, int64_t o, int64_t y);
void widen(State& w, int64_t k, int64_t p, int64_t t, int64_t y);
void bless(State& w, int64_t k, int64_t s, int64_t p, int64_t good, double like, int64_t y);
void expel(State& w, int64_t k, int64_t s, int64_t row, int64_t p, int64_t hit, int64_t y);
void settle_war(State& w, int64_t i, int64_t no, int64_t a, int64_t d, int64_t p, int64_t y);
void march(State& w, int64_t k, const Ints& m, int64_t t, int64_t y);
}
namespace cause {
void snap(State& w);
Why why(State& w, int kind, int64_t y, int64_t a, int64_t b, int64_t cell, double val, const std::string& hint);
}
