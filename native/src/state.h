// 国の歴史の状態。配列と数は fields.h、行の並びは records.h
//
//   fields.h    配列と数の一覧。1行足せば、読み書きと答え合わせは自動で行われる
//   records.h   行の並びや辞書の、1行の形。足したときは、state.cpp の tables にも1行足す
//   acts.h      あとで起こす出来事の番号
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "acts.h"
#include "fields.h"
#include "records.h"
#include "rng.h"
#include "store.h"

constexpr int64_t FOLKS = 12000, CREEDS = 60, WARS = 2000;

struct State {
    const int64_t K, S, E, N;
#define F(type, name, path, ...) type* name = nullptr;
    FIELDS(F)
#undef F
#define F(type, name, path) std::vector<type> name;
    LISTS(F)
#undef F
#define F(type, name, path) type name = 0;
    NUMBERS(F)
#undef F
#define F(name, path) Rng name{0};
    RNGS(F)
#undef F

    // ---- 国 ----
    Ints free;                                         // 空いている席。最後から使う
    Log<Event> events;
    Log<Why> whys;
    Log<int64_t> evm;                                  // 出来事の月（events と同じ並び）
    Dict<int64_t, Realm> states;
    std::array<std::vector<Plan_>, 12> agenda;         // 月ごとの予定
    Dict<std::string, int64_t> causes;
    Log<Three> forms_log, caps_log;                    // (uid, 年, 政体)、(uid, 年, マス)
    Runs<0, int32_t, int32_t, uint8_t> log;
    Runs<1, uint16_t, int32_t> held_log;               // 占領の変化 (始まりからの月, マス, 占領している国の uid)
    Runs<0, float> series, pop_log;                    // pop_log: 50年ごとの、マスの人口
    // ---- 部品 ----
    Log<Decade> eco_world;
    std::optional<Plague> eco_plague;
    Ints folk_par_;
    std::vector<double> folk_age_;
    Runs<1, int32_t, int32_t, int32_t, float, float> folk_log;      // 年, マス, 民族, 言語, 移住で入れ替わった割合, 文字の度合い
    std::vector<Person> court_people;
    std::vector<std::array<int64_t, 4>> court_houses;      // 国, 年, マス, 民族
    std::vector<Reign> rulers_reign;
    std::vector<std::array<int64_t, 5>> rulers_dynasty;    // 国, 年, 民族, 都, 家臣だった家（court_houses の行。なければ -1）
    Dict<int64_t, War> wars_id;
    Ints wars_free;
    std::array<std::vector<Take>, 12> wars_soon;       // 月ごとの、これから起きる占領
    Dict<Two, double> wars_odds, wars_claim;           // (国, 相手) → 年の初めの国力の比、口実が通用する最後の年
    std::vector<Pay> wars_pay;
    Log<Ended> wars_wlog;
    Log<Pact> wars_pacts;
    Dict<Three, double> wars_open;
    Dict<int64_t, Plot> wars_plot;
    Runs<1, int32_t, int16_t> faith_log;               // 年, マス, 宗教
    std::vector<Three> faith_slog;                     // 国の番号, 年, 宗教
    Dict<int64_t, Work> roads_work;
    Runs<1, int32_t, int8_t> roads_log;                // 年, 道の番号, 段階（0 なし、1 荒れた道、2 街道）
    Log<RoadStat> roads_stat;
    Dict<int64_t, std::array<std::vector<std::shared_ptr<Host>>, 2>> armies_at;      // 戦争の番号 → 攻めた側の軍、守った側の軍
    Dict<int64_t, Mine> armies_mine;
    std::vector<std::array<int64_t, 5>> armies_hosts;
    Log<Track> armies_track;
    std::vector<Captive> armies_taken;
    std::vector<Act> armies_after;                     // 会戦のあとに起こすこと
    Runs<1, int32_t, uint16_t> armies_guards;
    std::vector<Battle> armies_battles;
    std::vector<Unit> unions_units;
    Runs<1, int32_t, int32_t> unions_log;
    Dict<Two, int64_t> unions_heir, church_ban;        // (位を求める国, 相手) → 請求が通用する年、破門された君主 (uid, rulers_reign の行) → 年
    std::vector<Three> unions_freed;                   // 独立を認められた国 (年, uid, もとの国の uid)
    std::vector<std::array<int64_t, 5>> church_log;    // 宗教, 始まり, 終わり, マス, 種類（0 教皇の座、1 もう1人の教皇）

    // ---- ほかの値から作るもの（保存しない） ----
    std::vector<std::vector<std::pair<int32_t, double>>> sea;      // マスごとの、近い海ごしの岸（4つまで）と距離 km
    std::function<void(const Host&, int64_t from, int64_t mode, const Ints& path)> watch;      // 試験が、軍の1か月の動きを見るためのもの。ふだんは空

    State(int64_t cells, int64_t seats, int64_t edges, int64_t seas);
    explicit State(const Store& d);                    // save の中身から作る
    State(const State&) = delete;
    Store save() const;
    void patch(const Store& d);                        // d にある項目だけを、d の値にする

    double now() const { return y + mon / 12.0; }
    bool is_state(int64_t o) const { return o >= 0 && o < S; }         // own の値が、国の席か（都市国家や空き地でなく）
    // この年のうちの、ある月に起こす。mon が -1 なら、月を乱数で決める
    void later(int64_t s, ActNo act, std::vector<double> args, int mon = -1);

private:
    std::vector<std::vector<char>> room_;
};

void sea_links(State& w);
