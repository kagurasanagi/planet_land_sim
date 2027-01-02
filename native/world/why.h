// 地殻変動の出来事が、なぜ起きたか。起きた時点の計算の値から、短い文にする（planet/why.py）。
// 理由は計算の中での理由で、地球で同じことが起きるときの原因がこれだけという意味ではない
#pragma once
#include <optional>
#include <string>

#include "matrix.h"

struct Happening {                                   // 大地の歴史の出来事。場所（単位ベクトル）はプレートと一緒に動く
    double t = 0;
    std::string kind, text;
    std::optional<Vec3> x;
    std::string why;
    int luck = 0;
    std::optional<double> rate, size, deg;           // 溶岩 km3/年、クレーターの直径 km、極が動いた角度
    std::string then;                                // その後の影響
};

namespace why {
// luck: 起きた時期や場所がどう決まったか
enum Luck {
    RULE,                                            // 条件がそろえば必ず起きる（乱数を使わない）
    CHANCE,                                          // 条件で起きやすさが変わり、時期や場所は乱数で決まる
    DICE,                                            // ほぼ乱数だけで決まる
    EARTH,                                           // 時期を計算せず、地球の年代を借りて決めてある（生き物の節目。life.cpp）
};
std::string span(double my);                         // 百万年 → 「2億2200万年」
double angle(const Vec3& a, const Vec3& b);          // 2つの軸の間の角度（度）。軸なので、向きの正負は区別しない
// 真の極移動。old, now: 動く前と後の、沈んだ板と底の熱い塊による慣性モーメント。fresh: now の板のうち、動く間に沈んだ分。gap: 動く間で一番小さかった、1位と2位の軸の差
struct Pull { Mat3 slab, hot; };
std::string pole(const Pull& old, const Pull& now, const Mat3& fresh, double gap);
std::string merge(double km, double my, double v);
// 分裂。cold, heat, wide: 割れやすさのうち、大陸の広さ、下にたまった熱、プレートの広さによる分
std::string rift(double warm, double share, double cold, double heat, double wide, int plates, int aim, double lack);
std::string crack(double share, double wide, double heat, int plates, int aim, double lack);       // 大陸を通らずに、海のプレートだけが割れたとき
std::string trench(double age, double old, double want);
std::string plume(double heat);
std::string round2(double x);                        // 有効数字2桁
// 氷河時代と全球凍結の前後で、効いた変化
struct Era {
    double t = 0, co2 = 0, volcano = 0, wear = 0;    // ppm、火山と侵食の盛んさ
    double polar = 0, high = 0;                      // 緯度60度より高い所の陸の割合、その陸の平均の高さ m
    double ice = 0, pole = 0, mean = 0;              // 氷の広さ、極が動いた角度、平均気温
    Vec3 axis;
};
std::string climate(const Era& now, const Era& old);
}  // namespace why
double rounded(double x, int digits);                // Python の round(x, digits)
