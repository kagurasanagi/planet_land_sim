#include "history.h"

#include <format>
#include <map>

#include "curve.h"
#include "num.h"
#include "setting.h"

namespace {
// 係数の名前から、その係数に値を入れる関数を引く表
template <class P> using Table = std::map<std::string, void (*)(P&, double)>;
#define SET(P, x) {#x, [](P& p, double v) { p.x = (decltype(p.x))v; }}
#define T_(x) SET(TectParams, x)
#define M_(x) SET(MantleParams, x)
#define S_(x) SET(SurfaceParams, x)
const Table<TectParams> TECT{T_(f), T_(seed), T_(t_total), T_(t_start), T_(dt), T_(n_plates), T_(cont_frac), T_(crust_km), T_(water_km3), T_(slab_c), T_(suction), T_(friction), T_(collide), T_(vmax), T_(arc_rate), T_(orogen_km), T_(squeeze), T_(back_km), T_(eat),
                             T_(keep_sed), T_(start), T_(sink), T_(crust_flow), T_(smear), T_(breakup), T_(rift_km), T_(insulate), T_(rift_cold), T_(fill), T_(n_hotspots), T_(erosion_every)};
const Table<MantleParams> MANTLE{M_(on), M_(flow), M_(eta_lith), M_(eta_low), M_(eta), M_(bulge_time), M_(deep), M_(v_up), M_(v_slow), M_(v_low), M_(hot_mass), M_(hot_time), M_(hot_depth), M_(cover_time), M_(remnant), M_(remnant_time)};
const Table<SurfaceParams> SURFACE{S_(k_river), S_(valley), S_(head_km), S_(k_ice), S_(g_dep), S_(diff), S_(s_crit), S_(wave), S_(wind), S_(chem), S_(carbonate), S_(min_sea_km2), S_(closed_km2), S_(shelf_slope), S_(fan_km)};
template <class P> bool set(const Table<P>& t, P& p, const std::string& name, double v) {
    auto it = t.find(name);
    return it != t.end() && (it->second(p, v), true);
}
std::string percent(double v) { return std::format("{:.0f}%", v * 100); }
}  // namespace

History::History(const TectParams& par, const SurfaceParams& sp, double total) : T(par), surface(T.m, sp), clim(here(64)), ages(earth_ages(total)), life(total), perils(par.seed) {
    for (auto* b : {&h_, &sm_, &dsed_, &dbase_}) *b = T.m.zeros();
    T.surface = [this](Tectonics&, double dt) { erode(dt); };
}

void History::update_climate() {
    const int f = T.par.f, fc = clim.m.f;
    const int64_t n = clim.m.n;
    auto z = T.z.get();
    for (float& v : z) v -= (float)T.sea;
    const auto zc = to_mesh(std::move(z), f, fc);
    Mask ocean(n);
    std::vector<float> high(n);
    for (int64_t c = 0; c < n; c++) ocean[c] = zc[c] <= 0, high[c] = std::max(zc[c], 0.0f);
    const Annual a = coarse_annual(clim, zc, ocean);
    auto p = to_mesh(a.p, fc, f), tz = to_mesh(high, fc, f);
    for (float& v : p) v = std::max(v, 0.01f);
    for (float& v : tz) v += (float)T.sea;
    std::vector<float> wind(&a.u.data()->x, &a.u.data()->x + n * 3);
    p_ = gpu().array(p), t_ = gpu().array(to_mesh(a.t, fc, f)), tz_ = gpu().array(tz), u_ = gpu().array(to_mesh(wind, fc, f, 3));
    rain.assign(a.p.begin(), a.p.end()), t0.resize(n), zonal.resize(n);
    std::vector<double> sum(90), mid, mean;
    std::vector<int> num(90);
    auto band = [&](int64_t c) { return std::min((int)((std::sin(clim.m.lat[c]) + 1) * 45), 89); };
    for (int64_t c = 0; c < n; c++) t0[c] = (double)a.t[c] + 6.0f * high[c] / 1000.0f, sum[band(c)] += t0[c], num[band(c)]++;
    for (int k = 0; k < 90; k++)
        if (num[k]) mid.push_back((k + 0.5) / 45 - 1), mean.push_back(sum[k] / num[k]);
    for (int64_t c = 0; c < n; c++) zonal[c] = curve::interp(std::sin(clim.m.lat[c]), mid, mean);
    last_ = T.t, axis_ = T.mantle.axis();
}

// 太陽・二酸化炭素・氷の歴史と、生き物の多様さを進める
void History::chronicle(double dt) {
    const Mesh &m = T.m, &mc = clim.m;
    Ages& g = ages;
    const bool was_frozen = g.frozen, was_house = g.house;
    // 火山の盛んさ: 沈み込む海底の面積
    volcano += (clip(T.closure() / PLATE_AREA, 0.3, 3) - volcano) * std::min(1.0, dt / 10);
    // 陸の侵食の速さ: 前の回の侵食の計算から
    if (done_) wear += (clip(surface.denudation(dt * 1e6).first / DENUDATION, 0.05, 5) - wear) * std::min(1.0, dt / 10);
    fetch(T.z, T.kind, T.sed);
    auto zs = T.z.cpu;
    for (float& v : zs) v -= (float)T.sea;
    const auto zc = to_mesh(zs, T.par.f, mc.f);
    g.step(T.t, dt, zc, rain, volcano, wear);
    T.ice_km3 = g.v_warm * ICE_TO_WATER;

    int polar = 0;
    std::vector<float> dry;
    for (int64_t c = 0; c < mc.n; c++) {
        if (!(std::abs(std::sin(mc.lat[c])) > 0.866f)) continue;
        polar++;
        if (zc[c] > 0) dry.push_back(zc[c]);
    }
    why::Era now{.t = T.t, .co2 = g.co2, .volcano = volcano, .wear = wear, .polar = (double)dry.size() / polar, .high = dry.empty() ? 0.0 : (double)np_mean(dry), .ice = g.ice_frac, .mean = g.mean, .axis = T.mantle.axis()};
    std::erase_if(log_, [&](auto& e) { return !(e.t > T.t - 20); });
    now.pole = why::angle(log_.empty() ? now.axis : log_[0].axis, now.axis);
    log_.push_back(now);

    Perils& D = perils;
    const bool alive = life.total - T.t <= ANIMALS;
    if (g.frozen != was_frozen) {
        Happening e{T.t, "snow", g.frozen ? "全球凍結" : "全球凍結の終了"};
        e.why = g.frozen ? "寒くなって氷が広がり、日光をはね返してさらに冷える悪循環で赤道まで凍った（二酸化炭素 約" + why::round2(g.co2) + "ppm）" : "凍った間も火山の二酸化炭素がたまり続け、約" + why::round2(g.co2) + "ppmに達して氷がとけた";
        if (Happening* p = T.note(e); p && g.frozen) {
            p->then = "海が赤道まで厚い氷におおわれた" + (alive ? "。海の動物の属の約" + percent(peril::FREEZE) + "が消失し、とけるまで回復しない" : std::string());
            D.hit(alive ? peril::FREEZE : 0.0, "赤道まで凍った全球凍結");
        }
    }
    g.house = g.ice_frac > (was_house ? 0.003 : 0.008);                      // 間氷期にも氷床が残る時代
    if (g.house != was_house && !(g.frozen || was_frozen)) {
        why::Era old = log_[0];
        old.ice = g.house ? 0.0 : 1.0;
        Happening e{T.t, "ice", g.house ? "氷河時代の開始" : "氷河時代の終了"};
        e.why = why::climate(now, old);
        if (Happening* p = T.note(e); p && g.house) {                        // 急に冷えた幅: この600万年に下がった分と、はじめての氷期の分
            double top = -1e9;
            for (auto& q : log_)
                if (q.t >= T.t - 6.5) top = std::max(top, q.mean);
            const double cool = top - g.mean + g.chill, dead = alive ? peril::shiver(cool) : 0.0;
            p->then = Perils::then(std::format("はじめての氷期で、気温が約{:.0f}℃下がり、海面が約{:.0f}m下がった", cool, g.fall), dead, alive);
            D.hit(dead, std::format("氷河時代の始まりの急な寒さ（約{:.0f}℃）と、浅い海の縮小", cool));
        }
    }
    std::vector<float> shelf;
    for (int64_t c = 0; c < m.n; c++)
        if (zs[c] > -200 && zs[c] <= 0) shelf.push_back(m.area[c]);
    for (auto& n : life.news(T.t)) {
        Happening e{n.t, "life", n.text};
        e.why = n.why, e.luck = why::EARTH;
        T.note(e);
    }
    const peril::Scene s{.t = T.t, .total = life.total, .co2 = g.co2, .frozen = g.frozen, .probe = [&](double co2) { return g.probe(co2); },
                         .at = [&](const Vec3& x) {
                             int64_t c = 0;
                             double best = -2;
                             for (int64_t i = 0; i < m.n; i++)
                                 if (double d = m.pos[i * 3] * x.x + m.pos[i * 3 + 1] * x.y + m.pos[i * 3 + 2] * x.z; d > best) best = d, c = i;
                             return peril::Ground{zs[c], T.kind.cpu[c] == 1, T.sed.cpu[c]};
                         },
                         .note = [&](Happening e) { return T.note(std::move(e)); }};
    for (auto& v : T.vents) D.erupt(s, v.rate, v.land, v.event);
    T.vents.clear();
    D.step(s, dt);
    const auto [lost, story] = D.take();
    life.step(T.t, dt, np_sum(shelf) / np_sum(m.area) / 0.053, lost, g.frozen);
    if (lost >= Life::MASS && life.n > 0) {
        Happening e{T.t, "death", "大量絶滅（海の動物の属の約" + percent(lost) + "が消失、推定）"};
        e.why = story;
        T.note(e);
    }
}

// 地殻変動の時代の侵食。気候は数百万年ごとに簡易版で更新する
void History::erode(double dt) {
    const Mesh& m = T.m;
    const uint32_t n = (uint32_t)m.n;
    auto& g = gpu();
    // 極移動で3度以上傾いたら、6百万年を待たずに気候を計算し直す
    if (T.t - last_ >= 6.0 || dot(T.mantle.axis(), axis_) < std::cos(3.0 * (M_PI / 180))) update_climate();
    chronicle(dt);
    g.run("k_hardness", n, {T.hard.gpu, T.p.orogt, T.own, T.sed.gpu, h_, sm_});
    Surface::In in{.z = T.z.gpu, .sea = (float)T.sea, .dt = dt * 1e6, .precip = p_, .tmean = t_, .tz = tz_, .wind = u_, .hard = h_, .sed = sm_};
    in.phi = (float)((RHO_M - RHO_C) / RHO_M);                               // 削った分の86%は浮き上がりで戻る
    in.phi_sea = (float)((RHO_M - RHO_S) / (RHO_M - RHO_W));
    in.ice_iters = 24, in.marine_iters = std::max(8, (int)(4000 / m.dx_km)), in.wind_iters = std::max(8, (int)(1000 / m.dx_km));
    const auto [dz, dep] = surface.step(in);
    g.run("k_split", n, {dz, dep, T.sed.gpu, dsed_, dbase_});
    Gpu::Buf a = surface.t0, b = surface.t1;
    g.copy(a, T.sed.gpu);
    const double k = 30.0 / m.dx_km;
    for (int i = 0; i < 2; i++) g.run("k_level", n, {m.g_nb, T.kind.gpu, a, b}, {0.03 * std::min(1.0, k * k)}), std::swap(a, b);       // 低地の堆積物は川の蛇行や氾濫でならされる（約20km2/百万年）
    g.run("k_axpy", n, {dsed_, a, T.sed.gpu});
    g.run("k_apply_surface", (uint32_t)T.cap, T.p.with({dsed_, dbase_}));
    done_ = true;
    T.resample();
    T.update_elevation();
}

Json History::stats() {
    Json s = T.stats(), j = Json::object();
    Mask sea(T.m.n);
    for (int64_t c = 0; c < T.m.n; c++) sea[c] = T.z.cpu[c] - (float)T.sea <= 0;
    for (auto& [k, v] : s.obj) {
        j[k] = v;
        if (k != "sup") continue;
        j["co2"] = ages.co2, j["temp"] = ages.mean, j["edge"] = ages.edge, j["frozen"] = ages.frozen, j["ice"] = ages.ice_frac, j["drop"] = ages.drop(T.m.area, sea), j["life"] = life.n;
        j["albedo"] = ages.albedo, j["albedo_bare"] = ages.albedo_bare, j["jolt"] = rounded(perils.jolt, 2), j["puff"] = (int64_t)std::nearbyint(perils.puff);
    }
    return j;
}

Store History::save() {
    Store s = T.save();
    Mask sea(T.m.n);
    for (int64_t c = 0; c < T.m.n; c++) sea[c] = T.z.cpu[c] <= (float)T.sea;
    s["drop"] = make_scalar(ages.drop(T.m.area, sea)), s["warm"] = make_scalar(ages.warmer()), s["chill"] = make_scalar(ages.chill), s["co2"] = make_scalar(clip(ages.co2, 180, 1000));
    return s;
}

std::unique_ptr<History> make_tectonics(int f, uint64_t seed, double total, const Start& how) {
    TectParams P{.f = f, .seed = seed, .t_total = total, .t_start = -how.run_in, .n_plates = HERE.plates, .cont_frac = HERE.continents};
    P.water_km3 *= HERE.water, P.n_hotspots = HERE.hotspots, P.mantle.eta_low = HERE.stiff;
    SurfaceParams S{.k_river = (float)(0.6e-6 * HERE.erosion)};
    S.min_sea_km2 = 0;                                                       // 小さな水域にも土砂を積もらせる
    for (auto& [k, v] : how.tune)
        if (!set(TECT, P, k, v) && !set(MANTLE, P.mantle, k, v) && !set(SURFACE, S, k, v)) throw std::runtime_error("係数 " + k + " はありません");
    auto H = std::make_unique<History>(P, S, total);
    H->update_climate();
    auto z = H->T.z.get();
    for (float& v : z) v -= (float)H->T.sea;
    H->ages.settle(H->T.t, to_mesh(std::move(z), H->T.par.f, 64), H->rain);
    if (how.begin) how.begin(*H);
    while (H->T.t < 0) {
        H->step();
        if (how.watch) how.watch(*H);
    }
    return H;
}
