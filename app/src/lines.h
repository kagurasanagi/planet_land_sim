// 川と街道の線。どちらも、通る点を Catmull-Rom スプラインでつないで、短い線分に分ける
// 線分1つは9個の数: 始点（3）、太さの番号（川は流量 m3/s、街道は負の数）、終点（3）、始点と終点での線の向き（-127〜127 の3つを1つの数に詰める）
#pragma once
#include "util.h"
#include <vector>

namespace atlas {

class Story;
const int LINE = 9, BEND = 6;                                                 // 線分1つの数の個数、川の1区間（rivers の1行）を分ける数

std::vector<float> riverLines(const float* rows, size_t n);                   // rows: 1行10個（始点、途中、終点、流量）

enum RoadRank { NO_ROAD, RUIN, LANE, ROAD, TRUNK };                           // 道なし、荒れた道、支道、街道、幹線
struct RoadNet {
    void build(const Story& s);                                               // 区間ごとの曲線を作る
    // 区間ごとの太さの段階。level: 区間の段階（0 なし、1 荒れた道、2 街道）、own: 領域の国、mass: 領域の人口、seat: 国の都の領域（ないときは -1）
    void rate(const std::vector<uint8_t>& level, const std::vector<uint16_t>& own, const std::vector<float>& mass, const std::vector<int>& seat);
    std::vector<std::vector<float>> line;                                     // 区間ごとの線分
    std::vector<uint8_t> rank;
    std::vector<float> load;                                                  // 区間ごとの、その道で都とつながる人口

private:
    std::vector<int> a, b, at, next;                                          // 区間の両端の節、節ごとの区間の並び
    std::vector<int> cell;                                                    // 節 → 領域
    std::vector<float> km;
};
}  // namespace atlas
