// 国の歴史の状態。Python の Nations（W）が持つものと、名前・型・大きさをそろえる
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
    std::array<std::vector<Plan_>, 12> agenda;
    Dict<std::string, int64_t> causes;
    Log<Three> forms_log, caps_log;                    // (uid, 年, 政体)、(uid, 年, マス)
    Runs<0, int32_t, int32_t, uint8_t> log;
    Runs<1, uint16_t, int32_t> held_log;
    Runs<0, float> series, pop_log;
    // ---- 部品 ----
    Log<Decade> eco_world;
    std::optional<Plague> eco_plague;
    Ints folk_par_;
    std::vector<double> folk_age_;
    Runs<1, int32_t, int32_t, int32_t, float, float> folk_log;
    std::vector<Person> court_people;
    std::vector<std::array<int64_t, 4>> court_houses;      // 国, 年, マス, 民族
    std::vector<Reign> rulers_reign;
    std::vector<std::array<int64_t, 5>> rulers_dynasty;    // 国, 年, 民族, 都, 家
    Dict<int64_t, War> wars_id;
    Ints wars_free;
    std::array<std::vector<Take>, 12> wars_soon;
    Dict<Two, double> wars_odds, wars_claim;
    std::vector<Pay> wars_pay;
    Log<Ended> wars_wlog;
    Log<Pact> wars_pacts;
    Dict<Three, double> wars_open;
    Dict<int64_t, Plot> wars_plot;
    Runs<1, int32_t, int16_t> faith_log;
    std::vector<Three> faith_slog;
    Dict<int64_t, Work> roads_work;
    Runs<1, int32_t, int8_t> roads_log;
    Log<RoadStat> roads_stat;
    Dict<int64_t, std::array<std::vector<std::shared_ptr<Host>>, 2>> armies_at;
    Dict<int64_t, Mine> armies_mine;
    std::vector<std::array<int64_t, 5>> armies_hosts;
    Log<Track> armies_track;
    std::vector<Captive> armies_taken;
    std::vector<Act> armies_after;
    Runs<1, int32_t, uint16_t> armies_guards;
    std::vector<Battle> armies_battles;
    std::vector<Unit> unions_units;
    Runs<1, int32_t, int32_t> unions_log;
    Dict<Two, int64_t> unions_heir, church_ban;
    std::vector<Three> unions_freed;
    std::vector<std::array<int64_t, 5>> church_log;

    // ---- ほかの値から作るもの（保存しない） ----
    std::vector<std::vector<std::pair<int32_t, double>>> sea;      // マスごとの、近い海ごしの岸（4つまで）と距離 km
    std::function<void(const Host&, int64_t from, int64_t mode, const Ints& path)> watch;      // 試験が、軍の1か月の動きを見るためのもの。ふだんは空

    State(int64_t cells, int64_t seats, int64_t edges, int64_t seas);
    explicit State(const Store& d);                    // Python の pack（または save）の中身から作る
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
