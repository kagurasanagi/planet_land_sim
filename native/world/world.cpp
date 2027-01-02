// 目的の時代の自然環境（GPU）: 気候 → 氷床 → 植生 → 川と湖
//   氷床: 薄氷近似（SIA、Glen の流動則）で、降雪と融解が釣り合う厚さを求める
//   植生: BIOME モデル（Prentice et al. 1992）。14の植物の型が、寒さ・暖かさ・乾きの限界で現れるかを調べ、
//         一番優位な型の組み合わせで植生を決める。限界値は R パッケージ macroBiome の表と同じ
//   水  : 1日ごとの土壌水分（Cramer & Prentice 1988 の方式）から流出量を求め、川と湖にする
#include "world.h"

#include <format>

#include "ages.h"
#include "label.h"
#include "lakes.h"
#include "npz.h"

using namespace biomes;
static constexpr double R_M = R_KM * 1000.0;
static constexpr double PER_YEAR = 3.156e7;        // 1年の秒数
static constexpr float NO = 1e9f;                  // 限界がないとき

const std::array<Pft, 14> PFT{{{15.5f, NO, 0, 0, -NO, 0.80f, NO, 1}, {15.5f, NO, 0, 0, -NO, 0.45f, 0.95f, 1}, {5.0f, NO, 0, 0, -NO, 0.65f, NO, 2},
                              {-15.0f, 15.5f, 0, 1200, -NO, 0.65f, NO, 3}, {-19.0f, 5.0f, 0, 900, -NO, 0.65f, NO, 3}, {-35.0f, -2.0f, 0, 350, -NO, 0.75f, NO, 3}, {-NO, 5.0f, 0, 350, -NO, 0.65f, NO, 3},
                              {5.0f, NO, 0, 0, -NO, 0.28f, NO, 4}, {-NO, NO, 0, 0, 22.0f, 0.18f, NO, 5}, {-NO, NO, 0, 500, -NO, 0.33f, NO, 6},
                              {-NO, NO, 100, 0, -NO, 0.33f, NO, 6}, {-NO, NO, 0, 0, 22.0f, 0.0f, NO, 7}, {-NO, NO, 100, 0, -NO, 0.0f, NO, 8}, {-NO, NO, 0, 0, -NO, 0.0f, NO, 9}}};
const std::array<Combo, 18> COMBO{{{1, 0b1, RAIN_FOREST}, {1, 0b11, MONSOON_FOREST}, {1, 0b10, SAVANNA}, {2, 0b100, WARM_FOREST}, {3, 0b1011000, LEAF_FOREST}, {3, 0b1111000, MIXED_FOREST},
                                  {3, 0b1110000, NEEDLE_FOREST}, {3, 0b1100000, TAIGA}, {3, 0b1010000, COLD_MIXED}, {3, 0b1000000, COLD_LEAF}, {4, 0b10000000, SHRUB}, {5, 1 << 8, WARM_GRASS},
                                  {6, 1 << 9 | 1 << 10, STEPPE}, {6, 1 << 9, STEPPE}, {6, 1 << 10, TUNDRA}, {7, 1 << 11, HOT_DESERT}, {8, 1 << 12, SEMI_DESERT}, {9, 1 << 13, POLAR_DESERT}}};

// 月 × マスの値を、ほかの格子へ移す
static std::vector<float> each_month(const std::vector<float>& a, int f, int f2) {
    const int64_t n = a.size() / 12;
    std::vector<float> r;
    for (int k = 0; k < 12; k++) {
        auto v = to_mesh(std::vector<float>(a.begin() + k * n, a.begin() + (k + 1) * n), f, f2);
        r.insert(r.end(), v.begin(), v.end());
    }
    return r;
}

Monthly monthly_climate(Transfer& tr, const Gpu::Buf& z, int f, int fc, const ClimateParams& par) {
    auto& g = gpu();
    auto sea = [](const std::vector<float>& z) {
        Mask r(z.size());
        for (size_t c = 0; c < z.size(); c++) r[c] = z[c] <= 0;
        return r;
    };
    auto zs = g.list<float>(tr.down(z, f, par.f));
    Climate coarse(par), c(here(fc, true));
    auto r = coarse.run(zs, sea(zs));
    auto zf = g.list<float>(tr.down(z, f, fc));
    auto oc = sea(zf);
    for (float& v : zf) v = std::max(v, 0.0f);
    Climate::Year y, init;
    y.months = 12, y.T_sl = each_month(r.T_sl, par.f, fc), y.T = y.T_sl;
    for (size_t i = 0; i < y.T.size(); i++) y.T[i] -= (float)LAPSE * zf[i % zf.size()] / 1000.0f;
    init.W = each_month(r.W, par.f, fc), init.soil = each_month(r.soil, par.f, fc);
    c.moisture(y, g.array(zf), g.array(std::vector<int32_t>(oc.begin(), oc.end())), {.days = 4, .avg = 2, .init = &init});
    return {fc, std::move(y.T_sl), std::move(y.P), std::move(y.U), std::move(y.slp), coarse.psi};
}

std::vector<float> ice_years(const std::vector<float>& bed, const Monthly& clim, int f, double years, const std::vector<float>& h0, double slide) {
    auto& g = gpu();
    const Mesh& m = get_mesh(f);
    std::vector<int32_t> on(m.n);
    for (int64_t c = 0; c < m.n; c++) on[c] = bed[c] > 0;
    auto T = g.array(each_month(clim.T_sl, clim.f, f)), P = g.array(each_month(clim.P, clim.f, f)), b = g.array(bed), land = g.array(on);
    auto h = h0.empty() ? m.zeros() : g.array(h0), h1 = m.zeros(), d = m.zeros(), gain = m.zeros(), s = m.zeros(), peak = g.buffer(4);
    const double dt = 0.10 * (m.dx * R_M) * (m.dx * R_M) / D_MAX;
    for (int turn = (int)(years / (20 * dt)); turn >= 0; turn--) {
        g.run("k_ice_top", m.n, {b, h, s});
        g.run("k_massbal", m.n, {T, P, s, land, gain});
        for (int k = 0; k < 20; k++) {
            g.run("k_sia_d", m.n, {b, h, m.g_pos, m.g_nb, d, peak}, {0.0, SOFT, slide, D_MAX});
            g.run("k_sia", m.n, {b, h, d, gain, m.g_pos, m.g_nb, m.g_wid, m.g_area, h1}, {0.0, dt});
            std::swap(h, h1);
        }
    }
    return g.list<float>(h);
}

// 氷床の厚さ m（格子 f）。粗い格子から順に、合わせて約3万年進めて、釣り合いに近づける
static std::vector<float> ice_sheet(const std::vector<float>& bed, const Monthly& clim, int f = 256) {
    std::vector<float> h;
    for (auto [g, years] : {std::pair(f / 4, 25000.0), {f / 2, 6000.0}, {f, 1200.0}}) h = ice_years(to_mesh(bed, f, g), clim, g, years, h.empty() ? h : to_mesh(h, g / 2, g));
    return h;
}

// 氷は低い谷に沿って下り、高い尾根は氷の上に出る。そこで氷の縁（約100kmの帯）では、まわりより低い所から順に覆う
Mask ice_cover(const Mesh& m, Transfer& tr, const std::vector<float>& z, const std::vector<float>& h, int fh, double rise) {
    auto& g = gpu();
    const Mesh& coarse = get_mesh(fh);
    std::vector<float> c(h.size()), high(m.n), area;
    for (size_t i = 0; i < h.size(); i++) c[i] = h[i] > 10;
    auto gc = g.array(c);
    auto old = g.list<float>(tr.up(gc, fh, m.f));
    Mask r(m.n);
    for (int64_t i = 0; i < m.n; i++) {
        high[i] = std::max(z[i], 0.0f);
        if (old[i] > 0.5f && z[i] > 0) area.push_back(m.area[i]);
    }
    if (area.empty()) return r;
    auto near = g.list<float>(tr.up(smooth(coarse, gc, 3), fh, m.f));        // 氷の内側で1、外側で0
    auto low = g.list<float>(smooth(m, g.array(high), 24));
    std::vector<std::pair<float, int32_t>> v;
    for (int64_t i = 0; i < m.n; i++)
        if (near[i] > 0.02f && z[i] > 0) v.push_back({-(near[i] + std::clamp((low[i] - z[i]) / (float)rise, -0.45f, 0.45f)), (int32_t)i});
    std::sort(v.begin(), v.end());
    const float want = np_sum(area);
    std::vector<int32_t> out(m.n);
    float sum = 0;
    for (auto& [_, i] : v) {
        out[i] = 1;
        if ((sum += m.area[i]) >= want) break;
    }
    for (bool fill : {false, true}) {                                        // 小さな切れはしと、小さな穴をなくす
        if (fill)
            for (auto& x : out) x = 1 - x;
        auto a = g.array(out);
        drop_small(m, a, 8);
        g.read(a, out.data());
        if (fill)
            for (auto& x : out) x = 1 - x;
    }
    for (int64_t i = 0; i < m.n; i++) r[i] = out[i] > 0 && z[i] > 0;
    return r;
}

Plants vegetation(const Mesh& m, Transfer& tr, const Monthly& clim, const Gpu::Buf& z, const Gpu::Buf& zref, const Gpu::Buf& base, const Gpu::Buf& ice, const ClimateParams& par) {
    auto& g = gpu();
    const int f0 = std::min(m.f, 256);
    auto full = [&](const std::vector<float>& a) {                           // 細かい格子の、月 × マスの配列にする
        auto up = each_month(a, clim.f, f0);
        auto r = g.buffer(m.n * 12 * 4);
        for (int k = 0; k < 12; k++) {
            g.run("k_month", m.n, {tr.up(g.buffer(up.size() / 12 * 4, &up[up.size() / 12 * k]), f0, m.f), r}, {k});
            g.wait();                                                        // 途中の配列を、月ごとに返す
        }
        return r;
    };
    std::vector<std::array<float, 2>> decl;                                  // 太陽の赤緯の正弦と余弦
    for (int d = 0; d < 365; d++) {
        const float a = (float)std::asin(std::sin(par.obliquity * (M_PI / 180)) * std::sin(2 * M_PI * (d + 0.5 - 80) / 365));
        decl.push_back({std::sin(a), std::cos(a)});
    }
    Plants r{m.zeros<int32_t>(), g.buffer(m.n * 10 * 4), m.zeros()};
    const std::vector<Gpu::Buf> bufs{full(clim.T_sl), full(clim.P), z, zref, base, ice, m.g_pos, g.buffer(sizeof PFT, &PFT), g.array(decl), g.buffer(sizeof COMBO, &COMBO), r.biome, r.bio, r.runoff};
    for (int64_t at = 0; at < m.n; at += 1 << 20) {                          // 2年分を1日ずつ計算するので、少しずつ送る。1回の計算が長いと、Windows が GPU を止めることがある
        g.run("k_biome", (uint32_t)std::min<int64_t>(m.n - at, 1 << 20), bufs, {(int32_t)m.n, (int32_t)at, (int32_t)COMBO.size()});
        g.wait();
    }
    return r;
}

Water rivers_and_lakes(const Mesh& m, const std::vector<float>& zs, const std::vector<int32_t>& base, const std::vector<float>& runoff, const std::vector<float>& pet, const std::vector<float>& rain, double min_depth) {
    auto& g = gpu();
    const int64_t n = m.n;
    Flow fl(m);
    auto km2 = g.list<float>(fl.area_km2);
    std::vector<float> top(n), flow(n);
    std::vector<double> src(n), ro(n), need(n);
    Mask sea(n);
    for (int64_t c = 0; c < n; c++) {
        sea[c] = base[c] > 0, top[c] = sea[c] ? std::max(zs[c], 0.0f) : zs[c];                        // 川は海底ではなく海面へ向かう
        ro[c] = (float)(runoff[c] * (double)km2[c] * 1e3 / PER_YEAR), src[c] = sea[c] ? 0 : ro[c];        // mm/年・km2 → m3/s
        need[c] = std::max(pet[c] * 1.15f - rain[c], 20.0f) * (double)km2[c] * 1e3 / PER_YEAR;        // 湖になったとき蒸発で失う水 m3/s
    }
    auto gz = g.array(top);
    Water r;
    fl.route(gz, g.array(base), false);
    auto bal = balance(m, top, sea, g.list<int32_t>(fl.rec), src, need, min_depth);
    auto ends = base;
    for (auto& e : bal.ends) ends[e.pit] = 1;                                // 蒸発で水がなくなる盆地の底を、川の終点にする
    for (int32_t c : bal.full) ro[c] -= need[c];                             // あふれる湖からも蒸発する
    fl.route(gz, g.array(ends));
    for (int64_t c = 0; c < n; c++) flow[c] = (float)ro[c];
    r.q = g.list<float>(fl.accumulate(g.array(flow))), r.zfill = g.list<float>(fl.zfill), r.rec = g.list<int32_t>(fl.rec), r.acc = g.list<float>(fl.accumulate(fl.area_km2));
    r.lake.resize(n), r.salt.resize(n);
    for (int64_t c = 0; c < n; c++) {
        r.q[c] = std::max(r.q[c], 0.0f);
        const float d = ends[c] == 0 ? r.zfill[c] - zs[c] : 0;
        if (d > (float)min_depth) r.lake[c] = d;
    }
    // 閉じた湖: 蒸発と釣り合う面積になるまで、深い所から順に水を入れる
    for (auto& e : bal.ends) {
        double sum = 0;
        size_t k = 0;
        float high = -1e9f;
        for (; k < e.cells.size() && (sum += need[e.cells[k]]) <= e.water; k++) high = std::max(high, zs[e.cells[k]]);
        for (size_t i = 0; i < k; i++) {
            const int32_t c = e.cells[i];
            r.lake[c] = std::max(r.lake[c], high - zs[c] + 1.0f), r.salt[c] = 1;
        }
    }
    std::vector<int32_t> big(n);
    for (int64_t c = 0; c < n; c++) big[c] = r.lake[c] > 0;
    auto gb = g.array(big);
    drop_small(m, gb, 2);
    g.read(gb, big.data());
    for (int64_t c = 0; c < n; c++)
        if (!big[c]) r.lake[c] = 0, r.salt[c] = 0;
    return r;
}

Mask wetlands(const Mesh& m, const std::vector<float>& z, const std::vector<int32_t>& biome, const float* gdd5, const float* aet, const Water& h, double share) {
    auto& g = gpu();
    std::vector<float> top(m.n), land;
    for (int64_t c = 0; c < m.n; c++) top[c] = std::max(h.zfill[c], z[c]);
    auto w = m.zeros();
    g.run("k_wet", m.n, {g.array(top), g.array(h.q), m.g_pos, m.g_nb, m.g_wid, w});
    auto v = g.list<float>(smooth(m, w, 1));
    std::vector<std::pair<float, int32_t>> o;
    for (int64_t c = 0; c < m.n; c++) {
        if (biome[c] > SEA) land.push_back(m.area[c]);
        if (biome[c] > SEA && biome[c] < ICE_SHEET && h.lake[c] <= 0 && gdd5[c] > 100 && aet[c] > 0.30f) o.push_back({-(v[c] + 2.0f * std::min(aet[c], 1.0f)), (int32_t)c});
    }
    std::sort(o.begin(), o.end());
    const float most = (float)share * np_sum(land);
    std::vector<int32_t> out(m.n);
    float sum = 0;
    for (auto& [_, c] : o) {
        if (!((sum += m.area[c]) < most)) break;
        out[c] = 1;
    }
    auto a = g.array(out);
    drop_small(m, a, 4);
    g.read(a, out.data());
    return Mask(out.begin(), out.end());
}

// 地形から、気候・氷床・植生・川・湖・湿地を求める
Built run_world(const Store& d, Say say) {
    auto& g = gpu();
    auto tell = [&](const std::string& s) { if (say) say(s); };
    const int f = (int)d.at("f").at(0);
    const auto z = as_list<float>(d.at("z"));
    auto par = here(64, true);
    par.olr_a -= greenhouse(d.count("co2") ? d.at("co2").at(0) : 280.0);
    const Mesh &m = get_mesh(f), &c = get_mesh(256);
    const int64_t n = m.n;
    const double km2 = R_KM * R_KM / 1e6;                                    // 単位球の面積 → 百万km2
    Transfer tr;
    auto surf = g.array(z);
    const auto bed = g.list<float>(tr.down(surf, f, 256));
    std::vector<float> dep(c.n), ice(n), top(n);
    Monthly clim;
    for (int it = 1; it <= 2; it++) {
        clim = monthly_climate(tr, surf, f, 128, par);
        tell(std::format("気候 {}回目", it));
        std::vector<float> a(c.n), b(c.n);
        for (int64_t i = 0; i < c.n; i++) a[i] = bed[i] - dep[i];
        const auto h = ice_sheet(a, clim);
        for (int64_t i = 0; i < c.n; i++) b[i] = h[i] * 0.91f / 3.3f;
        g.read(smooth(c, g.array(b), 8), dep.data());                        // 氷の重みで地面が沈む
        double area = 0;
        for (int64_t i = 0; i < c.n; i++) {
            a[i] = bed[i] - dep[i];
            if (h[i] > 10) a[i] += h[i], area += c.area[i];
        }
        tell(std::format("氷床 {}回目: 面積 {:.1f} 百万km2、最大 {:.0f}m", it, area * km2, *std::max_element(h.begin(), h.end())));
        const auto down = g.list<float>(tr.up(g.array(dep), 256, f)), over = g.list<float>(tr.up(smooth(c, g.array(a), 1), 256, f));
        const Mask cover = ice_cover(m, tr, z, h, 256);
        for (int64_t i = 0; i < n; i++) {
            const float ground = z[i] - down[i];
            ice[i] = cover[i] ? std::max(over[i] - ground, 25.0f) : 0;
            top[i] = ice[i] > 0 ? std::max(ground + ice[i], 1.0f) : z[i] > 0 ? std::max(ground, z[i] * 0.1f) : z[i];
        }
        g.write(surf, top.data());
    }
    std::vector<int32_t> base(n);
    for (int64_t i = 0; i < n; i++) base[i] = z[i] <= 0;
    auto gb = g.array(base);
    drop_small(m, gb, (int)(4e5 / (4 * M_PI * R_KM * R_KM / n)));
    g.read(gb, base.data());
    std::vector<int32_t> biome;
    std::vector<float> bio, runoff;
    {
        auto p = vegetation(m, tr, clim, surf, smooth(m, surf, 12), gb, g.array(ice), par);
        biome = g.list<int32_t>(p.biome), bio = g.list<float>(p.bio), runoff = g.list<float>(p.runoff);
    }
    tell("植生");
    auto part = [&](int k) { return std::vector<float>(bio.begin() + k * n, bio.begin() + (k + 1) * n); };
    const Water w = rivers_and_lakes(m, top, base, runoff, part(8), part(1));
    double lakes = 0;
    for (int64_t i = 0; i < n; i++) lakes += w.lake[i] > 0 ? m.area[i] : 0;
    tell(std::format("川と湖: 最大の流量 {:.0f} m3/秒、湖 {:.2f} 百万km2", *std::max_element(w.q.begin(), w.q.end()), lakes * km2));
    const Mask wet = wetlands(m, top, biome, &bio[4 * n], &bio[6 * n], w);

    auto flag = [&](const auto& v) {                                         // numpy の bool と同じ
        Array a{code<bool>(), {n}, std::vector<char>(n)};
        for (int64_t i = 0; i < n; i++) a.bytes[i] = v[i] > 0;
        return a;
    };
    const int64_t k = clim.T_sl.size() / 12;
    Built r;
    r.world = {{"drop", make_scalar(d.count("drop") ? d.at("drop").at(0) : 120.0)}, {"f", make_scalar<int64_t>(f)}, {"z", make_array(top)}, {"ice", make_array(ice)},
               {"biome", make_array(std::vector<uint8_t>(biome.begin(), biome.end()))}, {"bio", make_array(bio, {10, n})}, {"runoff", make_array(runoff)}, {"wet", flag(wet)}, {"sea", flag(base)},
               {"q", make_array(w.q)}, {"lake", make_array(w.lake)}, {"salt", flag(w.salt)}, {"rec", make_array(w.rec)}, {"acc", make_array(w.acc)}, {"zfill", make_array(w.zfill)}};
    r.climate = {{"T_sl", make_array(clim.T_sl, {12, k})}, {"P", make_array(clim.P, {12, k})}, {"U", make_array(clim.U, {12, k, 3})}, {"slp", make_array(clim.slp, {12, k})},
                 {"f", make_scalar<int64_t>(clim.f)}, {"psi", make_array(clim.psi)}};
    return r;
}
