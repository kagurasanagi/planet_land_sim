// 気候・氷床・植生・川・湖・湿地（planet/world.py）
#pragma once
#include "refine.h"
#include "climate.h"
#include "ice.h"

struct Built { Store world, climate; };            // world.npz と climate.npz と同じ中身
Built run_world(const Store& terrain, Say say);

// ---- 中の計算（試験と、地球の地形での確かめのために出してある） ----
// 植生の番号
namespace biomes {
enum { SEA, RAIN_FOREST, MONSOON_FOREST, SAVANNA, WARM_FOREST, LEAF_FOREST, MIXED_FOREST, NEEDLE_FOREST, TAIGA, COLD_MIXED, COLD_LEAF, SHRUB, WARM_GRASS, STEPPE, TUNDRA, HOT_DESERT, SEMI_DESERT, POLAR_DESERT, ICE_SHEET, COUNT };
constexpr const char* NAME[COUNT] = {"海", "熱帯雨林", "熱帯季節林", "サバンナ・熱帯乾燥林", "照葉樹林・暖温帯林", "温帯落葉樹林", "冷温帯混交林", "冷温帯針葉樹林", "タイガ", "寒冷混交林", "寒冷落葉樹林",
                                            "乾燥低木林", "暖かい草原", "冷涼な草原（ステップ）", "ツンドラ", "高温砂漠", "半砂漠", "極地砂漠", "氷床"};
}  // namespace biomes
struct Pft { float tc_min, tc_max, gdd0, gdd5, tw_min, wet_min, wet_max, order; };       // 植物の型: 寒い月の気温（下と上の限界）、暖かさの合計、暖かい月の気温、水分、優位の順
extern const std::array<Pft, 14> PFT;
struct Combo { int32_t order, bits, biome; };      // (優位の順, 現れた型のビット) → 植生の番号
extern const std::array<Combo, 18> COMBO;

struct Monthly {                                   // 月ごとの海面気温 ℃、雨 mm/日、水蒸気を運ぶ風 m/s、気圧 hPa（月 × マス、格子 f）と、海流（格子64）
    int f = 128;
    std::vector<float> T_sl, P, U, slp;
    std::vector<double> psi;
};
Monthly monthly_climate(Transfer& tr, const Gpu::Buf& z, int f, int fc = 128, const ClimateParams& par = {});

// 気候のもとでの氷の厚さ m（格子 f）を、years 年進める。h0: はじめの厚さ（空なら0）、slide: 底のすべり
std::vector<float> ice_years(const std::vector<float>& bed, const Monthly& clim, int f, double years, const std::vector<float>& h0 = {}, double slide = SLIDE);
// 細かい格子で氷に覆われる所。h: 格子 fh の氷の厚さ。広さは h の氷と同じにする。rise: 高さの差が縁の帯の幅いっぱいに効く m（自分で決めた値）
Mask ice_cover(const Mesh& m, Transfer& tr, const std::vector<float>& z, const std::vector<float>& h, int fh, double rise = 200);

struct Plants { Gpu::Buf biome, bio, runoff; };    // 植生（int）、10の指標 × マス（world.hlsl の k_biome）、流出 mm/年
Plants vegetation(const Mesh& m, Transfer& tr, const Monthly& clim, const Gpu::Buf& z, const Gpu::Buf& zref, const Gpu::Buf& base, const Gpu::Buf& ice, const ClimateParams& par = {});

struct Water { std::vector<float> q, lake, acc, zfill; Mask salt; std::vector<int32_t> rec; };       // 流量 m3/秒、湖の水深 m、流域 km2、水面の高さ m、塩湖、行き先
// zs: 氷を含む地表の高さ m、base: 海なら1、runoff・pet・rain: 流出・蒸発できる量・雨 mm/年
Water rivers_and_lakes(const Mesh& m, const std::vector<float>& zs, const std::vector<int32_t>& base, const std::vector<float>& runoff, const std::vector<float>& pet, const std::vector<float>& rain, double min_depth = 3);
// 湿地。平らで水が集まり、乾きすぎない所を、陸の約6%（地球と同じくらい）になるまで選ぶ。gdd5: 暖かさの合計、aet: 乾き具合（蒸発散の比）
Mask wetlands(const Mesh& m, const std::vector<float>& z, const std::vector<int32_t>& biome, const float* gdd5, const float* aet, const Water& h, double share = 0.06);
