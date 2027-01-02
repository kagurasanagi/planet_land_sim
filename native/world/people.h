// 人類の拡散・農耕・言語・国・国境・都市（planet/people.py）。自然環境が決まったあとに計算する（自然には影響しない）
//
//   1. 土地の評価 : 通りにくさ（山・砂漠・氷・密林・湿地・海）、農耕の向き、養える人口
//   2. 人類の拡散 : 6万年前に1か所から、一番早い道で広がる。氷期の陸の橋も使う。海を渡るのは後の時代
//   3. 農耕       : 何か所かで独立に始まり、気候の似た土地へ速く広がる
//   4. 言語       : 空き地を埋めながら枝分かれする（Gavin et al. 2017）。ここで作るのは、5000年前の地図
//   5. 国と民族   : 5000年前から1か月ずつ（native/src）。言語の広がり・分岐・交替も、この中で起こる
//   6. 名づけ     : 歴史が決まった後で、言語・民族・国・君主・町に名を付ける（chronicle.h）
//   7. 国境と都市 : 細かい格子の上で、通りにくい所（尾根・大河・海）が境になるように広げる
#pragma once
#include "graph.h"
#include "mesh.h"
#include "rng.h"
#include "say.h"
#include "state.h"
#include "store.h"

using Mask = std::vector<uint8_t>;
using Reals = std::vector<double>;

// できあがった世界（world.npz）の、よく使う配列。中身は Store にある
struct Fine {
    const Mesh& m;
    const float *z, *ice, *q, *lake, *acc;
    const uint8_t *biome, *wet, *sea, *salt;
    const int32_t* rec;
    std::vector<const float*> bio;                 // 0 平均気温、4 暖かさの合計、6 乾き具合、7 植物の育つ量 など（world.py）
    double drop;                                   // 氷期に海面が下がる深さ m
    std::vector<float> crop, dens;                 // 農耕の向き（0〜1）と、人口密度（人/km2、産業化より前）
    explicit Fine(const Store& world);
};

std::vector<int32_t> parents(int f, int fc);       // 細かい格子の点ごとに、一番近い粗い格子の点

// 粗い格子にまとめた土地の情報
struct Land {
    const Mesh& m;
    std::vector<int32_t> par;                      // 細かい格子の点 → この格子の点
    Reals landf, elev, relief, wet, lake, ice, crop, dens, bridge, walk;
    std::vector<Reals> bio;
    std::vector<float> q, area;
    Ints biome;
    Mask land, sea_near;
    Land(const Fine& w, int fc);
};

// 隣どうしの移動の手間（km 相当）のグラフ。cost が無限大の所は通れない。extra(i, j): 手間にかける倍率
struct Way {
    Graph g;
    Reals w;
};
Way way(const Mesh& m, const Reals& cost, const std::function<double(int64_t, int64_t)>& extra = {});
int parts(const Mesh& m, const Mask& mask, std::vector<int32_t>& label);      // mask の中の、つながったかたまりの番号
Mask widen(const Mesh& m, Mask x, int r);          // まわりの r マスまで広げる

struct City {
    int64_t cell, at, country, lang;               // 細かい格子の点、国の格子のマス、国の番号、言語
    bool capital;
    double pop;
    std::string kind, roman, kana, yomi, mean;
};
struct Country {
    bool ok = false;
    int64_t uid = 0, cap_cell = 0;
    std::string roman, kana, yomi, mean, kind, capital, folk, ruler;
    double area = 0, pop = 0, founded = 0;
    std::vector<std::string> langs;
};

class Chronicle;
struct Ground;
class People {
public:
    const Fine& w;
    Land L, S;                                     // 言語の格子（約60km）と、国の格子（約120km）
    uint32_t seed;
    Rng rng;
    double pop_total = 0;
    std::vector<int64_t> pred;                     // 人の来た道
    Reals arrive, farm;                            // 人と農耕の着いた時 年前（-1 なし）
    int64_t origin = 0;
    std::vector<std::pair<int64_t, double>> centers;       // 農耕の起源（マス、年前）
    Ints lang, node_parent;                        // 5000年前の言語の図と、言語の系統樹
    Reals node_age;
    std::unique_ptr<State> st;
    std::shared_ptr<Ground> ground_;               // 年表が読む土地のデータ（chronicle.h）
    std::shared_ptr<Chronicle> C;
    Ints seats, keep, site;                        // 残った国の席と番号、国の計算のマス → 町を置く細かい点
    std::vector<int32_t> cell, country, lang_fine; // 細かい格子: 属するマス、国、言語
    Ints host;                                     // 国の格子のマス → 領土を決めるマス（-1 なし）
    std::vector<City> city;
    std::vector<Country> countries;

    // geology: 地質の図（tect.npz）。資源と地震の場所に使う。climate: 月ごとの気候（climate.npz）。tick(y): 国の計算の途中の呼び出し
    People(const Fine& w, uint32_t seed, const Store& geology, const Store& climate, Say say, std::function<void(int64_t)> tick);
    void run();
    const Store& before_states();                  // 国の計算の前までを求め、国の計算（nations::begin）に渡すものを返す

private:
    Say say_;
    std::function<void(int64_t)> tick_;
    Store given_;                                  // 国の計算に渡すもの
    Ints farm_src_;
    Mask coast_, shore_;                           // 細かい格子: 海に面した陸、湖に面した陸
    void disperse(), farming(), languages(), inputs(), states(), borders(), sites(), cities(), countries_now();
    Reals noise(int n);
    friend struct Peek;                            // 試験から、段階ごとの値を見る
};
