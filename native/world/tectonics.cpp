#include "tectonics.h"

#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <numeric>

#include "num.h"
#include "peril.h"

namespace {
constexpr int KB = 6;                                // 1マスに入る粒子の上限
constexpr double FX = 16777216;                      // GPU で、小数を整数にして足すときの倍率
constexpr double EDGES = 2.2;                        // 境界に沿ったマスの辺の数 ÷（境界の長さ ÷ マスの幅）。向きによる差をならした値
constexpr double HEAD_KM = 260, OUT_FRAC = 1.0 / 3;  // 巨大噴火の半径 km と、マグマのうち地表に出る割合（自分で決めた値）
constexpr double SUPER_ON = 0.85, SUPER_OFF = 0.60;  // 超大陸とみなす条件: 一番大きい大陸が、大陸全体に占める割合（今の地球は 0.73）
constexpr double FAR = 1e9, MYR = 3.156e13;          // 1百万年は何秒か
constexpr int BINS = 4000;                           // 海面を決めるときの、高さの区切りの数（crust.hlsl の k_elev と同じ）

F3 f3(const Vec3& v) { return {(float)v.x, (float)v.y, (float)v.z}; }

// マスを順に調べて、f(マス, 一覧) が足したものを、マスの順に並べる
template <class T, class F> std::vector<T> collect(int64_t n, F f) {
    std::map<int64_t, std::vector<T>> part;
    std::mutex lock;
    parallel(n, [&](int64_t from, int64_t to) {
        std::vector<T> v;
        for (int64_t c = from; c < to; c++) f(c, v);
        std::lock_guard l(lock);
        part[from] = std::move(v);
    });
    std::vector<T> r;
    for (auto& [k, v] : part) r.insert(r.end(), v.begin(), v.end());
    return r;
}
// 条件に合うマスの値の合計（numpy の a[mask].sum() と同じ）
template <class F, class V> auto sum_if(int64_t n, F on, V value) {
    std::vector<decltype(value(0))> v;
    for (int64_t c = 0; c < n; c++)
        if (on(c)) v.push_back(value(c));
    return np_sum(v);
}
// となりの番号。5つしかないマスの6つ目は、もとの計算（Python の a[-1]）と同じく、最後のマス（南極）とみなす
int32_t beside(const Mesh& m, int64_t c, int k) { int32_t q = m.nb[c * 6 + k]; return q < 0 ? (int32_t)m.n - 1 : q; }

// 始まりのマス（from が真）から、となりをたどった距離。steps 回でとどかない所は FAR
template <class F> std::vector<double> reach(const Mesh& m, int steps, F from) {
    std::vector<double> d(m.n, FAR);
    std::vector<int32_t> now, next;
    for (int64_t c = 0; c < m.n; c++)
        if (from(c)) d[c] = 0, now.push_back((int32_t)c);
    double far = 0;
    for (int s = 0; s < steps; s++, now.swap(next)) {
        far += m.dx_km, next.clear();
        for (int32_t c : now)
            for (int k = 0; k < 6; k++)
                if (int32_t q = m.nb[c * 6ll + k]; q >= 0 && d[q] == FAR) d[q] = far, next.push_back(q);
    }
    return d;
}
double sea_from(const std::vector<float>& area, double vol_km3) {             // area: 高さの区切りごとの広さ
    const double tot = vol_km3 / (R_KM * R_KM) * 1000.0;                      // 立体角 × m
    float cum = 0;
    double v = 0;
    for (int i = 0; i < BINS; i++) {
        cum += area[i];
        const double next = v + cum * 6.0;
        if (tot < next) return 6.0 / (next - v) * (tot - v) + (-13000.0 + 6 * i);
        v = next;
    }
    return 11000;
}
}  // namespace

std::vector<float> fbm(const std::vector<F3>& pts, Rng& rng, double base, int octaves, double gain) {
    struct Wave { float amp, k[3], ph; };
    std::vector<Wave> waves;
    double amp = 1;
    for (int o = 0; o < octaves; o++) {
        Wave w[14];
        for (auto& a : w)
            for (float& k : a.k) k = (float)(rng.normal() * base * (1 << o));
        for (auto& a : w) a.ph = (float)rng.uniform(0, 2 * M_PI), a.amp = (float)amp, waves.push_back(a);
        amp *= gain;
    }
    const int64_t n = pts.size();
    std::vector<float> out(n), q(n);
    parallel(n, [&](int64_t from, int64_t to) {
        for (int64_t i = from; i < to; i++)
            for (auto& w : waves) out[i] += w.amp * std::sin(pts[i].x * w.k[0] + pts[i].y * w.k[1] + pts[i].z * w.k[2] + w.ph);
    });
    const float mean = np_mean(out);
    for (int64_t i = 0; i < n; i++) out[i] -= mean, q[i] = out[i] * out[i];
    const float sd = std::sqrt(np_mean(q));
    for (float& v : out) v /= sd;
    return out;
}

double sea_level(const std::vector<float>& z, const std::vector<float>& area, double vol_km3) {
    std::vector<float> h(BINS);
    for (size_t from = 0; from < z.size(); from += 65536) {                   // numpy の histogram は、この数ずつ足して32ビットに丸める
        std::vector<double> part(BINS);
        for (size_t c = from; c < std::min(z.size(), from + 65536); c++)
            if (z[c] >= -13000 && z[c] <= 11000) part[std::min((int)((z[c] + 13000.0) / 6), BINS - 1)] += area[c];
        for (int i = 0; i < BINS; i++) h[i] += (float)part[i];
    }
    return sea_from(h, vol_km3);
}

std::vector<int32_t> connected(const Mesh& m, const std::vector<int32_t>& v) {
    std::vector<int32_t> up(m.n);                                             // 同じ領域の、自分より小さい番号のマス。なければ自分
    auto root = [&](int32_t c) {
        while (up[c] != c) c = up[c] = up[up[c]];
        return c;
    };
    for (int32_t c = 0; c < m.n; c++) {
        up[c] = c;
        for (int k = 0; k < 6; k++) {
            const int32_t q = m.nb[c * 6ll + k];
            if (q < 0 || q >= c || v[q] != v[c]) continue;
            const int32_t a = root(c), b = root(q);
            if (a != b) up[std::max(a, b)] = std::min(a, b);
        }
    }
    int32_t n = 0;
    for (int32_t c = 0; c < m.n; c++) up[c] = up[c] == c ? n++ : up[up[c]];   // 小さい番号から順に付けるので、up[c] にはもう新しい番号が入っている
    return up;
}

// いつも約110kmの格子に落とし、縁を1マス削ってから数えるので、計算の格子によらない
double biggest(std::vector<float> land, int f) {
    const Mesh& m = get_mesh(std::min(f, 64));
    if (f > 64) land = downsample(std::move(land), f, 64);
    std::vector<int32_t> k(m.n);
    for (int64_t c = 0; c < m.n; c++) {
        k[c] = land[c] > 0.5f;
        for (int j = 0; j < 6; j++) k[c] &= land[std::max(m.nb[c * 6 + j], 0)] > 0.5f;
    }
    const auto lab = connected(m, k);
    std::vector<double> a(*std::max_element(lab.begin(), lab.end()) + 1);
    for (int64_t c = 0; c < m.n; c++) a[lab[c]] += k[c] ? m.area[c] : 0;
    return *std::max_element(a.begin(), a.end()) / std::max(np_sum(a), 1e-9);
}

std::vector<Gpu::Buf> Tectonics::Parts::with(std::vector<Gpu::Buf> more) const {
    std::vector<Gpu::Buf> r{pos, cell, plate, kind, hc, sed, age, orog, orogt, hard, fdir, prov};
    r.insert(r.end(), more.begin(), more.end());
    return r;
}

Tectonics::Tectonics(const TectParams& P)
    : par(P), m(get_mesh(P.f)), rng({P.seed}), rng_lip({P.seed + 7001}), t(P.t_start), cap((int64_t)(m.n * 1.35)), plate(m), kind(m), btype(m), prov(m), hc(m), sed(m), age(m), hard(m), orog(m), vn(m), z(m), own(m.zeros()),
      mantle(P.mantle), under(m, P.mantle.eta_low, P.mantle.eta, UNIT), heat(m.n), warm(m.n), w(NP), pol(NP * NP), loss(NP * NP), since(NP * NP), young(NP * NP), born(NP, (float)P.t_start), size(NP), csize(NP), s_(NP * NP * 5) {
    auto& g = gpu();
    for (auto* b : {&p.cell, &p.plate, &p.kind, &p.hc, &p.sed, &p.age, &p.orog, &p.orogt, &p.hard, &p.prov, &lose_, &dead_, &dscan_, &free_}) *b = g.buffer(cap * 4);
    for (auto* b : {&p.pos, &p.fdir}) *b = g.buffer(cap * 12);
    for (auto* b : {&cnt_, &own2_, &gap_, &slot_, &dist_, &er_, &ones_, &hang_}) *b = m.zeros();
    for (auto* b : {&nrm_, &tow_}) *b = m.zeros<F3>();
    for (auto* b : {&coll_, &accr_, &thin_, &slab_, &left_}) *b = m.zeros<int64_t>();
    for (int i = 0; i < 6; i++) tmp_.push_back(m.zeros());
    for (int i = 0; i < 2; i++) tmp2_.push_back(m.zeros<int64_t>());
    bucket_ = g.buffer(m.n * KB * 4), lostv_ = g.buffer(8), loss_ = g.buffer(NP * NP * 4);
    torque_ = g.buffer(NP * 32 * 5 * 8), pair_ = g.buffer(NP * NP * 6 * 8), stat_ = g.buffer(NP * NP * 5 * 4), hist_ = g.buffer(BINS * 8), sums_ = g.buffer(256 * 3 * 8), flag_ = g.buffer(4 * 4);
    g_w_ = g.buffer(NP * 12), turn_ = g.buffer(NP * 16), g_pol_ = g.buffer(NP * NP * 4), g_young_ = g.buffer(NP * NP * 4);
    tab_ = g.array(CRUST_HEIGHT);
    g.fill(ones_, 1);
    for (int64_t k = cap; k > 1;) scan_.push_back(g.buffer((k = (k + 255) / 256) * 4));
    // 力の換算
    const double cell = 4 * M_PI * (R_KM * 1e3) * (R_KM * 1e3) / m.n, unit = UNIT * cell * 1e3 / MYR, d_rho = RHO_M * 3e-5 * 1300.0, h80 = 2.32 * std::sqrt(1e-6 * 80 * MYR);
    f_slab = P.slab_c * d_rho * 9.8 * 7e5 * std::min(h80, 1e5) * m.dx_km * 1e3 / unit;
    rub = P.friction * m.dx_km * 1e3 / (EDGES * unit * 62.0), jam = P.collide * m.dx_km * 1e3 / (EDGES * unit * 45.0);
    slab_kg = 2 * d_rho * std::sqrt(1e-6 * MYR / M_PI) * cell;                // 1マスの板の重さ ÷ √年齢（冷却の理論解）
    // 海嶺の押し: 全体で g d_rho k A。年齢1Myrの差あたりの力 × マスの広さ ÷ マスの幅（六角形なので 0.866 × 幅）
    f_ridge = 9.8 * d_rho * 1.035 * 1e-6 * MYR * cell / (m.dx_km * 1e3) / unit;
    init_world();
}

// ---- 初期状態 -----------------------------------------------------------------
void Tectonics::init_world() {
    const TectParams& P = par;
    const int64_t n = m.n;
    std::vector<F3> pts(n);
    for (int64_t i = 0; i < n; i++) pts[i] = f3(at(i));
    std::vector<float> warp[3];
    for (auto& a : warp) a = fbm(pts, rng, 3.0, 4);
    auto points = [&](int k) {                                               // 球の上の、でたらめな点
        std::vector<Vec3> v(k);
        for (auto& a : v) a.x = rng.normal(), a.y = rng.normal(), a.z = rng.normal(), a = a / norm(a);
        return v;
    };
    const auto seat = points(P.n_plates);
    std::vector<double> wt(P.n_plates);
    for (double& v : wt) v = rng.uniform(0.0, 0.25);
    std::vector<int32_t> pl(n);
    parallel(n, [&](int64_t from, int64_t to) {
        for (int64_t i = from; i < to; i++) {
            const Vec3 x = at(i) + Vec3{warp[0][i] * 0.10f, warp[1][i] * 0.10f, warp[2][i] * 0.10f};
            double best = -1e9;
            for (int k = 0; k < P.n_plates; k++)
                if (double v = dot(x, seat[k]) + wt[k]; v > best) best = v, pl[i] = k;
        }
    });
    // 大陸は、なめらかな乱れの高い所に置く
    const auto high = fbm(pts, rng, 1.9, 6, 0.6);
    auto sorted = high;
    const double rank = (n - 1) * (1 - P.cont_frac);
    const int64_t r0 = (int64_t)rank;
    std::nth_element(sorted.begin(), sorted.begin() + r0, sorted.end());
    const float lo = sorted[r0], hi = r0 + 1 < n ? *std::min_element(sorted.begin() + r0 + 1, sorted.end()) : lo, g = (float)(rank - r0);
    const float thr = g >= 0.5f ? hi - (hi - lo) * (float)(1 - (rank - r0)) : lo + (hi - lo) * g;
    auto cont = [&](int64_t c) { return high[c] > thr; };
    // 海洋地殻の年齢は、プレートの境からの距離で決めておく
    auto old = reach(m, 140, [&](int64_t c) {
        for (int k = 0; k < 6; k++)
            if (pl[beside(m, c, k)] != pl[c]) return true;
        return false;
    });
    for (double& v : old) v = clip(v / 28.0, 0, 170);
    // 大陸は縁が薄く、奥が厚い（CRUST1.0 で集計した、大陸の縁からの距離ごとの平均。堆積物の 0.5km を除く）
    const auto into = reach(m, (int)(2600 / m.dx_km), [&](int64_t c) { return !cont(c); });
    const auto rough = fbm(pts, rng, 4.0, 5);
    const std::vector<double> KM{0, 75, 225, 450, 800, 1250, 2200}, THICK{17.0, 21.4, 29.7, 34.6, 36.5, 38.8, 42.3};
    std::vector<double> h(n, 7.0), v(n);
    for (int64_t c = 0; c < n; c++)
        if (cont(c)) h[c] = clip(interp(into[c], KM, THICK) + 3.5f * rough[c], 7, 50);
    const double wide = sum_if(n, cont, [&](int64_t c) { return (double)m.area[c]; });
    for (int turn = 0; turn < 4; turn++) {                                   // 平均の厚さ（堆積物の 0.5km を含む）を地球の値にそろえる
        const double mean = sum_if(n, cont, [&](int64_t c) { return h[c] * m.area[c]; }) / wide;
        for (int64_t c = 0; c < n; c++)
            if (cont(c)) h[c] = clip(h[c] + P.crust_km - 0.5 - mean, 7, 50);
    }
    Vec3 pole;
    pole.x = rng.normal(), pole.y = rng.normal(), pole.z = rng.normal();
    const auto grain = fbm(pts, rng, 6.0, 4);
    std::vector<F3> x(cap), fd(cap);
    std::vector<int32_t> cell(cap), plate0(cap, -1), kind0(cap), prov0(cap);
    std::vector<float> hc0(cap), sed0(cap), age0(cap), orogt0(cap), hard0(cap);
    for (int64_t c = 0; c < n; c++) {
        const Vec3 d = cross(pole, at(c));
        x[c] = pts[c], fd[c] = f3(d / norm(d)), cell[c] = (int32_t)c, plate0[c] = pl[c], kind0[c] = cont(c), prov0[c] = cont(c) ? pl[c] + 1 : 0;
        hc0[c] = (float)h[c], sed0[c] = (float)(cont(c) ? 0.5 : clip(old[c] * 0.004, 0, 0.6)), age0[c] = (float)old[c], orogt0[c] = 300, hard0[c] = std::exp(0.45f * grain[c]);
    }
    auto& G = gpu();
    G.write(p.pos, x.data()), G.write(p.fdir, fd.data()), G.write(p.cell, cell.data()), G.write(p.plate, plate0.data()), G.write(p.kind, kind0.data()), G.write(p.prov, prov0.data());
    G.write(p.hc, hc0.data()), G.write(p.sed, sed0.data()), G.write(p.age, age0.data()), G.write(p.orogt, orogt0.data()), G.write(p.hard, hard0.data());

    hot_pos = points(P.n_hotspots);
    for (auto* a : {&hot_flux, &hot_age, &hot_life})
        for (int i = 0; i < P.n_hotspots; i++) a->push_back(a == &hot_flux ? rng.lognormal(std::log(2.2), 0.6) : a == &hot_age ? rng.uniform(0, 120) : rng.uniform(60, 180));
    hot_head.assign(P.n_hotspots, 1);
    upload_plates();
    resample();
    boundaries();
    for (int k = 0; k < 8; k++) velocities(1.0);
    update_elevation();
}

void Tectonics::upload_plates() {
    std::vector<F3> v(NP);
    for (int i = 0; i < NP; i++) v[i] = f3(w[i]);
    gpu().write(g_w_, v.data()), gpu().write(g_pol_, pol.data()), gpu().write(g_young_, young.data());
}

// ---- 粒子と格子 ---------------------------------------------------------------
void Tectonics::buckets() {
    gpu().fill(cnt_);
    run_parts("k_bucket", {cnt_, bucket_});
}

void Tectonics::owners() {
    constexpr int TURNS = 4;                                                 // 伝えるのは、読み出して確かめるより速いので、4回ごとに確かめる。終わったあとに続けても、答えは変わらない
    gpu().run("k_own", (uint32_t)m.n, p.with({m.g_pos, m.g_nb, cnt_, bucket_, own, dist_}));
    for (int k = 0; k < 15; k++) {
        gpu().fill(flag_);
        for (int i = 0; i < TURNS; i++) gpu().run("k_claim", (uint32_t)m.n, p.with({m.g_pos, m.g_nb, own, own2_, dist_, flag_}), {i}), std::swap(own, own2_);
        int32_t left[TURNS];
        gpu().read(flag_, left);
        if (!left[TURNS - 1]) return;
    }
    throw std::runtime_error("プレートの計算: 粒子の届かない所が残りました");
}

void Tectonics::resample() {
    buckets();
    owners();
    gpu().run("k_sample", (uint32_t)m.n, p.with({own, plate.gpu, kind.gpu, hc.gpu, sed.gpu, age.gpu, hard.gpu, orog.gpu, prov.gpu}));
    plate.old = kind.old = hc.old = sed.old = age.old = hard.old = orog.old = prov.old = true;
}

void Tectonics::boundaries() {
    run("k_boundary", {m.g_pos, m.g_nb, plate.gpu, kind.gpu, g_w_, g_pol_, btype.gpu, vn.gpu, nrm_});
    btype.old = vn.old = true;
}

void Tectonics::count_up(const Gpu::Buf& flag, const Gpu::Buf& out, int64_t n) {
    std::vector<int64_t> size{n};
    std::vector<Gpu::Buf> step{flag};
    for (size_t k = 0; size.back() > 1; k++) {
        gpu().run("k_scan_up", (uint32_t)((size.back() + 255) / 256), {step.back(), scan_[k]}, {(int32_t)size.back()});
        size.push_back((size.back() + 255) / 256), step.push_back(scan_[k]);
    }
    gpu().fill(step.back());                                                 // 一番上は1つの組なので、前にあるものの合計は0
    for (size_t k = step.size() - 1; k-- > 0;) gpu().run("k_scan_down", (uint32_t)size[k + 1], {step[k], step[k + 1], k ? step[k] : out}, {(int32_t)size[k]});
}

// ---- プレートの速度 -----------------------------------------------------------
// 付近の上部マントルに実際に沈んでいる板の重さを、沈み込める境目の長さで割る。沈んだ板のない境目は、近づいていても引かれない
Tectonics::Hanging Tectonics::hanging() {
    const auto have = mantle.hanging(t);
    if (have.empty()) return {true};
    fetch(plate, kind, age);
    auto [cell, kg] = slab_edges(plate.cpu);
    std::vector<F3> x(cell.size());
    const Mat3 B = mantle.R.T();
    for (size_t i = 0; i < x.size(); i++) x[i] = f3(B * at(cell[i]));
    const auto s = mantle.m.locate(x);
    std::vector<double> full(mantle.m.n);
    for (size_t i = 0; i < x.size(); i++) full[s.tri[i * 3]] += s.wt[i].x * kg[i], full[s.tri[i * 3 + 1]] += s.wt[i].y * kg[i], full[s.tri[i * 3 + 2]] += s.wt[i].z * kg[i];
    const double least = 1e-9 * std::max(*std::max_element(full.begin(), full.end()), 1.0);
    auto a = mantle.near(have), b = mantle.near(full);
    for (size_t i = 0; i < a.size(); i++) a[i] = clip(a[i] / std::max(b[i], least), 0, 1);
    Hanging r{false, std::move(cell), std::vector<float>(x.size())};
    for (size_t i = 0; i < x.size(); i++) r.share[i] = (float)(a[s.tri[i * 3]] * s.wt[i].x + a[s.tri[i * 3 + 1]] * s.wt[i].y + a[s.tri[i * 3 + 2]] * s.wt[i].z);
    return r;
}

Tectonics::Edges Tectonics::slab_edges(const std::vector<int32_t>& pl, int sinks, int over) {
    fetch(kind, age);
    const double per = slab_kg / (4 * M_PI * (R_KM * R_KM) / m.n) * 700.0 * m.dx_km / SIDES;
    struct One { int32_t c; double kg; };
    const auto v = collect<One>(m.n, [&](int64_t c, std::vector<One>& out) {
        if (kind.cpu[c]) return;
        int n = 0;
        for (int k = 0; k < 6; k++) {
            const int32_t q = m.nb[c * 6 + k];
            if (q < 0 || pl[q] == pl[c]) continue;
            const int a = pl[c], b = pl[q];
            if (!(kind.cpu[q] == 1 || pol[a * NP + b] > 0) || young[a * NP + b] > 0 || (sinks >= 0 && (a != sinks || b != over))) continue;
            n += dot(cross(w[a] - w[b], at(c)), at(q) - at(c)) * R_KM / m.dx > -12;
        }
        if (n) out.push_back({(int32_t)c, per * n * std::sqrt(std::clamp(age.cpu[c], 0.0f, 80.0f))});
    });
    Edges r;
    for (auto& e : v) r.cell.push_back(e.c), r.kg.push_back(e.kg);
    return r;
}

void Tectonics::velocities(std::optional<double> relax) {
    auto& g = gpu();
    for (auto& b : {torque_, pair_, stat_}) g.fill(b);
    const Hanging h = hanging();
    if (h.all) g.fill(hang_, 0x3f800000);                                    // 1.0
    else {
        g.fill(hang_);
        if (!h.cell.empty()) g.run("k_put", (uint32_t)h.cell.size(), {g.array(h.cell), g.array(h.share), hang_});
    }
    run("k_torque", {m.g_pos, m.g_nb, m.g_area, plate.gpu, kind.gpu, age.gpu, hc.gpu, g_pol_, g_w_, g_young_, hang_, tow_, torque_, pair_, stat_}, {4 * M_PI / m.n, f_slab, f_ridge, par.suction, rub, jam});
    std::vector<int64_t> T(torque_.bytes / 8), K(pair_.bytes / 8);
    std::vector<std::pair<Gpu::Buf, void*>> want{{torque_, T.data()}, {pair_, K.data()}, {stat_, s_.data()}};
    if (plate.old) want.push_back({plate.gpu, plate.cpu.data()}), plate.old = false;
    g.read(want);
    double tq[NP][5];
    for (int i = 0; i < NP; i++)
        for (int k = 0; k < 5; k++) {
            int64_t s = 0;
            for (int j = 0; j < 32; j++) s += T[(i * 32 + j) * 5 + k];
            tq[i][k] = s / FX;
        }
    std::vector<int> ids;
    for (int i = 0; i < NP; i++) {
        size[i] = tq[i][3], csize[i] = tq[i][4];
        if (size[i] > 0) ids.push_back(i);
    }
    const int k = (int)ids.size(), N = 3 * k;
    auto A = under.matrix(plate.cpu, ids);
    std::vector<double> rhs(N);
    for (int a = 0; a < k; a++) {
        for (int d = 0; d < 3; d++) rhs[3 * a + d] = tq[ids[a]][d], A[(3 * a + d) * N + 3 * a + d] += 1e-6;
        for (int b = 0; b < k; b++) {
            const int ij = ids[a] * NP + ids[b];
            if (!s_[ij * 5 + 1]) continue;
            const int64_t* v = &K[ij * 6];
            const int at[3][3] = {{0, 3, 4}, {3, 1, 5}, {4, 5, 2}};
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) A[(3 * a + i) * N + 3 * a + j] += v[at[i][j]] / FX, A[(3 * a + i) * N + 3 * b + j] -= v[at[i][j]] / FX;
        }
    }
    const auto x = solve(std::move(A), std::move(rhs));
    std::vector<Vec3> now(NP);
    for (int a = 0; a < k; a++) now[ids[a]] = Vec3{x[3 * a], x[3 * a + 1], x[3 * a + 2]} / R_KM;
    const double r = relax ? *relax : std::min(1.0, par.dt / 3.0);
    for (int i = 0; i < NP; i++) {
        const Vec3 v = now[i] * std::min(1.0, par.vmax / std::max(norm(now[i]) * R_KM, 1e-9));
        w[i] = norm(w[i]) == 0 ? v : w[i] + (v - w[i]) * r;
        if (size[i] == 0) w[i] = {};
    }
    upload_plates();
}

// ---- 1ステップ ----------------------------------------------------------------
void Tectonics::move(double dt) {
    std::vector<std::array<float, 4>> q(NP);
    for (int i = 0; i < NP; i++) {
        const F3 v = f3(w[i]);
        const float s = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z), a = 0.5f * (s * (float)dt), k = s > 1e-9f ? std::sin(a) / s : 0;
        q[i] = {v.x * k, v.y * k, v.z * k, s > 1e-9f ? std::cos(a) : 1};
    }
    gpu().write(turn_, q.data());
    std::vector<Gpu::Num> n{dt};
    for (auto& row : tpw.a)
        for (double v : row) n.push_back(v);
    run_parts("k_move", {turn_, m.g_pos, m.g_nb}, n);
}

void Tectonics::step() {
    const double dt = par.dt;
    auto& g = gpu();
    wander(dt);
    velocities();
    move(dt);
    if (moved) moved(tpw, dt);
    carry_events(tpw, dt);
    for (auto& v : w) v = tpw * v;                                           // プレートの回転軸とホットスポットも一緒に回る
    for (auto& v : hot_pos) v = tpw * v;
    upload_plates();
    buckets();
    for (auto& b : {coll_, accr_, thin_, slab_, loss_}) g.fill(b);
    run_parts("k_overlap", {m.g_nb, cnt_, bucket_, g_pol_, lose_}, {0.68 * m.dx});
    run_parts("k_remove", {lose_, coll_, accr_, loss_, lostv_, slab_}, {par.keep_sed, par.sink});
    run_parts("k_kill", {lose_});
    create();
    resample();
    boundaries();
    tectonic_growth();
    resample();
    update_elevation();
    t += dt;
    step_no++;
    if (surface && step_no % par.erosion_every == 0) surface(*this, dt * par.erosion_every);
    reorganize();
    if (step_no % 5 == 0) watch_continents();
}

// ---- 出来事 -------------------------------------------------------------------
Happening* Tectonics::note(Happening e) {
    if (e.t < 0) return nullptr;
    return &events.emplace_back(std::move(e));
}
int Tectonics::recent(const std::string& kind, double my) const {
    return (int)std::count_if(events.begin(), events.end(), [&](auto& e) { return e.kind == kind && t - e.t <= my; });
}

// 最近の出来事の場所を、その下のプレートと一緒に動かす
void Tectonics::carry_events(const Mat3& S, double dt) {
    std::vector<Happening*> ev;
    std::vector<F3> x;
    for (auto& e : events)
        if (e.x && t - e.t < 60) ev.push_back(&e), x.push_back(f3(*e.x));
    if (ev.empty()) return;
    plate.get();
    const auto c = m.locate(x).near();
    for (size_t i = 0; i < ev.size(); i++) {
        const Vec3 a = S * rotation(w[plate.cpu[c[i]]] * dt) * *ev[i]->x;
        ev[i]->x = a / norm(a);
    }
}

// 超大陸ができたか、割れたかを見る
void Tectonics::watch_continents() {
    fetch(kind, hc, sed);
    Vec3 s;
    for (int64_t c = 0; c < m.n; c++)
        if (kind.cpu[c] == 1) s = s + at(c) * m.area[c];
    s = s / sum_if(m.n, [&](int64_t c) { return kind.cpu[c] == 1; }, [&](int64_t c) { return m.area[c]; });
    share = clump(), gather = norm(s);
    Happening e{t, "super"};
    e.x = s / norm(s);
    if (!super && share > SUPER_ON) {
        super = true;
        const int n = recent("merge", 150);
        e.text = std::format("超大陸の形成（全大陸の{:.0f}%）", share * 100);
        e.why = n ? std::format("1億5000万年の間に{}回の大陸衝突が重なり、陸が1つに集まった", n) : "離れていた大陸が動いて触れ合い、1つにつながった";
        note(e);
    } else if (super && share < SUPER_OFF) {
        super = false;
        const int n = recent("rift", 100);
        e.text = std::format("超大陸の分裂（最大大陸 {:.0f}%）", share * 100);
        e.why = n ? std::format("1億年の間に{}回の大陸の分裂が起き、割れ目が海に広がった", n) : "つながっていた大陸が離れた";
        note(e);
    }
}

// ---- 真の極移動 ---------------------------------------------------------------
// 速い極移動（1度/百万年を超える動き）を記録する。動いている間に書き始め、止まったら長さと角度を書き込む。
// 1度/百万年を下回っても、1000万年以内にまた速くなれば、1つの続きとみなす
void Tectonics::wander_log(double now, double run) {
    const Mantle& M = mantle;
    if (tpw_rate > 1.0 && run > 5) {
        if (!tp_.on) {
            tp_ = {true, now - 5};
            auto far = [&](auto& e) { return std::abs(e.t + 5 - tp_.from); };                   // 速さは直前の500万年の平均なので、少し前から比べる
            tp_.old = *std::min_element(pull_log_.begin(), pull_log_.end(), [&](auto& a, auto& b) { return far(a) < far(b); });
        }
        tp_.to = now;
        const Eigen3 e = eigh(M.I);
        tp_.gap = std::min(tp_.gap, e.w[2] - e.w[1]);
        const double a = M.shift(tp_.from, now);
        tp_.why = why::pole(tp_.old.I, {M.I_slab, M.I_hot}, M.slabs_since(t, tp_.old.t), tp_.gap);
        if (!tp_.event && a > 8) {
            Happening h{tp_.from + 2.5, "tpw", "真の極移動の開始", Vec3{0, 0, 1}, tp_.why};
            tp_.event = note(h);
        }
    } else if (tp_.on && now - tp_.to > 10) {
        if (tp_.event) {
            const double a = M.shift(tp_.from, tp_.to);
            tp_.event->text = std::format("真の極移動: {}で{:.0f}度", why::span(tp_.to - tp_.from), a), tp_.event->deg = a, tp_.event->why = tp_.why;
        }
        tp_.on = false;
    }
}

// 前のステップで沈んだ板の重さを加えて、このステップの極移動を決める
void Tectonics::wander(double dt) {
    Mantle& M = mantle;
    std::vector<int64_t> s(m.n);
    std::vector<std::pair<Gpu::Buf, void*>> want{{slab_, s.data()}};
    if (plate.old) want.push_back({plate.gpu, plate.cpu.data()}), plate.old = false;
    if (kind.old) want.push_back({kind.gpu, kind.cpu.data()}), kind.old = false;
    if (age.old) want.push_back({age.gpu, age.cpu.data()}), age.old = false;
    gpu().read(want);
    std::vector<Vec3> x;
    std::vector<double> kg, cover;
    for (int64_t c = 0; c < m.n; c++)
        if (s[c]) x.push_back(at(c)), kg.push_back(s[c] / FX * slab_kg);
    std::vector<F3> y;
    for (auto& v : M.x) y.push_back(f3(M.R * v));
    const auto spot = m.locate(y);
    for (size_t i = 0; i < y.size(); i++) cover.push_back(kind.cpu[spot.tri[i * 3]] == 1);
    M.insulate(dt, cover);
    tpw = M.step(t, dt, x, kg);
    const double run = t + dt - par.t_start;
    tpw_rate = M.shift(t + dt - 5, t + dt) / std::min(5.0, run);
    std::erase_if(pull_log_, [&](auto& e) { return !(e.t > t - 40); });
    pull_log_.push_back({t, {M.I_slab, M.I_hot}});
    wander_log(t + dt, run);
    if (step_no % 4 == 0) pull_under();
}

// マントルが、いまのプレートの底に及ぼす力と熱を写し取る
void Tectonics::pull_under() {
    const Mantle& M = mantle;
    const auto at = M.look(32);
    const auto q = M.view(at, M.pull(t));
    const auto h = M.view(at, M.hot), u = M.view(at, M.warm);
    const double k = M.par.flow ? 1 / UNIT * MYR / 1e3 : 0;
    std::vector<float> f(q.size() * 3);
    for (size_t i = 0; i < q.size(); i++)
        for (int d = 0; d < 3; d++) f[i * 3 + d] = (float)(q[i][d] * k);
    gpu().write(tow_, upsample(std::move(f), 32, m.f, false, 3).data());
    heat = upsample(std::vector<float>(h.begin(), h.end()), 32, m.f), warm = upsample(std::vector<float>(u.begin(), u.end()), 32, m.f);
}

void Tectonics::create() {
    buckets();
    owners();
    run("k_gap", {dist_, gap_}, {0.90 * m.dx});
    count_up(gap_, slot_, m.n);
    run_parts("k_dead", {dead_});
    count_up(dead_, dscan_, cap);
    gpu().run("k_list", (uint32_t)cap, {dead_, dscan_, free_});
    gpu().run("k_create", (uint32_t)m.n, p.with({m.g_pos, m.g_nb, own, g_w_, gap_, slot_, free_, thin_}), {par.dt, par.breakup});
}

void Tectonics::tectonic_growth() {
    const TectParams& P = par;
    const double dt = P.dt;
    auto& g = gpu();
    Gpu::Buf d0 = tmp_[0], v0 = tmp_[1], d1 = tmp_[2], v1 = tmp_[3], a = tmp_[4], b = tmp_[5], q0 = tmp2_[0], q1 = tmp2_[1];
    run("k_dist0", {m.g_pos, plate.gpu, btype.gpu, vn.gpu, nrm_, g_w_, d0, q0}, {P.squeeze});
    for (int i = 0; i < (int)(900 / m.dx_km); i++) run("k_dist", {m.g_pos, m.g_nb, plate.gpu, d0, q0, d1, q1}), std::swap(d0, d1), std::swap(q0, q1);
    g.fill(a);
    for (auto& s : {coll_, accr_, left_}) run("k_unfix", {s, a}, {1.0});
    g.fill(left_);
    auto rounds = [&](double km) { return std::max(1, (int)std::nearbyint(km / m.dx_km * (km / m.dx_km) / 0.43)); };      // 標準偏差 km の幅に広げるのに要る、ならしの回数
    auto spread = [&](int n, const Gpu::Buf& mask, Gpu::Buf& x, Gpu::Buf& y) {
        for (int i = 0; i < n; i++) run("k_smooth_cons", {m.g_nb, mask, x, y}), std::swap(x, y);
    };
    const int first = rounds(32.0);
    spread(first, ones_, a, b);                                              // まず海陸を問わず広げ、1か所に集中させない
    spread(rounds(P.orogen_km) - first, kind.gpu, a, b);                     // 衝突で余った地殻を、内陸まで広い幅で厚くする
    // 割れ目に引き伸ばされて出ていった分は、両側の大陸の広い幅から減らす
    g.fill(v0);
    run("k_unfix", {thin_, v0}, {-1.0});
    spread(rounds(P.rift_km), kind.gpu, v0, v1);
    g.fill(v1);
    run("k_axpy", {a, v0, v1});
    run("k_axpy", {a, relax(hc.gpu, d1, v1), hc.gpu});                       // 地殻の流動。差分だけを粒子へ戻す
    run("k_squeeze", {kind.gpu, hc.gpu, d0, q0, v0, v1}, {P.back_km, m.dx_km});
    g.fill(sums_);
    run("k_tally", {m.g_area, kind.gpu, hc.gpu, sed.gpu, v0, v1, sums_});
    std::vector<int64_t> part(256 * 3);
    g.read(sums_, part.data());
    double sum[3] = {};
    for (int i = 0; i < 256 * 3; i++) sum[i % 3] += part[i] / 1099511627776.0;
    // 大陸地殻の総量（堆積物を含む）が地球の量に釣り合うように、作られる量と削り取られる量を変える
    // （顕生代の大陸地殻は、火山弧での生成と沈み込みでの消失がほぼ同じ量だった。Clift & Vannucchi 2004）
    const double grow = clip(1.0 - (sum[0] / (P.crust_km * P.cont_frac * np_sum(m.area)) - 1.0) / 0.05, 0.25, 1.8);
    hotspots(dt);
    const int H = (int)hot_pos.size();
    std::vector<std::array<float, 4>> hot(H);
    std::vector<float> rad(H);
    for (int i = 0; i < H; i++) {
        const bool fresh = hot_age[i] < 3;                                   // 生まれたばかりのプルームは巨大な溶岩台地を作る
        hot[i] = {(float)hot_pos[i].x, (float)hot_pos[i].y, (float)hot_pos[i].z, (float)(hot_age[i] < hot_life[i] ? hot_flux[i] * (fresh ? 3.0 * std::min(hot_head[i], 3.0) : 1.0) : 0)};
        rad[i] = fresh ? HEAD_KM : 60.0;
    }
    run("k_thicken", {m.g_pos, m.g_nb, kind.gpu, hc.gpu, d0, q0, g.array(hot), g.array(rad), v0, v1, a, er_}, {H, P.arc_rate * grow, P.eat / grow / m.dx_km, P.fill, sum[2] / std::max(sum[1], 1e-12), dt});
    run_parts("k_apply", {a, er_, btype.gpu, nrm_, left_}, {dt});
}

Gpu::Buf Tectonics::relax(const Gpu::Buf& h, Gpu::Buf h0, Gpu::Buf h1) {
    gpu().copy(h0, h);
    const double k = 28.0 / m.dx_km;
    for (int i = 0; i < 8; i++) run("k_flow_crust", {m.g_nb, kind.gpu, h0, h1}, {par.smear * par.dt / (12.0 * m.dx_km * m.dx_km), 0.15 * std::min(1.0, k * k), par.crust_flow}), std::swap(h0, h1);
    return h0;
}

void Tectonics::hotspots(double dt) {
    for (double& v : hot_age) v += dt;
    for (size_t i = 0; i < hot_pos.size(); i++) {
        if (!(hot_age[i] > hot_life[i] + 40)) continue;
        // 熱い塊の縁から上がることが多い（Torsvik et al. 2014 で引用される、溶岩台地と塊の縁の対応）
        std::vector<float> q(m.n);
        for (int64_t c = 0; c < m.n; c++) q[c] = (0.05f + 4.0f * heat[c] * (1.0f - heat[c])) * m.area[c];
        const float all = np_sum(q);
        for (float& v : q) v /= all;
        hot_pos[i] = at(rng.choice(std::vector<double>(q.begin(), q.end())));
        hot_age[i] = 0, hot_life[i] = rng.uniform(60, 180);
        hot_head[i] = rng_lip.lognormal(-0.3, 0.7);                          // はじめの巨大噴火の大きさは、1回ごとに大きく違う
        const double r = M_PI * HEAD_KM * HEAD_KM * hot_flux[i] * 3.0 * hot_head[i] / 1e6 * OUT_FRAC;      // 地表に出る溶岩 km3/年
        int64_t c = 0;
        for (int64_t k = 1; k < m.n; k++)
            if (dot(at(k), hot_pos[i]) > dot(at(c), hot_pos[i])) c = k;
        fetch(kind, z);
        const bool land = kind.cpu[c] == 1;
        if (!(r > (land ? 0.8 : 1.2))) continue;
        const std::string name = land ? peril::rank(r) : "", on = !land ? "海底" : z.cpu[c] > sea ? "陸" : "浅い海";      // 浅い海: 水をかぶった大陸
        Happening e{t, "lip", std::format("{}で巨大噴火（{}溶岩 約{:.1f} km³/年）", on, name.empty() ? "" : name + "、", r), hot_pos[i], why::plume(heat[c]), why::DICE, rounded(r, 2)};
        if (Happening* h = note(e)) vents.push_back({r, land, h});
    }
}

// ---- 標高と海面 ---------------------------------------------------------------
void Tectonics::update_elevation() {
    auto& g = gpu();
    std::vector<int64_t> h(BINS);
    for (int turn = 0; turn < 2; turn++) {
        g.fill(hist_);
        std::vector<Gpu::Num> n{sea, 2600.0 * std::min(1.0, 45.0 / m.dx_km), (int32_t)CRUST_HEIGHT.size()};      // 海溝の幅は約45km。粗いマスでは平均の深さ
        for (auto& row : mantle.sea_shift().a)
            for (double v : row) n.push_back(v);
        run("k_elev", {kind.gpu, hc.gpu, sed.gpu, age.gpu, btype.gpu, m.g_nb, m.g_pos, tab_, m.g_area, z.gpu, hist_}, n);
        std::vector<std::pair<Gpu::Buf, void*>> want{{hist_, h.data()}};
        if (!turn && step_no % 5 == 0) {                                     // 海底の年齢も、ついでに読む
            if (kind.old) want.push_back({kind.gpu, kind.cpu.data()}), kind.old = false;
            if (age.old) want.push_back({age.gpu, age.cpu.data()}), age.old = false;
        }
        g.read(want);
        if (!turn && step_no % 5 == 0) {
            int64_t all = 0, old = 0;
            for (int64_t c = 0; c < m.n; c++)
                if (kind.cpu[c] == 0) all++, old += age.cpu[c] > 150;
            old_ocean_ = all ? (double)old / all : 0;
        }
        std::vector<float> area(BINS);
        for (int i = 0; i < BINS; i++) area[i] = (float)(h[i] / 1099511627776.0);
        sea = sea_from(area, par.water_km3 - ice_km3);
    }
    z.old = true;
}

// ---- プレートの再編 -----------------------------------------------------------
void Tectonics::set_plate(std::vector<int32_t> v) {                          // 格子上のプレート番号を粒子へ戻す
    plate.set(std::move(v));
    run_parts("k_set_plate", {plate.gpu});
}
int Tectonics::new_id(const std::vector<int32_t>& a, const std::vector<int32_t>& more) const {
    bool used[NP] = {};
    for (auto* v : {&a, &more})
        for (int32_t q : *v) used[q] = true;
    const int i = (int)(std::find(used, used + NP, false) - used);
    return i < NP ? i : -1;
}
void Tectonics::reset(int i, double t0) {
    for (int k = 0; k < NP; k++) {
        const int a = i * NP + k, b = k * NP + i;
        pol[a] = pol[b] = 0, since[a] = since[b] = 0, young[a] = young[b] = 0;
    }
    born[i] = (float)t0;
}

void Tectonics::reorganize() {
    const TectParams& P = par;
    const double dt = P.dt;
    std::vector<std::pair<Gpu::Buf, void*>> want{{loss_, loss.data()}};
    if (plate.old) want.push_back({plate.gpu, plate.cpu.data()}), plate.old = false;
    if (kind.old) want.push_back({kind.gpu, kind.cpu.data()}), kind.old = false;
    gpu().read(want);
    std::vector<double> mean(NP * NP), v(NP * NP);                           // 境目の海底の年齢、近づく速さ
    bool touch = false;
    for (int i = 0; i < NP * NP; i++) {
        const int32_t* s = &s_[i * 5];
        young[i] = std::max(young[i] - (float)(dt / 25.0), 0.0f);
        mean[i] = s[4] > 0 ? (double)s[3] / s[4] : 0;
        v[i] = s[1] > 0 ? s[2] / 16.0 / s[1] : 0;
        touch |= s[0] > 0 && v[i] > 0;
    }
    // どちらが沈むか: 一度決まったら、接している間は変えない
    for (int a = 0; a < NP; a++)
        for (int b = 0; b < NP; b++) {
            const int i = a * NP + b, j = b * NP + a;
            if (s_[i * 5 + 1] <= 0) { pol[i] = 0; continue; }
            if (pol[i]) continue;
            const int d = loss[i] - loss[j];
            const double age = mean[i] - mean[j];
            pol[i] = std::abs(d) > 2 ? (d > 0 ? 1 : -1) : s_[i * 5 + 4] > 0 && std::abs(age) > 1 ? (age > 0 ? 1 : -1) : 0;
        }
    // 大陸の衝突が続いたら1枚に縫い合わせる
    int most = 0;
    double top = 0;
    auto hit = [&](int i) { return s_[i * 5] * m.dx_km / 2 > 1000 && v[i] > -3; };
    auto limit = [&](int i) { return v[i] < 8 ? 25.0 : 70.0; };
    for (int i = 0; i < NP * NP; i++) {
        since[i] = hit(i) ? since[i] + (float)dt : std::max(since[i] - (float)(2 * dt), 0.0f);
        if (hit(i) && since[i] / limit(i) > top) top = since[i] / limit(i), most = i;
    }
    bool changed = false;
    std::vector<int32_t> pl = plate.cpu;
    if (hit(most) && since[most] > limit(most)) {
        int a = most / NP, b = most % NP;
        Happening e{t, "merge", "大陸衝突（プレートの合体）"};
        e.why = why::merge(s_[most * 5] * m.dx_km / 2, since[most], v[most]);
        if (size[a] < size[b]) std::swap(a, b);
        std::vector<int32_t> seam;
        Vec3 mid;
        for (int64_t c = 0; c < m.n; c++) {
            if (pl[c] != a || kind.cpu[c] != 1) continue;
            for (int k = 0; k < 6; k++)
                if (int32_t q = beside(m, c, k); pl[q] == b && kind.cpu[q] == 1) { seam.push_back((int32_t)c), mid = mid + at(c); break; }
        }
        if (!seam.empty()) e.x = at(*std::max_element(seam.begin(), seam.end(), [&](int32_t i, int32_t j) { return dot(at(i), mid) < dot(at(j), mid); }));      // 境目の真ん中に一番近いマス
        for (int32_t& q : pl)
            if (q == b) q = a;
        const double k = size[a] / (size[a] + size[b]);
        w[a] = w[a] * k + w[b] * (1 - k);
        const double old = born[a] * k + t * (1 - k);                        // 小さな大陸がぶつかっただけなら、割れにくさは変わらない
        reset(b, t), reset(a, old);
        note(e);
        changed = true;
    }
    // 分裂と沈み込みの開始
    const int n_big = (int)std::count_if(size.begin(), size.end(), [&](double s) { return s > 0.004 * m.n; });
    const double lack = std::exp(clip((P.n_plates - n_big) / 3.0, -4, 2.5));
    if (rng.random() < 0.030 * dt * lack) changed |= rift(pl, n_big, lack);
    // 古く冷えた海底は重く、不安定になって沈み始める（地球では1.5億年より古い海底は約5%しかない）
    const double wish = clip(old_ocean_ / 0.05, 0.1, 4.0);
    if (rng.random() < 0.05 * dt * wish) changed |= start_subduction(pl, wish);
    const bool docked = touch && dock(pl), clean = changed || step_no % 5 == 0;
    if (clean || docked) {
        set_plate(clean ? tidy(std::move(pl)) : std::move(pl));
        resample();
        upload_plates();
    }
}

// 付加体（北米の西部など）。プレートの合体には 1000km を超える接触が要るので、それより小さなかけら（直径1000kmの円より狭いもの）だけを移す。
// 移さないと、かけらが止まらずに大陸の中へ進み、後ろに細長い海を残す
bool Tectonics::dock(std::vector<int32_t>& pl) {
    const auto& k = kind.get();
    std::vector<int32_t> v(m.n);
    for (int64_t c = 0; c < m.n; c++) v[c] = k[c] == 1 ? pl[c] + 1 : 0;
    const auto lab = connected(m, v);
    const int n = *std::max_element(lab.begin(), lab.end()) + 1;
    std::vector<double> area(n);
    for (int64_t c = 0; c < m.n; c++)
        if (k[c] == 1) area[lab[c]] += m.area[c];
    const double least = M_PI * (500.0 / R_KM) * (500.0 / R_KM);
    std::map<int, std::array<int, NP>> votes;                                // いちばん長く接している相手へ
    for (int64_t c = 0; c < m.n; c++) {
        if (k[c] != 1 || area[lab[c]] >= least) continue;
        for (int j = 0; j < 6; j++) {
            const int32_t q = m.nb[c * 6 + j];
            if (q < 0 || pl[q] == pl[c] || k[q] != 1 || area[lab[q]] <= area[lab[c]]) continue;
            if (dot(cross(w[pl[c]] - w[pl[q]], at(c)), at(q) - at(c)) > 0) votes[lab[c]][pl[q]]++;
        }
    }
    if (votes.empty()) return false;
    for (int64_t c = 0; c < m.n; c++) {
        if (k[c] != 1) continue;
        if (auto i = votes.find(lab[c]); i != votes.end()) pl[c] = (int32_t)(std::max_element(i->second.begin(), i->second.end()) - i->second.begin());
    }
    return true;
}

int Tectonics::split(std::vector<int32_t>& pl, int p, const std::vector<uint8_t>& side) {
    const int q = new_id(pl);
    if (q < 0) return -1;
    for (int64_t c = 0; c < m.n; c++)
        if (side[c] && pl[c] == p) pl[c] = q;
    reset(q, born[p]);
    w[q] = w[p];
    auto inherit = [&](auto& M) {
        for (int k = 0; k < NP; k++) M[q * NP + k] = M[p * NP + k];
        for (int k = 0; k < NP; k++) M[k * NP + q] = M[k * NP + p];
    };
    inherit(pol), inherit(since), inherit(young);
    return q;
}

bool Tectonics::rift(std::vector<int32_t>& pl, int n_big, double lack) {
    const TectParams& P = par;
    fetch(kind, hc);
    // 大陸は、下のマントルに熱がたまってから割れる（大きいほど割れやすい）。大きすぎる海のプレートも割れる
    std::vector<float> hot(m.n);
    std::vector<double> sum(NP), wide(NP), score(NP), by[3];
    for (int64_t c = 0; c < m.n; c++) {
        hot[c] = heat[c] + (float)P.insulate * warm[c];
        if (kind.cpu[c] == 1) sum[pl[c]] += m.area[c] * hot[c], wide[pl[c]] += m.area[c];
    }
    for (auto& b : by) b.resize(NP);
    auto share = [&](int i) { return size[i] / m.n; };
    auto under = [&](int i) { return sum[i] / std::max(wide[i], 1e-12); };
    for (int i = 0; i < NP; i++) {
        const double c = 6.0 * std::pow(csize[i] / m.n, 1.5), s = share(i);
        by[0][i] = c * P.rift_cold, by[1][i] = c * 6.0 * std::max(under(i) - 0.25, 0.0), by[2][i] = 1.2 * std::pow(std::max(s - 0.10, 0.0), 1.2);
        score[i] = s < 0.02 ? 0 : (by[0][i] + by[1][i] + by[2][i]) * clip((t - born[i]) / 60.0, 0, 1);            // できたばかりのプレートは割れにくい
    }
    const double all = np_sum(score);
    if (all <= 0) return false;
    for (double& s : score) s /= all;
    const int p = (int)rng.choice(score);
    std::vector<int32_t> idx;
    std::vector<F3> x;
    for (int64_t c = 0; c < m.n; c++)
        if (pl[c] == p) idx.push_back((int32_t)c), x.push_back(f3(at(c)));
    const int64_t n = idx.size();
    // 冷えた大陸は硬いので、割れ目は熱い大陸か海を通る。海が広いだけのプレートは、海の側で割れる
    std::vector<float> ease(n), stiff(n);
    std::vector<uint8_t> cont(n), cold(n);
    const double open = 0.10 + 0.5 * std::max(share(p) - 0.10, 0.0);
    for (int64_t i = 0; i < n; i++) {
        const float h = std::clamp((hot[idx[i]] - 0.28f) / 0.35f, 0.0f, 1.0f);
        cont[i] = kind.cpu[idx[i]] == 1, cold[i] = cont[i] && h < 0.15f;
        ease[i] = (cont[i] ? 0.02f + h : (float)open) + 1e-6f;
        stiff[i] = cont[i] ? hc.cpu[idx[i]] / 40.0f * (4.0f - 3.0f * h) : 0.7f;
    }
    const float total = np_sum(ease);
    std::vector<double> cdf(n);
    for (int64_t i = 0; i < n; i++) cdf[i] = (i ? cdf[i - 1] : 0) + (double)(ease[i] / total);
    const auto warp = fbm(x, rng, 5.0, 5, 0.6);
    double best = 1e9;
    std::vector<uint8_t> side, line, a(n), near(n);
    std::vector<float> e1(n), e2(n);
    for (int turn = 0; turn < 40; turn++) {
        const double u = rng.random() * cdf.back();
        const Vec3 c = at(idx[std::min<int64_t>(std::upper_bound(cdf.begin(), cdf.end(), u) - cdf.begin(), n - 1)]);
        Vec3 d;
        d.x = rng.normal(), d.y = rng.normal(), d.z = rng.normal();
        d = d - c * dot(d, c), d = d / norm(d);
        int64_t over = 0, froze = 0;
        for (int64_t i = 0; i < n; i++) {
            const double v = dot(at(idx[i]) - c, d) + warp[i] * 0.075f;
            a[i] = v > 0, near[i] = std::abs(v) < m.dx * 1.5;
            over += a[i], froze += near[i] && cold[i];
            e1[i] = a[i] ? ease[i] : 0, e2[i] = near[i] ? stiff[i] : 0;
        }
        const double f = np_sum(e1) / total, fa = (double)over / n;
        if (std::min(f, 1 - f) < 0.15 || std::min(fa, 1 - fa) < 0.12) continue;
        if (froze * m.dx_km / 3 > 700) continue;                             // 冷えて硬い大陸は横切れない
        if (const double cost = np_sum(e2) / std::sqrt(std::min(f, 1 - f)); cost < best) best = cost, side = a, line = near;
    }
    if (side.empty()) return false;
    Happening e{t, "rift", "大陸の分裂開始", {}, why::rift(under(p), share(p), by[0][p], by[1][p], by[2][p], n_big, P.n_plates, lack), why::CHANCE};
    std::vector<uint8_t> full(m.n);
    for (int64_t i = 0; i < n; i++) full[idx[i]] = side[i];
    const int q = split(pl, p, full);
    if (q < 0) return false;
    young[p * NP + q] = young[q * NP + p] = 1, pol[p * NP + q] = pol[q * NP + p] = 0;
    std::vector<int32_t> cut, on;
    for (int64_t i = 0; i < n; i++)
        if (line[i]) {
            cut.push_back(idx[i]);
            if (cont[i]) on.push_back(idx[i]);
        }
    auto middle = [&](const std::vector<int32_t>& v) {                       // 割れ目の真ん中に一番近いマス
        Vec3 s;
        for (int32_t c : v) s = s + at(c);
        return at(*std::max_element(v.begin(), v.end(), [&](int32_t i, int32_t j) { return dot(at(i), s) < dot(at(j), s); }));
    };
    if (on.size() * m.dx_km > 1500) {
        born[p] = born[q] = (float)t;                                        // 海の側が割れただけなら、大陸の割れやすさは変わらない
        e.x = middle(on);
    } else {
        e.kind = "crack", e.text = "海のプレートが割れた", e.x = middle(cut);
        e.why = why::crack(share(p), by[2][p], by[0][p] + by[1][p], n_big, P.n_plates, lack);
    }
    note(e);
    return true;
}

// 古い海が大陸の縁（受動的縁辺）から沈み始める。海の部分が別のプレートになる
bool Tectonics::start_subduction(std::vector<int32_t>& pl, double want) {
    fetch(kind, age);
    std::vector<int32_t> idx;
    std::vector<float> wt;
    for (int64_t c = 0; c < m.n; c++) {
        if (kind.cpu[c] != 0 || !(age.cpu[c] > 90)) continue;
        bool edge = false;
        for (int k = 0; k < 6; k++)
            if (int32_t q = beside(m, c, k); kind.cpu[q] == 1 && pl[q] == pl[c]) edge = true;
        if (!edge) continue;
        const float a = std::clamp(age.cpu[c], 0.0f, 220.0f) / 100.0f;
        idx.push_back((int32_t)c), wt.push_back(a * a * a * a);
    }
    if (idx.size() * m.dx_km < 1100) return false;                           // 古い海に面した縁が短すぎる
    const float all = np_sum(wt);
    for (float& v : wt) v /= all;
    const int32_t c0 = idx[rng.choice(std::vector<double>(wt.begin(), wt.end()))];
    const int p = pl[c0];
    const Vec3 x0 = at(c0);
    Vec3 land;
    int64_t many = 0, in = 0, out = 0;
    std::vector<F3> x(m.n);
    for (int64_t c = 0; c < m.n; c++) {
        x[c] = f3(at(c)), in += pl[c] == p;
        if (pl[c] == p && kind.cpu[c] == 1 && std::acos(clip(dot(at(c), x0), -1, 1)) < 0.35) land = land + at(c), many++;
    }
    land = land / (double)many - x0;
    land = land - x0 * dot(land, x0), land = land / (norm(land) + 1e-9);
    const auto wave = fbm(x, rng, 5.0, 4);
    std::vector<int32_t> side(m.n);
    for (int64_t c = 0; c < m.n; c++) side[c] = pl[c] == p && kind.cpu[c] == 0 && -dot(at(c), land) + 0.05f * wave[c] > -0.10;
    const auto lab = connected(m, side);                                     // 選んだ点とつながった部分だけ
    std::vector<uint8_t> part(m.n);
    for (int64_t c = 0; c < m.n; c++) out += part[c] = side[c] && lab[c] == lab[c0];
    if (out < 0.008 * m.n || (double)out / in > 0.97) return false;
    const int q = split(pl, p, part);
    if (q < 0) return false;
    pol[q * NP + p] = 1, pol[p * NP + q] = -1;
    auto [cell, kg] = slab_edges(pl, q, p);                                  // 折れて沈んだ縁の重さ
    Mantle& M = mantle;
    if (!cell.empty()) {
        std::vector<F3> y;
        const Mat3 B = M.R.T();
        for (int32_t c : cell) y.push_back(f3(B * at(c)));
        const auto s = M.m.locate(y);
        Mantle::Slab b{t, std::vector<double>(M.m.n)};
        for (size_t i = 0; i < y.size(); i++) b.kg[s.tri[i * 3]] += s.wt[i].x * kg[i], b.kg[s.tri[i * 3 + 1]] += s.wt[i].y * kg[i], b.kg[s.tri[i * 3 + 2]] += s.wt[i].z * kg[i];
        for (double& v : b.kg) v *= par.start;
        M.slab.push_back(std::move(b));
    }
    note({t, "trench", "沈み込みの開始（大陸縁）", x0, why::trench(age.cpu[c0], old_ocean_, want), why::CHANCE});
    return true;
}

// 飛び地を整理する。大きな飛び地は別のプレートに、小さなものは隣に付ける
std::vector<int32_t> Tectonics::tidy(std::vector<int32_t> pl) {
    for (int turn = 0; turn < 3; turn++) {
        const auto lab = connected(m, pl);
        const int n = *std::max_element(lab.begin(), lab.end()) + 1;
        std::vector<int32_t> cnt(n), owner(n);
        for (int64_t c = 0; c < m.n; c++) cnt[lab[c]]++, owner[lab[c]] = pl[c];
        auto to = owner;
        std::vector<uint8_t> small(n);
        bool seen[NP] = {}, change = false, any = false;
        for (int64_t l : np_argsort(n, [&](int64_t i) { return -cnt[i]; })) {
            const int p = owner[l];
            if (cnt[l] < 0.0012 * m.n) small[l] = any = true;                // 地球でいえばファンデフカ程度より小さい
            else if (!seen[p]) seen[p] = true;
            else if (const int q = new_id(pl, to); q < 0) small[l] = any = true;
            else {
                to[l] = q;
                reset(q, t);
                w[q] = w[p];
                for (int k = 0; k < NP; k++) pol[q * NP + k] = pol[p * NP + k], young[q * NP + k] = young[p * NP + k];
                for (int k = 0; k < NP; k++) pol[k * NP + q] = pol[k * NP + p], young[k * NP + q] = young[k * NP + p];
                change = true;
            }
        }
        if (any) {
            std::map<int, std::array<int, NP>> votes;
            for (int64_t c = 0; c < m.n; c++) {
                if (!small[lab[c]]) continue;
                for (int k = 0; k < 6; k++)
                    if (int32_t q = m.nb[c * 6 + k]; q >= 0 && lab[q] != lab[c]) votes[lab[c]][to[lab[q]]]++;
            }
            for (auto& [l, v] : votes) to[l] = (int32_t)(std::max_element(v.begin(), v.end()) - v.begin());
            change = true;
        }
        for (int64_t c = 0; c < m.n; c++) pl[c] = to[lab[c]];
        if (!change) break;
    }
    return pl;
}

// ---- 記録 ---------------------------------------------------------------------
// 細い棚だけでつながった所は切り離して数える
double Tectonics::clump() {
    fetch(kind, hc, sed);
    std::vector<float> k(m.n);
    for (int64_t c = 0; c < m.n; c++) k[c] = kind.cpu[c] == 1 && hc.cpu[c] + sed.cpu[c] > 28.0f;      // 引き伸ばされて薄くなった縁を除く
    return biggest(std::move(k), par.f);
}

double Tectonics::closure() {
    const auto q = gpu().list<int32_t>(p.plate);
    const int64_t alive = std::count_if(q.begin(), q.end(), [](int32_t v) { return v >= 0; });
    gpu().read(loss_, loss.data());
    return (double)std::accumulate(loss.begin(), loss.end(), 0ll) * 4 * M_PI * (R_KM * R_KM) / alive / par.dt;
}

Json Tectonics::stats() {
    fetch(z, kind, age, plate, btype, hc, sed);
    const int64_t n = m.n;
    const float all = np_sum(m.area);
    std::vector<float> a(n), h(n), thick(n);
    std::vector<double> v2(n), s(NP);
    int64_t trench = 0, ridge = 0;
    for (int64_t c = 0; c < n; c++) {
        a[c] = m.area[c] / all, h[c] = z.cpu[c] - (float)sea, thick[c] = hc.cpu[c] + sed.cpu[c], s[plate.cpu[c]] += a[c];
        const double v = norm(cross(w[plate.cpu[c]], at(c))) * R_KM;
        v2[c] = v * v * a[c], trench += btype.cpu[c] == 1, ridge += btype.cpu[c] == 4;
    }
    auto land = [&](int64_t c) { return h[c] > 0; };
    auto cont = [&](int64_t c) { return kind.cpu[c] != 0; };
    auto ocean = [&](int64_t c) { return kind.cpu[c] == 0; };
    auto wide = [&](int64_t c) { return a[c]; };
    const float A = sum_if(n, land, wide), C = sum_if(n, cont, wide), V = sum_if(n, cont, [&](int64_t c) { return thick[c] * a[c]; });
    Json j = Json::object();
    j["tpw"] = tpw_rate, j["share"] = share, j["gather"] = gather, j["sup"] = super;
    j["t"] = t, j["land"] = A, j["cont"] = C, j["sea"] = sea;
    j["zland"] = sum_if(n, land, [&](int64_t c) { return h[c] * a[c]; }) / A, j["zmax"] = *std::max_element(h.begin(), h.end()), j["zmin"] = *std::min_element(h.begin(), h.end());
    j["high"] = sum_if(n, [&](int64_t c) { return h[c] > 3000; }, wide) / A;
    j["ocean_age"] = sum_if(n, ocean, [&](int64_t c) { return age.cpu[c] * a[c]; }) / sum_if(n, ocean, wide), j["vrms"] = std::sqrt(np_sum(v2));
    j["plates"] = (int)std::count_if(s.begin(), s.end(), [](double v) { return v > 0.0012; }), j["big"] = *std::max_element(s.begin(), s.end());
    j["trench_km"] = trench * m.dx_km, j["ridge_km"] = ridge * m.dx_km / 2;
    j["hc"] = V / C, j["vol"] = (double)V * 5.1e8 / 1e9;
    return j;
}

Json Tectonics::event_list() const {
    Json out = Json::array();
    for (auto& e : events) {
        Json d = Json::object();
        d["id"] = (int64_t)out.arr.size(), d["t"] = e.t, d["kind"] = e.kind, d["text"] = e.text, d["why"] = e.why, d["luck"] = e.luck;
        if (e.rate) d["rate"] = *e.rate;
        if (e.size) d["size"] = (int64_t)*e.size;
        if (e.deg) d["deg"] = *e.deg;
        if (!e.then.empty()) d["then"] = e.then;
        if (e.x) d["lon"] = rounded(std::atan2(e.x->y, e.x->x) * (180 / M_PI), 2), d["lat"] = rounded(std::asin(clip(e.x->z, -1, 1)) * (180 / M_PI), 2);
        out.push(std::move(d));
    }
    return out;
}

static Array utf32(const std::string& s) {                                   // numpy の文字の配列（1つだけ）
    std::string b;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = s[i];
        const int n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        uint32_t u = n == 1 ? c : c & (0xff >> (n + 1));
        for (int k = 1; k < n; k++) u = u << 6 | (s[i + k] & 63);
        b.append((const char*)&u, 4), i += n;
    }
    return {"U" + std::to_string(b.size() / 4), {}, {b.begin(), b.end()}};
}

Store Tectonics::save() {
    fetch(plate, kind, hc, sed, age, hard, orog, btype, vn, z, prov);
    std::vector<F3> fd(cap), fdir(m.n);
    std::vector<float> ot(cap), orogt(m.n);
    std::vector<int32_t> i(m.n);
    gpu().read({{p.fdir, fd.data()}, {p.orogt, ot.data()}, {own, i.data()}});
    for (int64_t c = 0; c < m.n; c++) fdir[c] = fd[i[c]], orogt[c] = ot[i[c]];
    std::vector<double> rot, hot;
    for (auto& v : w) rot.insert(rot.end(), {v.x, v.y, v.z});
    for (size_t k = 0; k < hot_pos.size(); k++) hot.insert(hot.end(), {hot_pos[k].x, hot_pos[k].y, hot_pos[k].z, hot_age[k], hot_life[k]});
    std::vector<float> flat(m.n * 3);
    memcpy(flat.data(), fdir.data(), flat.size() * 4);
    return {{"sea", make_scalar(sea)}, {"t", make_scalar(t)}, {"f", make_scalar((int64_t)par.f)}, {"w", make_array(rot, {NP, 3})}, {"hot", make_array(hot, {(int64_t)hot_pos.size(), 5})},
            {"fdir", make_array(flat, {m.n, 3})}, {"orogt", make_array(orogt)}, {"events", utf32(event_list().dump())},
            {"c_plate", make_array(plate.cpu)}, {"c_kind", make_array(kind.cpu)}, {"c_hc", make_array(hc.cpu)}, {"c_sed", make_array(sed.cpu)}, {"c_age", make_array(age.cpu)}, {"c_hard", make_array(hard.cpu)},
            {"c_orog", make_array(orog.cpu)}, {"c_btype", make_array(btype.cpu)}, {"c_vn", make_array(vn.cpu)}, {"c_z", make_array(z.cpu)}, {"c_prov", make_array(prov.cpu)}};
}
