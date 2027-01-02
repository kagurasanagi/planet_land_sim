// プレートテクトニクス（planet/tectonics.py）。
//
// 地殻を「粒子」の集まりで持ち、プレートごとに剛体として回す。粒子の値は移動で混ざらないので、
// 何億年動かしても大陸の形や厚さがぼやけない。格子は、粒子を写し取って隣どうしの関係を調べるのに使う。
//
// 1ステップの流れ
//   1. トルクの釣り合いからプレートの回転を求める（Clennett et al. 2023。スラブの引き、海嶺の押し、マントルの抵抗）
//   2. 粒子を動かし、重なった所は沈み込みか衝突、すき間には新しい海洋地殻を作る
//   3. 火山弧、造山、ホットスポット、地殻の流動で厚さを変える
//   4. アイソスタシーで標高を決め、海水量を一定にして海面を求める
//   5. 侵食と堆積（surface.cpp。history.cpp が呼ぶ）
//   ときどき: 分裂、合体、沈み込みの開始（Cortial et al. 2019 の考え方を広げたもの）
// 長さは km、時間は百万年（Myr）、速さは km/Myr（= mm/年）。
#pragma once
#include <deque>
#include <functional>

#include "json.h"
#include "mantle.h"
#include "npz.h"
#include "rng.h"
#include "why.h"

constexpr int NP = 64;                   // プレート番号の上限
constexpr int NEW_LAND = 255;            // 出身の番号: 後からできた大陸地殻
constexpr double UNIT = 3e15;            // 力の単位を決める抵抗 Pa s/m。1マスにこの抵抗がかかって 1 km/Myr で動くときの力を1とする
constexpr double SIDES = 1.7320508075688772;         // 境界に沿ったマスの辺の向きを足し合わせると、境界の長さ ÷ マスの幅 の√3倍になる
constexpr double RHO_M = 3300, RHO_C = 2830, RHO_O = 2950, RHO_S = 2400, RHO_W = 1030;

struct TectParams {
    int f = 256;
    uint64_t seed = 1;
    double t_total = 1000;               // Myr
    double t_start = 0;                  // 計算を始める時刻。負にすると、0までは慣らし期間になる（出来事に数えない）
    double dt = 1;
    int n_plates = 14;                   // 目標の枚数（大・中のプレート）
    double cont_frac = 0.40;             // 大陸地殻の面積（大陸棚を含む。地球は約40%）
    double crust_km = 34.3;              // 大陸地殻の平均の厚さ km（堆積物を含む）。地球の体積 72億km3 ÷ 広さ 2.10億km2（Cogley 1984、要旨と表の引用だけ確認）
    double water_km3 = 1.362e9;          // 海水と、氷床になっている水の合計（地球と同じ）
    double slab_c = 0.18;                // スラブの重さのうち、プレートを引く割合（今の地球のプレートの速さ・向き・縮む面積に合わせた。Clennett 2023 は 0.2-0.25）
    double suction = 0.25;               // 上側プレートが海溝へ引かれる力（スラブの引きに対する比）
    double friction = 1.2e12;            // 境界のこすれ合い N/m（62 km/Myr のとき。沈み込み帯の面の摩擦 7〜15 MPa × 幅100〜150km。Lamb 2006）
    double collide = 8e12;               // 大陸の衝突の抵抗 N/m（45 km/Myr、両側の地殻の厚さの和が 105km のとき。インドとチベットの見積もり 7〜10e12）
    double vmax = 200;                   // 速さの上限 km/Myr。計算の安全のためで、ふだんは届かない（地球で一番速かったインドは約180）
    double arc_rate = 0.55;              // 火山弧の厚さの増え方 km/Myr（収束 50 km/Myr のとき。海溝1kmあたり73km3/Myr にあたる）
    double orogen_km = 150;              // 衝突で縮む幅の目安 km（標準偏差）。力は山脈の外の内陸まで届く
    double squeeze = 0.35;               // 海溝の背後の大陸が縮む速さの、中立の線を超えた分に対する比（縮んでいる所の中央値 6.3 km/Myr に合わせた）
    double back_km = 230;                // 縮んで厚くなる所の幅
    double eat = 35;                     // 海溝で大陸の縁が削り取られる量。海溝1kmあたり km3/Myr（収束 50 km/Myr のとき）
    double keep_sed = 0.50;              // 沈み込む海底の堆積物のうち、上側のプレートに付け加わる割合
    double start = 0.25;                 // 大陸の縁で沈み込みが始まるとき、はじめにぶら下がっている板の量（いっぱいに沈んだ板に対する比。自分で決めた値）
    double sink = 0.30;                  // 大陸どうしの衝突で、縮んだ地殻のうちマントルへ沈んで失われる割合（ヒマラヤ、ザグロスなどで3割以上。Zhu et al. 2024）
    double crust_flow = 55;              // これより厚い地殻は下部が流れて広がる km（アルプスやザグロスの 50〜55km は保たれ、チベットは高原になる）
    double smear = 10;                   // 地殻の厚さの凸凹がならされる速さ km2/Myr（3億年で約80kmの幅。大西洋の縁は約2億年たっても薄いままなので、小さくした）
    double breakup = 10;                 // 大陸の地殻がこの厚さ km まで薄く伸びたら、割れて海底ができ始める（縁の外側の厚さ。EGU2017-3899）
    double rift_km = 80;                 // 大陸が割れるとき、引き伸ばされて薄くなる幅 km（標準偏差。自分で決めた値）
    double insulate = 0.35;              // 大陸の下にこもった熱の、割れやすさへの効き方（底の熱い塊を1として）
    double rift_cold = 0.08;             // 底に熱のない大陸の割れやすさ（熱が十分なときは 2〜4）
    double fill = 0.8;                   // 大陸の中で止まった裂け目が、マグマと土砂で埋まる速さ km/Myr（自分で決めた値）
    int n_hotspots = 36;
    int erosion_every = 2;               // 何ステップごとに侵食を計算するか
    MantleParams mantle;                 // マントル（真の極移動、大陸を引き寄せる流れ）
};

// 大陸の、堆積物を除いた地殻の厚さ km → 海水の重さを除いた標高 m。今の地球の CRUST1.0 と地形から求めた平均（南極とグリーンランドを除く）。
// 古い大陸は、下のマントルも冷えて重いので、地殻の厚さだけで計算したほどには高くならない（Zoback & Mooney 2003）
inline const std::vector<std::array<float, 2>> CRUST_HEIGHT{{4, -3690}, {11.5, -2620}, {14.5, -2240}, {18, -1740}, {22, -1360}, {26, -940}, {30, -420}, {34, -50}, {38, 170}, {42, 350}, {46, 740}, {51, 1610}, {57, 3270}, {70, 4480}, {90, 7330}};

// GPU の配列と、CPU に読んだ写し。GPU の側が変わると写しは古くなり、次に使うときに読み直す
template <class T> struct Layer {
    Gpu::Buf gpu;
    std::vector<T> cpu;
    bool old = true;
    explicit Layer(const Mesh& m) : gpu(m.zeros<T>()), cpu(m.n) {}
    const std::vector<T>& get() {
        if (old) ::gpu().read(gpu, cpu.data()), old = false;
        return cpu;
    }
    void set(std::vector<T> v) { cpu = std::move(v), ::gpu().write(gpu, cpu.data()), old = false; }
};
// 古くなった写しを、まとめて読み直す。GPU を待つのは1回
template <class... T> void fetch(Layer<T>&... a) {
    std::vector<std::pair<Gpu::Buf, void*>> v;
    ((a.old ? v.push_back({a.gpu, a.cpu.data()}), a.old = false : false), ...);
    if (!v.empty()) gpu().read(v);
}

std::vector<float> fbm(const std::vector<F3>& pts, Rng& rng, double base, int octaves, double gain = 0.55);          // 球面上のなめらかな乱れ（平面波の重ね合わせ。平均0、標準偏差1）
double sea_level(const std::vector<float>& z, const std::vector<float>& area, double vol_km3);                       // 海水の体積が vol_km3 になる水面の高さ m
double biggest(std::vector<float> land, int f);                                                                      // 一番大きいかたまりの割合
std::vector<int32_t> connected(const Mesh& m, const std::vector<int32_t>& v);                                        // 同じ値でつながった領域の番号。一番小さいマスの番号の順に 0, 1, …

class Tectonics {
public:
    TectParams par;
    const Mesh& m;
    Rng rng, rng_lip;
    double t;
    int step_no = 0;
    int64_t cap;                                     // 粒子の数の上限
    struct Parts {
        Gpu::Buf pos, cell, plate;                   // 位置（float3）、マス、プレート（-1 は空き）
        Gpu::Buf kind;                               // 0 海洋 1 大陸
        Gpu::Buf hc, sed;                            // 地殻の厚さ km（堆積物を除く）、堆積物 km
        Gpu::Buf age;                                // 海洋地殻の年齢 Myr
        Gpu::Buf orog, orogt;                        // 最近の造山の強さ km/Myr（移動平均）、最後の造山からの時間 Myr
        Gpu::Buf hard;                               // 侵食されやすさの倍率
        Gpu::Buf fdir;                               // しゅう曲の軸の向き（float3。海では海嶺の向き）
        Gpu::Buf prov;                               // 大陸の出身。0 海、1〜 はじめの大陸のかけら、NEW_LAND 後からできた大陸地殻
        std::vector<Gpu::Buf> with(std::vector<Gpu::Buf> more) const;        // カーネルに渡す順（plates.hlsl の PARTS）
    } p;
    Layer<int32_t> plate, kind, btype, prov;         // 格子に写した値。btype は境界の種類（crust.hlsl の k_boundary）
    Layer<float> hc, sed, age, hard, orog, vn, z;    // vn は近づく速さ km/Myr、z は標高 m（sea からの高さではない）
    Gpu::Buf own;                                    // マスごとの、一番近い粒子

    std::deque<Happening> events;                    // 出来事
    struct Vent { double rate; bool land; Happening* event; };
    std::vector<Vent> vents;                         // 起きたばかりの巨大噴火（次に perils が使うまでためておく）
    Mantle mantle;
    PlateDrag under;
    Mat3 tpw = Mat3::eye();                          // この1ステップの極移動
    double tpw_rate = 0, sea = 0, ice_km3 = 0;       // 極移動の速さ 度/Myr、海面 m、氷床になっている水 km3（水に直した量）
    bool super = false;                              // 超大陸か
    double share = 0, gather = 0;                    // 最大の大陸の割合、集まりぐあい
    std::vector<float> heat, warm;                   // マントルの底の熱い塊 0〜1、大陸の下にこもった熱 0〜1
    std::vector<Vec3> w;                             // プレートの回転 ラジアン/Myr
    std::vector<int32_t> pol, loss;                  // NP×NP。どちらが沈むか（行の側が沈むなら1）、このステップに消えた粒子の数
    std::vector<float> since, young;                 // 衝突が続いている時間、裂けた直後の押し広げる力（1から減る）
    std::vector<float> born;                         // 最後に割れたり合わさったりした時刻
    std::vector<double> size, csize;                 // プレートの広さと、そのうち大陸（マスの数）
    std::vector<Vec3> hot_pos;
    std::vector<double> hot_flux, hot_age, hot_life, hot_head;               // ホットスポットの強さ km/Myr（中心）、年齢、寿命、はじめの噴火の大きさ
    double f_slab, rub, jam, slab_kg, f_ridge;       // 力の換算

    std::function<void(Tectonics&, double)> surface; // 侵食の関数（history.cpp が入れる）
    std::function<void(const Mat3&, double)> moved;  // 粒子を動かした直後に呼ぶ。このときの w が、動かすのに使った速度（Motion が使う）

    explicit Tectonics(const TectParams& par = {});
    Tectonics(const Tectonics&) = delete;
    void step();
    Happening* note(Happening e);                    // 出来事を記録する。慣らし期間の出来事は数えない（nullptr）
    int recent(const std::string& kind, double my) const;                    // この my 百万年に、その種類の出来事があった回数
    void resample();                                 // 粒子を格子に写す
    void update_elevation();
    double closure();                                // 沈み込みと衝突で、このステップに消えた面積 km2/Myr
    double clump();                                  // 一番大きい大陸のかたまりが、大陸全体に占める割合
    Json stats();
    Json event_list() const;                         // 出来事の一覧。場所は経度・緯度。id は起きた順の番号
    Store save();                                    // tect.npz と同じ中身（気候の分は History::save が足す）

    // ---- 途中の計算（試験からも使う） ----
    // ぶら下がっている板の割合 0〜1（長さ700km の板を1とする）のある、境目のマス。all: 計算の始めで、どの海溝にも板がぶら下がっているとする
    struct Hanging { bool all = false; std::vector<int32_t> cell; std::vector<float> share; };
    Hanging hanging();
    // 沈み込める境目の海側のマスと、そこに 700km の板がぶら下がったときの重さ kg。a, b: 沈む側と上側（-1 なら全部）
    struct Edges { std::vector<int32_t> cell; std::vector<double> kg; };
    Edges slab_edges(const std::vector<int32_t>& plate, int a = -1, int b = -1);
    void velocities(std::optional<double> relax = {});
    void pull_under();                               // マントルが、いまのプレートの底に及ぼす力と熱を写し取る
    Gpu::Buf relax(const Gpu::Buf& h, Gpu::Buf h0, Gpu::Buf h1);             // 1ステップぶん、地殻の厚さの凸凹をならした厚さ。h0, h1: 作業用の配列
    // 海のプレートに乗ってきた小さな大陸のかけらを、ぶつかった大陸に付け加える。移したら true
    bool dock(std::vector<int32_t>& plate);
    int split(std::vector<int32_t>& plate, int p, const std::vector<uint8_t>& side);         // プレート p のうち side の部分を新しいプレートにする。番号が足りなければ -1
    void upload_plates();

private:
    friend struct Peek;                              // 試験で、途中の状態を読み書きする（native/test/test_tectonics.cpp）
    Gpu::Buf cnt_, own2_, gap_, slot_, bucket_, dist_, lose_, dead_, dscan_, free_, nrm_, coll_, accr_, thin_, slab_, lostv_, loss_, tow_, left_, er_, tab_, ones_, hang_, torque_, pair_, stat_, hist_, sums_, flag_, turn_, g_w_, g_pol_, g_young_;
    std::vector<Gpu::Buf> tmp_, tmp2_, scan_;
    std::vector<int32_t> s_;                         // NP×NP×5。境界の統計（k_torque の stat）
    double old_ocean_ = 0;                           // 海底のうち、1.5億年より古い割合
    struct Wander {                                  // 続いている速い極移動
        bool on = false;
        double from = 0, to = 0, gap = 1;
        Happening* event = nullptr;
        std::string why;
        struct Pull { double t; why::Pull I; } old;
    } tp_;
    std::vector<Wander::Pull> pull_log_;

    void run(const char* k, const std::vector<Gpu::Buf>& b, const std::vector<Gpu::Num>& n = {}) { gpu().run(k, (uint32_t)m.n, b, n); }
    void run_parts(const char* k, std::vector<Gpu::Buf> b, const std::vector<Gpu::Num>& n = {}) { gpu().run(k, (uint32_t)cap, p.with(std::move(b)), n); }
    Vec3 at(int64_t c) const { return {m.pos[c * 3], m.pos[c * 3 + 1], m.pos[c * 3 + 2]}; }
    void init_world();
    void buckets();
    void owners();
    void boundaries();
    void count_up(const Gpu::Buf& flag, const Gpu::Buf& out, int64_t n);     // 自分より前にある flag の合計
    void move(double dt);
    void carry_events(const Mat3& S, double dt);
    void watch_continents();
    void wander(double dt);
    void wander_log(double t, double run);
    void create();
    void tectonic_growth();
    void hotspots(double dt);
    void set_plate(std::vector<int32_t> plate);
    int new_id(const std::vector<int32_t>& plate, const std::vector<int32_t>& more = {}) const;
    void reset(int i, double t0);
    void reorganize();
    bool rift(std::vector<int32_t>& plate, int n_big, double lack);
    bool start_subduction(std::vector<int32_t>& plate, double want);
    std::vector<int32_t> tidy(std::vector<int32_t> plate);
};
