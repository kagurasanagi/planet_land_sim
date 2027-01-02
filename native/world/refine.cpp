// 目的の時代の地形を細かくする（GPU）。
//
// 地殻変動の結果（約30km格子）を 15km → 7.5km と細かくしながら、侵食を計算して谷や平野を刻む。
//   1. 地殻の厚さの増え方から隆起の速さを決める
//   2. しゅう曲の向きにそろった起伏（山地）、海嶺に平行な起伏（海底）、弱い不規則な起伏を加える
//   3. 1300万年ぶんの侵食。削れて軽くなった分は、まわり約100kmがゆっくり浮き上がる（アイソスタシー）
//   4. 氷期と間氷期を10回くり返す。氷期は寒く、氷床になった水の分だけ海面が下がる（ages.cpp で求めた深さ）。
//      U字谷・フィヨルド・氷河湖・溺れ谷ができる
#include "refine.h"

#include <format>
#include <numbers>

#include "climate.h"
#include "label.h"
#include "npz.h"
#include "setting.h"

Gpu::Buf Transfer::up(Gpu::Buf a, int f, int f2) {
    for (; f < f2; f *= 2) {
        auto& par = par_[f];
        if (!par) par = gpu().array(fine_table(f));
        auto b = gpu().buffer(par.bytes / 2);
        gpu().run("k_up", (uint32_t)(b.bytes / 4), {par, a, b});
        a = b;
    }
    return a;
}
Gpu::Buf Transfer::down(Gpu::Buf a, int f, int f2) {
    for (; f > f2; f /= 2) {
        auto& idx = idx_[f];
        if (!idx) idx = gpu().array(coarse_ids(f));
        auto b = gpu().buffer(idx.bytes);
        gpu().run("k_down", (uint32_t)(b.bytes / 4), {idx, get_mesh(f).g_nb, a, b});
        a = b;
    }
    return a;
}

Gpu::Buf smooth(const Mesh& m, const Gpu::Buf& from, int n) {
    auto a = m.zeros(), b = m.zeros();
    gpu().copy(a, from);
    for (int k = 0; k < n; k++) gpu().run("k_smooth", (uint32_t)m.n, {m.g_nb, a, b}), std::swap(a, b);
    return a;
}

namespace {
constexpr double RHO_M = 3300, RHO_C = 2830, RHO_S = 2400, RHO_W = 1030;          // マントル、大陸地殻、堆積物、海水の密度 kg/m3

// Warp の rand_init と randn（Box-Muller）。log と cos は GPU ごとに少し違うので、CPU で計算する
uint32_t pcg(uint32_t s) {
    const uint32_t b = s * 747796405u + 2891336453u, c = ((b >> ((b >> 28) + 4)) ^ b) * 277803737u;
    return (c >> 22) ^ c;
}
std::vector<float> white(uint32_t seed, int64_t n) {
    std::vector<float> r(n);
    parallel(n, [&](int64_t from, int64_t to) {
        for (int64_t i = from; i < to; i++) {
            const uint32_t a = pcg(pcg(seed + pcg((uint32_t)i))), b = pcg(a);
            const float u = (float)(a >> 8) * (1.0f / 16777216.0f), v = (float)(b >> 8) * (1.0f / 16777216.0f);
            r[i] = std::sqrt(-2.0f * std::log(u + 5.96e-8f)) * std::cos(2.0f * std::numbers::pi_v<float> * v);
        }
    });
    return r;
}
float deviation(const Gpu::Buf& b) {
    auto v = gpu().list<float>(b);
    const float mid = np_mean(v);
    for (float& x : v) x = (x - mid) * (x - mid);
    return std::sqrt(np_mean(v));
}
}  // namespace

Refiner::Refiner(const Store& d, uint32_t seed, double land, Say say) : f((int)d.at("f").at(0)), seed_(seed), land_(land), say_(std::move(say)) {
    const Mesh& m = get_mesh(f);
    auto get = [&](const char* k) { return as_list<float>(d.at(k)); };
    const auto kind = as_list<int32_t>(d.at("c_kind"));
    const double sea = d.at("sea").at(0);
    auto h = get("c_z"), hd = get("c_hard"), sd = get("c_sed"), og = get("c_orog"), ot = get("orogt"), age = get("c_age");
    std::vector<float> is(kind.begin(), kind.end());
    for (float& v : h) v = (float)(v - sea);
    // 粗い格子の1マスごとのがたつきを、低い所だけ軽くならす
    auto zs = gpu().list<float>(smooth(m, gpu().array(h), 2));
    for (int64_t c = 0; c < m.n; c++) {
        const float w = kind[c] == 1 ? std::clamp(1.0f - std::abs(h[c]) / 1500.0f, 0.0f, 1.0f) : 0.0f;
        h[c] = h[c] * (1 - w) + zs[c] * w;
        hd[c] *= 0.22f + 0.9f * std::exp(-ot[c] / 90.0f);
        sd[c] *= 1000;
        og[c] = kind[c] == 1 ? std::clamp(og[c], 0.0f, 2.5f) * 1000.0f * (float)(RHO_M - RHO_C) / (float)RHO_M * 1e-6f : 0.0f;
        if (kind[c] != 0) age[c] = 200;
        if (kind[c] != 1) ot[c] = 500;
    }
    auto& g = gpu();
    z = g.array(h), hard = g.array(hd), sed = g.array(sd), up = smooth(m, g.array(og), 2), kind_ = g.array(is), age_ = g.array(age), orogt_ = g.array(ot);
    fdir_ = get("fdir");
}

void Refiner::grow(int f2, double amp) {
    auto& g = gpu();
    for (auto* b : {&z, &hard, &sed, &up, &age_, &orogt_, &kind_}) *b = tr_.up(*b, f, f2);
    fdir_ = to_mesh(std::move(fdir_), f, f2, 3);
    const Mesh& m = get_mesh(f = f2);
    parallel(m.n, [&](int64_t from, int64_t to) {                      // 球面にそった向きにする
        for (int64_t c = from; c < to; c++) {
            float* d = &fdir_[c * 3];
            const double* p = &m.pos[c * 3];
            const double s = d[0] * p[0] + d[1] * p[1] + d[2] * p[2];
            for (int k = 0; k < 3; k++) d[k] = (float)(d[k] - p[k] * s);
            const float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-9f;
            for (int k = 0; k < 3; k++) d[k] /= l;
        }
    });
    const uint32_t n = (uint32_t)m.n;
    auto dir = g.array(fdir_), fold = smooth(m, g.array(white(seed_ * 7919u + f2, m.n)), 1), b = m.zeros();
    for (int k = 0; k < 9; k++) g.run("k_along", n, {m.g_pos, m.g_nb, dir, fold, b}), std::swap(fold, b);
    g.run("k_noise", n, {m.g_pos, b}, {(int32_t)(seed_ * 31u + f2), f2 / 14.0, 4, 0.62});
    g.run("k_relief", n, {z, kind_, up, orogt_, age_, fold, b}, {amp, deviation(fold), deviation(b)});
    SurfaceParams par;
    par.k_river *= (float)HERE.erosion, par.s_crit = f2 <= 512 ? 0.13f : 0.17f;
    surface_.reset();                                                  // 前の格子の分のメモリーを空けてから、作り直す
    surface_.emplace(m, par);
}

// 陸が少なすぎるときは、陸の割合が land になるまで海面を下げる。
// 大陸の平らな所は、長い侵食で海面すれすれにそろっている。そのため海面が200mほど動くだけで陸の広さは大きく変わる
// （地球でも、白亜紀の海面は今より200mほど高く、陸が狭かった）。この後の1300万年は海面を動かさない
// （海にたまる土砂と、沈み込みで減る土砂がつり合っているとみなす）。
void Refiner::set_sea(double max_drop) {
    const Mesh& m = get_mesh(f);
    auto h = gpu().list<float>(z), sd = gpu().list<float>(sed);
    const auto order = np_argsort(m.n, [&](int64_t c) { return -h[c]; });
    const float all = np_sum(m.area);
    size_t k = 0;
    for (float s = 0; k + 1 < order.size(); k++)                       // 高い所から順に足して、land に届く所
        if ((s += m.area[order[k]]) / all >= (float)land_) break;
    const float s = (float)clip(h[order[k]], -max_drop, 0);
    std::vector<int32_t> sea(m.n);
    for (int64_t c = 0; c < m.n; c++) h[c] -= s, sea[c] = h[c] <= 0;
    // 大陸に囲まれた小さく深い穴（消えた海の残り）は、まわりからの土砂で埋まっているとみなす
    auto b = gpu().array(sea);
    drop_small(m, b, (int)(4e5 / (4 * M_PI * R_KM * R_KM / m.n)));
    sea = gpu().list<int32_t>(b);
    for (int64_t c = 0; c < m.n; c++)
        if (h[c] < 0 && !sea[c]) {
            const float top = 60 * std::tanh(h[c] / 60);
            sd[c] += top - h[c], h[c] = top;
        }
    gpu().write(sed, sd.data()), gpu().write(z, h.data());
    if (say_) say_(std::format("海面を {:.0f}m 下げた。海水の量 {:.3e} km3", -s, water()));
}

double Refiner::water() {
    const Mesh& m = get_mesh(f);
    auto h = gpu().list<float>(z);
    for (int64_t c = 0; c < m.n; c++) h[c] = std::max(-h[c], 0.0f) / 1000 * m.area[c];
    return np_sum(h) * (float)(R_KM * R_KM);
}
double Refiner::land_at(double sea) {
    const Mesh& m = get_mesh(f);
    auto h = gpu().list<float>(z);
    double a = 0, all = 0;
    for (int64_t c = 0; c < m.n; c++) all += m.area[c], a += h[c] > (float)sea ? m.area[c] : 0;
    return a / all;
}
double Refiner::land_frac() { return land_at(0); }

void Refiner::climate(int fc, double warm) {
    auto& g = gpu();
    Climate clim(here(fc));
    auto zc = g.list<float>(tr_.down(z, f, fc));
    Mask sea(zc.size());
    for (size_t c = 0; c < zc.size(); c++) sea[c] = zc[c] <= 0;
    auto a = coarse_annual(clim, zc, sea, warm);
    for (float& v : a.p) v = std::max(v, 0.01f);
    for (float& v : zc) v = std::max(v, 0.0f);
    p = tr_.up(g.array(a.p), fc, f), t = tr_.up(g.array(a.t), fc, f), tz = tr_.up(g.array(zc), fc, f);
    std::vector<float> u((float*)a.u.data(), (float*)(a.u.data() + a.u.size()));
    wind_ = g.array(to_mesh(std::move(u), fc, f, 3));
}

void Refiner::evolve(double dt, int steps, double cool, double sea, int ice_iters) {
    auto& g = gpu();
    const Mesh &m = get_mesh(f), &c = get_mesh(256);
    const double cells = 30.0 / m.dx_km;
    auto iso = m.zeros();
    for (int k = 0; k < steps; k++) {
        auto [dz, dep] = surface_->step({.z = z, .sea = (float)sea, .dt = dt, .precip = p, .tmean = t, .tz = tz, .wind = wind_, .hard = hard, .sed = sed,
                                         .cool = (float)cool, .ice_iters = ice_iters, .marine_iters = (int)(30 * cells), .wind_iters = (int)(8 * cells)});
        g.run("k_isos", (uint32_t)m.n, {dz, dep, iso}, {RHO_C / RHO_M, (RHO_S - RHO_W) / RHO_M});
        auto back = tr_.up(smooth(c, tr_.down(iso, f, 256), 10), 256, f);
        g.run("k_update", (uint32_t)m.n, {z, dz, dep, back, up, sed}, {dt});
    }
}

Refiner refine(const Store& d, uint32_t seed, int f_end, double land, Say say, OnFrame show) {
    Refiner r(d, seed, land, say);
    auto get = [&](const char* k, double other) { return d.count(k) ? d.at(k).at(0) : other; };
    auto tell = [&](const std::string& s) { if (say) say(s); };
    auto land_now = [&] { return std::format("{}", std::round(r.land_frac() * 1000) / 1000); };
    auto frame = [&](const std::string& head, double cool, double sea) { if (show) show(r, head, cool, sea); };
    r.drop = get("drop", 120);
    const double cool = 7.0 * get("chill", 6.2) / 6.2;                 // 氷期の冷え込み ℃（地球の最寒期を7℃とする。暖かい時代には小さい）
    const double warm = get("warm", 0);                                // 目的の時代が、地球の今よりどれだけ暖かいか ℃
    r.grow(512);
    r.set_sea();
    r.climate(64, 2.0 + warm);
    frame("1300万年前", 0, 0);
    tell(std::format("15km格子 {}", get_mesh(512).n));
    for (int k = 0; k < 2; k++) {
        for (int j = 0; j < 5; j++) {
            r.evolve(5e5, 2);
            frame(std::format("{}万年前", 1300 - 100 * (5 * k + j + 1)), 0, 0);
        }
        if (k == 0) r.climate(64, 1.0 + warm);
    }
    tell("1000万年の侵食が終わり。陸 " + land_now());
    if (f_end > 512) {
        r.grow(f_end, 0.6);
        tell(std::format("7.5km格子 {}", get_mesh(f_end).n));
        r.climate(128, 0.5 + warm);
        r.evolve(2.5e5, 12);
        tell("300万年の侵食が終わり。陸 " + land_now());
    }
    r.climate(128, warm);
    for (int k = 0; k < 10; k++) {                                     // 氷期（8万年）と間氷期（2万年）
        r.evolve(8e4, 1, cool, -r.drop, 100);
        frame(std::format("{}万年前（氷期）", 100 - 10 * k - 8), cool, -r.drop);
        r.evolve(2e4, 1);
        frame(k < 9 ? std::format("{}万年前（間氷期）", 90 - 10 * k) : "現在（間氷期）", 0, 0);
    }
    tell("氷期のくり返しが終わり。陸 " + land_now());
    return r;
}

Store run_terrain(const Store& tect, uint32_t seed, int f_end, double land, Say say, OnFrame show) {
    Refiner r = refine(tect, seed, f_end, land, std::move(say), std::move(show));
    auto get = [](const Gpu::Buf& b) { return make_array(gpu().list<float>(b)); };
    return {{"f", make_scalar<int64_t>(r.f)}, {"z", get(r.z)}, {"sed", get(r.sed)}, {"hard", get(r.hard)}, {"up", get(r.up)},
            {"water_km3", make_scalar(r.water())}, {"drop", make_scalar(r.drop)}, {"co2", make_scalar(tect.count("co2") ? tect.at("co2").at(0) : 280.0)}};
}
