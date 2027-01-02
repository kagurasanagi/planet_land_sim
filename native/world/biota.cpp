// 大地の歴史に重ねて見せる、生き物の歴史（大陸の動きには影響しない）
//   生きた地表 : 気温に対して雨が足りるかを、ケッペンの気候区分の乾燥限界で測り、その時代の植物が生えられる所だけを緑にする
//   多様さ     : 海の動物（化石に残る、貝やサンゴなどの属の数）。浅い海の広さで決まる上限へ向かって増え、大きな災害（peril.cpp）のたびに減る。
//                陸の動物、植物、プランクトン、微生物は数えていない
// 生き物の年代（植物の上陸など）は、地球の年代をそのまま借りている。計算で出したものではない
#include "biota.h"

#include <cmath>

#include "curve.h"
#include "num.h"

namespace {
// 目的の時代から数えた年代（百万年前）ごとの節目。地球の化石の記録から借りた
struct Step { double ago; const char *text, *why; };
constexpr Step STEPS[] = {{ANIMALS, "動物が海で増え始める", "骨や殻をもつ大きな動物が現れる節目。生物多様性は、ここから数え始める"},
                          {PLANTS, "植物が陸に上がる", "背の低い植物が、低く湿った土地に広がる節目。根と土の酸で岩の風化が速まり、二酸化炭素が減っていく"},
                          {FORESTS, "最初の森ができる", "幹と深い根をもつ木が現れる節目。川や海に近い湿った土地が森になる"},
                          {SEEDS, "種子植物が内陸へ広がり始める", "水辺から離れても増えられる種子が現れる節目。乾いた内陸と高地も、少しずつ緑になる"}};
constexpr const char* BORROWED = "。時期は計算せず、地球の化石の年代を借りている";
// 植物の広がり方: 何百万年前に、(おおう割合の上限, 生えられる雨の下限 m/年, 生えられる高さの目安 m)。節目の間は、なめらかにつなぐ（広がりきる年代と値は、自分で決めた）
const std::vector<double> SPREAD{-PLANTS, -430, -FORESTS, -SEEDS, -300}, DENSE{0.0, 0.25, 0.60, 0.80, 1.0}, DRY{1.2, 0.8, 0.45, 0.25, -0.5}, TOP{150, 400, 1000, 1700, 4500};

constexpr double GROW = 0.12;                      // 増える速さ /Myr（大量絶滅から約2千万年で戻るように決めた値）
constexpr double LAND_HALF = 0.5;                  // 上限は、面積の比の0.25乗（種と面積の関係）を、さらに弱めたもの
constexpr double REFUGE = 0.15;                    // 全球凍結の間は、多様さの上限がこの倍率になる（氷の割れ目や温泉のまわりだけ。自分で決めた）

// 雨の足り方。T: 年平均気温 ℃、P: 年降水量 m。
// ケッペンの気候区分の乾燥限界 20(T+7) mm/年（雨が一年を通して降るとき）を1とする。0.5より下は砂漠、1までは草原と低木、上は森
double wetness(double T, double P) { return P / (0.02 * std::max(T + 7, 3.0)); }
}  // namespace

Flora::Flora(double ago) : dens(curve::interp(-ago, SPREAD, DENSE)), dry(curve::interp(-ago, SPREAD, DRY)), top(curve::interp(-ago, SPREAD, TOP)) {}
double Flora::green(double T, double P, double z) const {
    return dens * clip((wetness(T, P) - 0.15) / 0.75, 0, 1) * clip((T + 17) / 7, 0, 1) * clip((P - dry) / 0.5, 0, 1) * clip(1.5 - z / top, 0, 1);
}
double green(double T, double P, double z, double ago) { return Flora(ago).green(T, P, z); }

// 巨大噴火の速さ → 絶滅する属の割合（Green et al. 2022 の回帰式 E = 4.73 + 21.02 R）
double extinction(double km3) { return clip((4.73 + 21.02 * km3) / 100.0, 0, 0.96); }

std::vector<Life::News> Life::news(double t) {
    std::vector<News> r;
    for (; seen_ < std::size(STEPS) && total - STEPS[seen_].ago <= t; seen_++) r.push_back({total - STEPS[seen_].ago, STEPS[seen_].text, std::string(STEPS[seen_].why) + BORROWED});
    return r;
}

double Life::step(double t, double dt, double shelf, double lost, bool frozen) {
    if (total - t > ANIMALS) return 0;
    if (n == 0) n = 0.05;
    const double k = std::pow(std::max(shelf, 0.05), 0.25 * LAND_HALF) * (frozen ? REFUGE : 1.0);
    n = k / (1 + (k / n - 1) * std::exp(-GROW * dt));       // n' = GROW n (1 - n/k) の解。上限が急に下がっても、下から行き過ぎない
    n *= 1 - lost;
    return n;
}
