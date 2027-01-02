#include "ice.h"

static constexpr double SINK = 0.91 / 3.3;         // 氷の重みで地面が沈む割合（氷の厚さ1mあたり）
static constexpr int BLOCK = 40;                   // 収支を求め直すまでに進める回数

CoarseIce::CoarseIce(int f) : m(get_mesh(f)), km2(m.n), h_(m.zeros()), h1_(m.zeros()), d_(m.zeros()), b_(m.zeros()), bed_(m.zeros()), t_(m.zeros()), amp_(m.zeros()), p_(m.zeros()), cool_(m.zeros()), peak_(gpu().buffer(4)) {
    const float all = np_sum(m.area);
    for (int64_t c = 0; c < m.n; c++) km2[c] = m.area[c] / all * 4.0f * (float)M_PI * (float)(R_KM * R_KM);
}

std::vector<float> CoarseIce::grow(const std::vector<float>& h0, const std::vector<float>& bed, const std::vector<float>& t, const std::vector<float>& amp, const std::vector<float>& p, double years, double sea,
                                   const std::vector<float>& cool, double dry) {
    auto& g = gpu();
    g.write(h_, h0.data()), g.write(bed_, bed.data()), g.write(t_, t.data()), g.write(amp_, amp.data()), g.write(p_, p.data());
    if (cool.empty()) g.fill(cool_);
    else g.write(cool_, cool.data());
    const double wide = m.dx * R_KM * 1000 * (m.dx * R_KM * 1000);
    double at = 0, was = -1, v0 = 0, D = 1e7;
    const Gpu::Buf* ab[2] = {&h_, &h1_};
    while (at < years) {
        // 広がりやすさに合わせて時間の幅を決める。一番急な縁だけは、計算が安定する上限で頭打ちになる
        const double dt = std::min(clip(0.15 * wide / D, 2.0, 200.0), (years - at) / BLOCK + 1e-3);
        const double r = cool.empty() ? 0.0 : std::min((at + 0.5 * BLOCK * dt) / (0.9 * years), 1.0);
        g.run("k_massbal_year", m.n, {t_, amp_, p_, cool_, bed_, h_, b_}, {SINK, dt, 0.10 * wide / dt, r, dry, sea});
        g.fill(peak_);
        for (int k = 0; k < BLOCK; k++) {
            g.run("k_sia_d", m.n, {bed_, *ab[k % 2], m.g_pos, m.g_nb, d_, peak_}, {SINK, SOFT, SLIDE, 0.10 * wide / dt});
            g.run("k_sia", m.n, {bed_, *ab[k % 2], d_, b_, m.g_pos, m.g_nb, m.g_wid, m.g_area, *ab[1 - k % 2]}, {SINK, dt});
        }
        at += BLOCK * dt;
        D = std::max((double)g.list<float>(peak_)[0], 1e5);
        if (cool.empty() && (was < 0 || at - was > 3000.0)) {             // 量が変わらなくなったら終わる
            auto h = g.list<float>(h_);
            for (int64_t c = 0; c < m.n; c++) h[c] *= (float)km2[c];
            const double v = (double)np_sum(h) / 1000;
            if (was >= 0 && std::abs(v - v0) < 0.002 * std::max(v, 1e4) * (at - was) / 3000.0) break;
            was = at, v0 = v;
        }
    }
    return g.list<float>(h_);
}
