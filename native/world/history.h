// 大地の歴史の計算全体: プレート、侵食、気候の歴史、生き物、大災害（planet/pipeline.py の前半）
#pragma once
#include "ages.h"
#include "biota.h"
#include "peril.h"
#include "surface.h"
#include "tectonics.h"

constexpr double RUN_IN = 150;             // 慣らし期間 百万年（沈んだ板がマントルの底に届くまでの時間）
constexpr double DENUDATION = 0.054;       // 陸の侵食の速さ mm/年。地球の今の値（川が海へ運ぶ土砂 8km3/年 ÷ 陸の面積）で、岩の風化の基準にする
constexpr double PLATE_AREA = 3.5e6;       // 境界で縮む面積 km2/Myr。地球の今の値（Bird 2003 の公開データを集計）で、二酸化炭素の出る量の基準にする

class History {
public:
    Tectonics T;
    Surface surface;
    Climate clim;
    Ages ages;                             // 太陽・二酸化炭素・氷の歴史
    Life life;                             // 生き物の多様さ
    Perils perils;                         // 生き物を大きく減らす出来事
    double volcano = 1, wear = 1;          // 火山の盛んさ、陸の侵食の速さ（地球の今を1とする）
    // 気候の簡易版の答え（格子 clim.m.f）。平均気温15℃のときの雨 m/年、海面での気温 ℃ と、その緯度ごとの平均（時代ごとの寒暖を足して使う）
    std::vector<double> rain, t0, zonal;

    History(const TectParams& par, const SurfaceParams& sp, double total);
    History(const History&) = delete;
    void step() { T.step(); }
    Json stats();                          // Tectonics::stats に、気候と生き物の値を足したもの
    Store save();                          // tect.npz と同じ中身
    void update_climate();                 // 気候を、いまの大陸で計算し直す

private:
    double last_ = -1e9;                   // 気候を最後に計算した時刻
    Vec3 axis_;
    bool done_ = false;                    // 侵食を一度でも計算したか
    std::vector<why::Era> log_;            // この2000万年の気候の条件（出来事の理由を書くため）
    Gpu::Buf h_, sm_, dsed_, dbase_, p_, t_, tz_, u_;
    void erode(double dt);
    void chronicle(double dt);
};

// 計算を用意する。適当に置いた大陸とプレートから始めるので、マントルに沈んだ板が行きわたるまで慣らしてから、時刻0とする。惑星の設定は HERE を使う
struct Start {
    double run_in = RUN_IN;
    std::function<void(History&)> watch;   // 慣らしの1ステップごとに呼ぶ（途中経過の表示用）
    std::function<void(History&)> begin;   // 動き出す前に呼ぶ
    std::vector<std::pair<std::string, double>> tune;              // 係数の名前と値（試すとき）。TectParams, MantleParams, SurfaceParams の名前
};
std::unique_ptr<History> make_tectonics(int f, uint64_t seed, double total, const Start& how = {});
