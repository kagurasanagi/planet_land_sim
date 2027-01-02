// マントルの大きな流れ（planet/mantle.py）。沈んだ板の重さと、底にたまる熱から、次の3つを求める。
//
//   真の極移動: 地殻とマントルがひとまとまりになって、自転軸に対して傾く動き
//   大陸を集める力: 深く沈んだ板がまわりの流れを引き込み、プレートを底から引く
//   超大陸を割る熱: 板の沈んでこない所の底にたまる熱い塊と、大きな大陸の下で熱が逃げにくいために上部マントルにこもる熱
//
//   1. 沈み込んだ板を、沈んだ場所と時刻ごとに覚え、マントルの底まで沈める
//   2. 板の沈んでこない所には熱がたまり、マントルの底に熱い塊ができる（Evans 2003 の、超大陸の下の上昇流）
//      大陸に覆われた所では、海底のように熱が逃げないので、上部マントルが温まる（Gurnis 1988、Coltice et al. 2007）。
//      どちらの熱もマントルの場所ごとに持つので、大陸が動けば熱は置いていかれ、同じ所にとどまればたまる
//   3. 重さの偏りから慣性モーメントを求める。流れが地表と核の境をへこませる分も入れる（Ricard et al. 1993）
//   4. 同じ重さの偏りが起こす流れから、プレートの底を引く力を求める（Conrad & Lithgow-Bertelloni 2002 の slab suction）
//      プレートが動くときのマントルの抵抗も、同じ粘性の層から求める。大きく広がった動きほど、抵抗は小さい（PlateDrag）
//   5. 自転軸は、慣性モーメントが最大になる向きを追いかける。赤道のふくらみが直るのに時間がかかるので、すぐには
//      追いつけない（Ricard et al. 1993、Cambiotti et al. 2011 の式7・8）
// 計算はマントルに固定した座標で行う。R がマントルの座標から、自転軸を z とする座標への回転。
#pragma once
#include <array>
#include <optional>

#include "matrix.h"
#include "mesh.h"

struct MantleParams {
    bool on = true;                 // 真の極移動を起こす
    bool flow = true;               // 深い板がプレートを引く
    double eta_lith = 10;           // 粘性（上部マントルを1とする）。Cambiotti et al. 2011
    double eta_low = 30;
    double eta = 4e20;              // 上部マントルの粘性 Pa s（氷床がとけた後の地面の戻りから 2〜7e20。Kaufmann & Lambeck 2000, 2002）
    double bulge_time = 0.030;      // 上部マントルの粘性が 1e21 のときの、ふくらみが直る時間 Myr（粘性に比例する）
    double deep = 0.14;             // 深い板の重さのうち、プレートを引く力として伝わる割合（今の地球のプレートの速さと向きに合わせた）
    double v_up = 70;               // 板の沈む速さ km/Myr。上部マントル（下部の4.4倍）
    double v_slow = 20;             // これより遅く沈み込む海溝では、板が 670km に届く前にちぎれるとする km/Myr（自分で決めた値）
    double v_low = 16;              // 下部マントル（同上）
    double hot_mass = 1.2e7;        // 底の熱い塊の、軽さの上限 kg/m2（厚さ800km × 15kg/m3。自分で決めた値）
    double hot_time = 150;          // 熱がたまる・冷える時間 Myr（自分で決めた値。Evans は数億年とする）
    double hot_depth = 2500;
    double cover_time = 150;        // 大陸の下に熱がこもる・逃げる時間 Myr（自分で決めた値。Gurnis 1988 は数億年とする）
    double remnant = 0.0082;        // 硬い岩板が古いふくらみを覚えている割合（Calvelage et al. 2025 の値）
    double remnant_time = 100;      // 岩板が入れかわって忘れる時間 Myr（自分で決めた値）
    double t_bulge() const { return bulge_time * eta / 1e21; }               // ふくらみが直る時間 Myr
};

namespace flow4 {                                                            // 層ごとの粘性流体の式。試験からも使う
constexpr double A = 6.371e6, C = 3.480e6, G0 = 9.81, MASS = 5.972e24;
constexpr double BULGE = 1.0712e-3;              // 赤道のふくらみによる慣性モーメントの差（M a^2 を1とする。Cambiotti 2011 式11）
using Mat4 = std::array<std::array<double, 4>, 4>;
// 粘性流体の球殻で、半径 r0 の状態を r1 へつなぐ行列。u = [縦の速さ, 横の速さ, r×縦の応力, r×横の応力]
Mat4 carry(int l, double r0, double r1, double eta_lith, double eta_low);
// 深さごとの「重さの効き方」1 + k。重い物が沈むときの流れで、地表と核の境がへこむ分を差し引いた残りの割合。
// 正なら重い物は赤道へ、負なら極へ動かされる。粘性流体の球殻の釣り合いを、層ごとの厳密解でつないで解く
std::vector<double> excitation(const std::vector<double>& depth_km, double eta_lith = 10, double eta_low = 30, int l = 2);
// 深さ・次数ごとの、1 kg/m2 の重さがプレートの底を引く強さ Pa。表を止めて、流れが表を引く力を解く（Ricard & Vigny 1989 の考え方）。
// 1 kg/m2 は、真上の地表の面積あたりで数える。深い所ほど球の面積が小さいので、その場所の面積あたりの重さは (A/rs)^2 倍になる
struct Traction { std::vector<double> d; std::vector<std::vector<double>> out; };              // 深さ km、次数 × 深さ
Traction traction(double eta_low, int lmax = 12);
// 表を次数 l の形で動かしたときの、マントルの抵抗 Pa s/m。集まる・離れる動きと、ねじれる動き（それぞれ次数 0〜lmax）。
// 次数の小さい（大きく広がった）動きほど、流れが深くまで素直に回るので、面積あたりの抵抗が小さい
struct Resist { std::vector<double> pol, tor; };
Resist resist(double eta_low, double eta, int lmax);
}  // namespace flow4

Mat3 rotation(const Vec3& v);                                                // 回転ベクトル（ラジアン）→ 行列
Mat3 tensor(const std::vector<Vec3>& x, const std::vector<double>& m);       // 単位球面上の質量 m（kg）の慣性モーメント（トレースを除く。M a^2 を1とする）
// 自転軸 n を dt だけ進める。dn/dt = (I n - (n·I n) n) / (ふくらみ × 直る時間)。
// I が一定の間は厳密に解ける（I の固有ベクトルごとに指数で伸び、最後に長さをそろえる）
Vec3 advance(const Vec3& n, const Mat3& I, double dt, double t_bulge);

// 実の球面調和関数（次数 1〜lmax）と、その傾き。平均の2乗を1にそろえる。関数の順は (次数, 位数 -l〜l)
struct Harmonics {
    int count = 0;
    std::vector<int> deg;
    std::vector<double> Y;                       // 点 × 関数
    std::vector<float> dY;                       // 点 × 3 × 関数
    Harmonics(const std::vector<Vec3>& x, int lmax);
    static void at(const Vec3& x, int lmax, double* y);
};

// プレートごとの、マントルの抵抗。
// 抵抗を面積だけで決めると、大きなプレートや、広い範囲がそろった動きを止めすぎる。そこで、プレートの動きを球面調和関数に分け、
// 次数ごとの抵抗（resist）をかけて、トルクに直す（Hager & O'Connell 1981 の考え方）。次数20（幅約2000km）まで数える
class PlateDrag {
public:
    std::vector<int32_t> at;                     // マスごとの、一番近い粗いマス。2つの粗いマスのちょうど真ん中のマスは、丸めでどちらにもなる
    PlateDrag(const Mesh& mesh, double eta_low, double eta, double unit, int lmax = 20, int f = 16);
    // plate: マスごとのプレート番号、ids: 数えるプレート。返り値は 3k×3k で、回転の速さをかけるとトルクになる
    std::vector<double> matrix(const std::vector<int32_t>& plate, const std::vector<int>& ids) const;

private:
    int64_t n_;
    int count_;
    std::vector<float> area_, slope_, turn_;     // 粗いマス × 3 × 関数
    std::vector<double> pol_, tor_;
};

class Mantle {
public:
    MantleParams par;
    const Mesh& m;
    std::vector<Vec3> x;
    Mat3 R = Mat3::eye();                        // マントルの座標 → 自転軸を z とする座標
    struct Slab { double t; std::vector<double> kg; };
    std::vector<Slab> slab;                      // 沈んだ時刻と、マス目ごとの重さ kg
    std::vector<double> hot, warm;               // 底の熱い塊の量 0〜1、大陸に覆われて上部マントルにこもった熱 0〜1
    std::optional<Mat3> fossil;                  // 岩板が覚えている古いふくらみ（マントルの座標）
    std::vector<std::pair<double, Vec3>> track;  // 自転軸の道すじ（マントルの座標）
    Mat3 I, I_slab, I_hot;
    Mat3 lag = outer({0, 0, 1}, {0, 0, 1});      // いまの固い地球のふくらみの向き
    std::vector<float> area;

    explicit Mantle(const MantleParams& par = {}, int f = 16);
    Vec3 axis() const { return R.row(2); }       // マントルの座標での自転軸（R^T z）
    double depth(double age) const;
    // 上部マントルにぶら下がっている板の重さ kg（マントルのマス目ごと）。まだ記録が足りないときは空。
    // 遅い海溝の板は、ゆっくり沈むので長く残る（小アンティル諸島は、遅いのに板が410kmより深くまで届いている）。そこで、v_slow の速さで
    // 670km 沈むのにかかる時間までさかのぼって足す。速い海溝では多く数えすぎるが、使う側で「いっぱい」を上限にする
    std::vector<double> hanging(double t) const;
    std::vector<double> near(const std::vector<double>& a) const;           // となりのマスとならす（標準偏差 約400km）
    // 大陸の下に熱をためる。cover: マントルのマス目ごとの、大陸に覆われているか（0か1）。
    // 半径約2000kmでならすので、小さな大陸の下の熱は横へ逃げ、大きな大陸の内側ほど熱くなる
    void insulate(double dt, const std::vector<double>& cover);
    // この間に沈んだ板（自転軸の座標の位置 cells、重さ kg）を加えて、進める。返り値は自転軸の座標での回転行列
    Mat3 step(double t, double dt, const std::vector<Vec3>& cells, const std::vector<double>& mass);
    Mat3 slabs_since(double t, double since) const;                          // since より後に沈んだ板だけによる慣性モーメント
    // 下部マントルに沈んだ板と熱い塊が、プレートの底を引く力 Pa（マントルの座標、マス目ごとのベクトル）。
    // 上部マントルの板の重さは、海溝でプレートを引く力としてすでに入っているので数えない
    std::vector<Vec3> pull(double t) const;
    // マントルの座標の場を、自転軸の座標の格子 f に写す。ベクトルは向きも回す
    Mesh::Spot look(int f) const;
    std::vector<double> view(const Mesh::Spot& s, const std::vector<double>& v) const;
    std::vector<Vec3> view(const Mesh::Spot& s, const std::vector<Vec3>& v) const;
    double moved(double t0, double t1) const;    // t0 から t1 までに自転軸が動いた道のり（度）
    double shift(double t0, double t1) const;    // t0 と t1 の自転軸の間の角度（度）
    std::vector<Vec3> path(double span = 100) const;                         // これまでの極の道すじ。いまの座標
    // 場所ごとの海面のずれ m を与える行列 Q（ずれ = x^T Q x、自転軸の座標）。
    // 海はすぐ新しい自転軸に合わせた形になるが、固い地球は遅れるので、極から離れていく所で海面が上がる
    Mat3 sea_shift() const;
    // 見るための値（格子 f=64）: 上部にある沈んだ板、下部にある沈んだ板、底の熱い塊。それぞれ 0〜1（planet/debugview.py の mantle_fields）
    struct Fields { std::vector<double> slab, deep, hot; };
    Fields fields(double t) const;

private:
    std::vector<double> depth_, weight_;         // 深さ km ごとの、重さの効き方
    flow4::Traction pull_;
    Harmonics Y_;
    std::vector<double> blur_, blur_sum_;        // 半径約2000kmでならす重み（対称）と、行ごとの合計
    std::vector<double> spread(const std::vector<double>& v) const;
};
