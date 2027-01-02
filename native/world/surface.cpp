// 地表の侵食・運搬・堆積（GPU）。地殻変動の時代（粗い格子）と、最後の細かい地形づくりの両方で使う。
//
//   河川        : ストリームパワー則＋堆積（Yuan et al. 2019）。マスより細かい谷の高低差も入れるので、格子の細かさで強さを変えない
//   氷河        : 氷の流量で書いたストリームパワー則（Hergarten 2021、Deal & Prasicek 2021）
//   斜面        : 拡散（土壌の匍匐）と、限界勾配を超えた分の崩落（地すべり）
//   海岸        : 波による削剥。沖に開けた岸ほど強い
//   風          : 乾いた土地の砂を吹き払い、風下に積もらせる（砂丘・黄土）
//   化学的風化  : 雨と気温で岩が溶ける。溶けた分の一部は暖かい浅い海で石灰岩になる
//   海          : 河口からの土砂が大陸棚を埋め、斜面を下って深海へ広がる（混濁流）
// 標高は m、時間は年、土砂の量は km2・m（= 1000 m3 × 1000）。
#include "surface.h"

#include "label.h"

Surface::Surface(const Mesh& mesh, SurfaceParams p) : m(mesh), par(p), flow(mesh), base(mesh.zeros<int32_t>()), area(flow.area_km2) {
    for (auto* b : {&dz, &t0, &t1, &qi, &temp_, &zs_, &z1_, &z2_, &t2_, &kq_, &ga_, &gam_, &qs_}) *b = m.zeros();
}

std::pair<Gpu::Buf, Gpu::Buf> Surface::step(const In& in) {
    auto& g = gpu();
    const double dkm = m.dx_km;
    run("k_prep", {in.z, base}, {in.sea});
    drop_small(m, base, std::max(3, (int)(par.min_sea_km2 / (dkm * dkm * 0.866))));                     // 内陸の低地は海ではなく盆地や湖
    run("k_water_level", {in.z, base, zs_}, {in.sea});
    flow.route(zs_, base);
    {   // 川と氷の侵食。GPU のメモリーを減らすため、まだ使っていない配列に途中の値を置く
        auto runoff = t2_, ice = t1, acc = z1_, q = z2_;
        run("k_climate", {in.precip, in.tmean, in.z, in.tz, area, base, runoff, ice, temp_}, {in.cool, in.lapse});
        flow.accumulate(area, acc), flow.accumulate(runoff, q);
        g.fill(qi);
        for (int k = 0; k < in.ice_iters; k++) run("k_iceflux", {m.g_nb, flow.rec, ice, qi, t0}), std::swap(qi, t0);
        run("k_erodibility", {q, qi, acc, area, in.hard, in.sed, runoff, kq_, ga_, gam_}, {par.k_river, par.k_ice, par.g_dep, par.valley * std::max(std::log(dkm / par.head_km), 0.0)});
        flow.erode(zs_, kq_, ga_, gam_, in.dt, in.phi, z1_, qs_);
    }
    // 斜面
    for (int k = 0; k < 3; k++) run("k_hill", {z1_, base, m.g_pos, m.g_nb, m.g_wid, m.g_area, z2_}, {par.diff * dkm * 40.0, par.s_crit, in.dt / 3 * in.phi}), std::swap(z1_, z2_);
    g.copy(dz, z1_);
    run("k_add", {dz, zs_}, {-1.0});
    run("k_scale", {dz}, {1.0 / in.phi});              // 標高の変化 → 岩の厚さの変化

    // ここから先は flow と、川の侵食の強さの配列を使わないので、置き場所に使う
    auto mar = kq_, dep = ga_, dep2 = gam_, to = flow.spare[0], room = flow.spare[1];
    {   // 風と化学的風化
        auto e = t2_, a = t0, b = t1, pass = flow.spare[2], tot = g.buffer(2 * 8);
        g.fill(mar);
        run("k_wind0", {in.precip, temp_, in.wind, base, qi, in.hard, e}, {par.wind});
        run("k_dust0", {m.g_pos, m.g_nb, in.wind, in.precip, pass}, {dkm});
        g.copy(a, e);
        for (int k = 0; k < in.wind_iters; k++) run("k_dust", {m.g_pos, m.g_nb, in.wind, e, pass, a, b}), std::swap(a, b);
        run("k_dust_sum", {a, e, in.precip, area, tot}, {dkm});
        run("k_wind1", {a, e, in.precip, base, temp_, in.hard, dz, mar, area, tot}, {dkm, in.dt, par.chem});
    }
    {   // 海岸
        auto a = t1, b = t2_;
        run("k_one", {base, a});
        for (int k = std::max(2, (int)(200 / dkm)); k--;) run("k_fetch", {base, m.g_nb, a, b}), std::swap(a, b);
        g.fill(b);
        run("k_coast", {in.z, base, m.g_nb, a, in.hard, b}, {in.sea, par.wave / (dkm * 1000.0) * in.dt});
        run("k_add", {dz, b}, {1.0});
        run("k_scale", {b}, {-1.0});
        run("k_marine_src", {qs_, base, b, area, m.g_nb, mar});
    }
    // 海の堆積
    auto dist = t0, s1 = z2_;
    run("k_dist_init", {base, dist});
    for (int k = (int)std::min(500 / dkm, 70.0) + 1; k--;) run("k_coastdist", {m.g_pos, m.g_nb, dist, s1}), std::swap(dist, s1);
    g.fill(dep);
    auto [shut, seas] = closed_seas();
    run("k_carb", {in.z, base, temp_, dep}, {in.sea, par.carbonate, in.dt, in.phi_sea});
    for (int k = 0; k < in.marine_iters; k++) {
        run("k_marine", {in.z, base, m.g_nb, area, dist, mar, s1, dep, dep2, to, shut}, {in.sea, par.shelf_slope, in.phi_sea, 1.0 - std::exp(-dkm / par.fan_km)});
        std::swap(dep, dep2);
        run("k_marine_move", {m.g_nb, to, s1, mar});
    }
    // まだ運ばれている途中の分は、海の中に薄く広げる。閉じた海の分はその中に積み、あふれた分だけを外洋へ出す
    auto tot = g.buffer((2 + 2 * seas) * 8);
    run("k_rest", {in.z, base, mar, area, dep, tot, shut, room}, {in.sea, in.phi_sea});
    if (seas) run("k_pond", {shut, room, tot, dep});
    auto sum = g.list<int64_t>(tot);
    double left = sum[0] / 1024.0;
    for (int i = 1; i <= seas; i++) left += std::max<int64_t>(sum[i * 2] - sum[i * 2 + 1], 0) / 1048576.0;
    if (sum[1] > 0) run("k_blanket", {in.z, base, dep}, {in.sea, left / (sum[1] / 1024.0)});
    for (int k = 0; k < 4; k++) run("k_dep_smooth", {base, m.g_nb, dep, s1}), std::swap(dep, s1);
    return {dz, dep};
}

// 外洋から切り離された海の番号（それ以外は -1）と、その数
std::pair<Gpu::Buf, int> Surface::closed_seas() {
    auto lab = gpu().list<int32_t>(label(m, base)), sea = gpu().list<int32_t>(base);
    std::vector<double> size(m.n);
    const float r2 = (float)(R_KM * R_KM);
    for (int64_t c = 0; c < m.n; c++)
        if (sea[c]) size[lab[c]] += m.area[c] * r2;
    const int64_t ocean = std::max_element(size.begin(), size.end()) - size.begin();
    std::vector<int32_t> no(m.n, -1);
    int k = 0;
    for (int64_t c = 0; c < m.n; c++)
        if (size[c] > 0 && size[c] < par.closed_km2 && c != ocean) no[c] = k++;
    for (int64_t c = 0; c < m.n; c++) lab[c] = sea[c] ? no[lab[c]] : -1;
    return {gpu().array(lab), k};
}

std::pair<double, double> Surface::denudation(double dt) {
    auto h = gpu().list<float>(dz);
    auto sea = gpu().list<int32_t>(base);
    const float r2 = (float)(R_KM * R_KM);
    double v = 0, land = 0;
    for (int64_t c = 0; c < m.n; c++)
        if (!sea[c]) {
            const double a = m.area[c] * r2;
            v -= h[c] * a, land += a;
        }
    v = v / 1000 / dt;
    return {v / land * 1e6, v};
}
