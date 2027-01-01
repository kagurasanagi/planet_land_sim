// 国の歴史の状態。Python の Nations（W）が持つ配列と、名前・型・大きさをそろえる
//
// 配列を足すときは FIELDS に1行足す。Python との受け渡し、見本の保存と読みこみ、答え合わせは、この表から自動で行われる。
// 大きさ: K = マス、S = 国の席、E = となり合うマスの組、N = 海ごしの組
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "rng.h"

//  型、C++ の名前、Python の名前、大きさ
#define FIELDS(F)                                       \
    F(int64_t, nb, "nb", K * 6)                         \
    F(double, pos, "pos", K * 3)                        \
    F(double, rough, "rough", K)                        \
    F(float, area, "area", K)                           \
    F(int32_t, EI, "EI", E)                             \
    F(int32_t, EJ, "EJ", E)                             \
    F(int32_t, SI, "SI", N)                             \
    F(int32_t, SJ, "SJ", N)                             \
    F(double, SD, "SD", N)                              \
    F(int32_t, own, "own", K)                           \
    F(int32_t, occ, "occ", K)                           \
    F(double, dist, "dist", K)                          \
    F(bool, alive, "alive", S)                          \
    F(int64_t, made, "made", S)                         \
    F(int64_t, n, "n", S)                               \
    F(int64_t, cap, "cap", S)                           \
    F(int64_t, hold, "hold", S)                         \
    F(int64_t, civ, "civ", S)                           \
    F(bool, atwar, "atwar", S)                          \
    F(double, bur, "bur", S)                            \
    F(double, reach, "reach", S)                        \
    F(double, eco_N, "eco.N", K)                        \
    F(double, eco_town, "eco.town", K)                  \
    F(float, eco_dmg, "eco.dmg", K)                     \
    F(double, eco_gold, "eco.gold", S)                  \
    F(double, eco_out, "eco.out", S)                    \
    F(double, eco_rev, "eco.rev", S)                    \
    F(double, eco_paid, "eco.paid", S)                  \
    F(float, rulers_eff, "rulers.eff", S * 6)           \
    F(float, wars_trd, "wars.trd", S * S)               \
    F(double, roads_len, "roads.len", E)                \
    F(double, roads_time, "roads.time", E)              \
    F(double, roads_cost, "roads.cost", E)              \
    F(double, roads_q, "roads.q", E)                    \
    F(int8_t, roads_level, "roads.level", E)            \
    F(bool, roads_keep, "roads.keep", E)                \
    F(int64_t, roads_eid, "roads.eid", K * 6)           \
    F(double, roads_ease, "roads.ease", K)              \
    F(int64_t, roads_of, "roads.of", K)                 \
    F(int64_t, roads_made, "roads.made", K)             \
    F(double, roads_hub, "roads.hub", K)                \
    F(double, roads_km, "roads.km", S)

// 1つの数。Python からは、まとめて double で渡す
#define NUMBERS(F)                       \
    F(int64_t, y, "y")                   \
    F(double, roads_gain, "roads.gain")  \
    F(double, roads_share, "roads.share")

struct Work {                              // 造りかけの街道（国の席ごと）
    int64_t made = -1, cell = 0, since = 0;      // made が -1 なら、造っていない
    double built = 0;
};

struct State {
    int64_t K, S, E, N;
#define F(type, name, path, size) type* name = nullptr;
    FIELDS(F)
#undef F
#define F(type, name, path) type name = 0;
    NUMBERS(F)
#undef F
    std::vector<Work> work;
    std::vector<std::vector<std::pair<int32_t, double>>> sea;      // マスごとの、近い海ごしの岸（4つまで）と距離 km

    // 出てきた記録。数を並べた表で持ち、Python か、つなぐ側が取り出す
    std::vector<int64_t> road_log;         // 年, 道の番号, 段階
    std::vector<double> road_stat;         // 年, 街道, 荒れた道, 千km2あたり, 道のりの倍率
    std::vector<double> road_open;         // 国, マス, 長さ, かかった年, 理由（0 遠い地方、1 交易、2 町）

    State(int64_t k, int64_t s, int64_t e, int64_t n_) : K(k), S(s), E(e), N(n_), work(s) {}
};

struct Field {
    const char *name, *path, *type;
    int64_t size;
    size_t bytes;
    void** slot;
};
std::vector<Field> fields(State& w);
bool set_number(State& w, const std::string& path, double v);

void roads_year(State& w, Rng& g, int64_t y);
void sea_links(State& w);
// 軍の道（A*）。side: 国の席ごとの、戦争の側。out に入るマスの数を返す
int army_way(const State& w, const int8_t* side, int mine, int from, int goal, int most, int32_t* out);
