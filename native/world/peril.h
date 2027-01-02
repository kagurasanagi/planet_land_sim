// 生き物を大きく減らす出来事: 巨大噴火による急な温暖化、急な寒冷化と全球凍結、小惑星の衝突、近くの超新星、ガンマ線バースト（planet/peril.py）。
//
//   1. 大陸の巨大噴火 : 消える割合は、噴火の速さとの統計（Green et al. 2022、biota.h の extinction）。
//      噴き出した二酸化炭素で気温がどれだけ上がるかは、その時代の太陽と大陸で、気温の式を解いて求める
//   2. 急な寒冷化     : 氷河時代に入り、はじめての氷期で冷えた幅が大きいほど減る（Kaiho 2022: 全球平均で約7℃を超えると、属の35%以上）
//   3. 小惑星の衝突   : 直径5kmを超えるものが10億年に約25回（Nesvorny et al. 2021）。大きさと、落ちた場所の岩で、減り方が変わる
//   4. 超新星         : 20パーセク（約65光年）以内で10億年に約2.5回（Quintana et al. 2025）。オゾン層が薄くなり、紫外線が強まる
//   5. ガンマ線バースト: 地球に届くエネルギーごとの回数は Piran & Jimenez 2014、オゾンの減り方は Thomas et al. 2005
//   6. 恒星の接近     : 3000天文単位以内で10億年に約4回（Bailer-Jones et al. 2018 の 1パーセク以内の回数から）。彗星が乱され、しばらく衝突が増える
// どれも数十万年より短く、地質時代の1ステップ（200万年）の間に元へ戻る。そこで、長期の気候と大陸の動きには影響させず、
// 生き物の多様さと記録だけを変える。乱数も専用のものを使う。
// 回数は論文の値だが、「どれだけ起きれば何割が消えるか」には確かな式がない。「自分で決めた」と書いた値は、地球の実例に合うように決めた仮のもの。
// 消える割合は、化石がよく残る海の動物の属で数える（biota.h）。陸の生き物は数えていない
#pragma once
#include <functional>

#include "rng.h"
#include "why.h"

namespace peril {
constexpr double FREEZE = 0.75;                      // 全球凍結で消える割合。動物がいる時代の実例はないので、自分で決めた
enum class Rock { thick, land, sea };                // 落ちた場所: 厚い堆積岩、古く硬い岩、海
std::string rank(double r);                          // 噴火の規模の呼び名。r: 溶岩 km3/年
double gas(double r);                                // 噴火で大気に増える二酸化炭素 ppm
double airless(double warm);                         // 海の酸素が減る割合。warm: 上がった気温の全球平均 ℃
double shiver(double cool);                          // 急な寒冷化で消える属の割合。cool: 下がった気温の全球平均 ℃
double crater(double d);                             // クレーターの直径 km。d: 小惑星の直径 km
double strike(double d, Rock rock);                  // 衝突で消える属の割合
double ozone_nova(double pc);                        // 超新星で減るオゾンの割合（全球平均）。pc: 距離 パーセク
double ozone_burst(double kj);                       // ガンマ線バーストで減るオゾンの割合（全球平均）。kj: 届いたエネルギー kJ/m2
double scorch(double ozone, double near = 1);        // 紫外線で消える属の割合

struct Ground { double z; bool land; double sed; };  // 海面からの高さ m、大陸地殻か、堆積物 km
struct Scene {                                       // 出来事の計算に渡す、惑星の様子
    double t, total;                                 // いまの時刻と、歴史の長さ 百万年
    double co2 = 280;
    bool frozen = false;
    std::function<double(double)> probe;             // 二酸化炭素が急に増えたときの、気温の変わり方（Ages::probe）
    std::function<Ground(const Vec3&)> at;           // その向きの地面
    std::function<Happening*(Happening)> note;       // 出来事を記録する。慣らし期間なら nullptr
};
}  // namespace peril

// 時刻を進めながら、上の出来事を起こす。消える割合をためておき、History（history.cpp）が生き物の多様さから引く
class Perils {
public:
    Rng rng;
    std::vector<std::pair<double, std::string>> toll;              // この回に効いた原因: 消える割合と、理由の文
    std::vector<double> comets;                                    // 恒星の接近で乱され、これから落ちてくる彗星の時刻
    double jolt = 0, puff = 0;                                     // 記録と記録の間で一番大きい、短い気温の変化 ℃ と、二酸化炭素の頂点 ppm

    explicit Perils(uint64_t seed) : rng({seed + 7002}) {}
    void hit(double share, std::string text);
    std::pair<double, std::string> take();                         // 消える割合の合計と、大量絶滅のときの理由の文
    void erupt(const peril::Scene& s, double r, bool land, Happening* event);                   // 巨大噴火。r: 溶岩 km3/年、land: 大陸の上か、event: 記録（小さい噴火は nullptr）
    void impact(const peril::Scene& s, double t, bool comet = false);
    void nova(const peril::Scene& s, double t);
    void burst(const peril::Scene& s, double t);
    void visitor(const peril::Scene& s, double t);                 // 恒星の接近
    void step(const peril::Scene& s, double dt);                   // s.t までの dt 百万年に起きた、宇宙からの出来事
    static std::string then(const std::string& text, double share, bool alive);                // その後の影響の文

private:
    void jump(double dT, double co2 = 0);
};
