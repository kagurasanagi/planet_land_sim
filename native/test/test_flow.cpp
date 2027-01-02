// つながった領域、格子の変換、川の流れと侵食。見本は tools/golden_b.py
#include <queue>

#include "gold.h"
#include "npz.h"
#include "terrain.h"
#define Say WorldSay                  // gold.h にも Say があるので、world/say.h のほうの名前を変えて読む
#include "label.h"
#include "refine.h"
#undef Say

static Test label_("label", [](Check& c) {
    const Mesh& m = get_mesh(64);
    std::vector<int32_t> v(m.n), want(m.n, -1);
    for (int64_t i = 0; i < m.n; i++) v[i] = std::sin(9 * m.pos[i * 3]) + std::sin(11 * m.pos[i * 3 + 1] + 1) * std::cos(7 * m.pos[i * 3 + 2]) > 0.3;
    for (int64_t i = 0; i < m.n; i++) {                                // 小さい番号から順に、となりへ広げる
        if (want[i] >= 0) continue;
        std::vector<int32_t> todo{want[i] = (int32_t)i};
        while (todo.size()) {
            int32_t a = todo.back();
            todo.pop_back();
            for (int k = 0; k < 6; k++)
                if (int32_t q = m.nb[a * 6 + k]; q >= 0 && want[q] < 0 && v[q] == v[a]) want[q] = (int32_t)i, todo.push_back(q);
        }
    }
    auto b = gpu().array(v);
    auto got = gpu().list<int32_t>(label(m, b));
    for (int64_t i = 0; i < m.n; i++) c.number("番号", got[i], want[i], 0);
    std::vector<int32_t> size(m.n);
    for (int32_t k : want) size[k]++;
    drop_small(m, b, 300);
    auto d = gpu().list<int32_t>(b);
    int64_t gone = 0;
    for (int64_t i = 0; i < m.n; i++) c.number("小さい領域", d[i], v[i] && size[want[i]] >= 300, 0), gone += d[i] != v[i];
    c.number("消えた領域がある", gone > 0, 1);
});

static Test transfer("transfer", [](Check& c) {
    const Mesh& m = get_mesh(32);
    std::vector<float> a(m.n);
    for (int64_t i = 0; i < m.n; i++) a[i] = (float)std::sin(5 * m.pos[i * 3] + 3 * m.pos[i * 3 + 1]);
    Transfer t;
    auto same = [&](const char* what, const Gpu::Buf& b, const std::vector<float>& want) {
        auto x = gpu().list<float>(b);
        c.number(std::string(what) + "の個数", (double)x.size(), (double)want.size(), 0);
        for (size_t i = 0; i < want.size(); i++) c.number(what, x[i], want[i], 3e-7);
    };
    same("細かくする", t.up(gpu().array(a), 32, 128), upsample(a, 32, 128)), same("粗くする", t.down(gpu().array(a), 32, 8), downsample(a, 32, 8));
    std::vector<float> one(m.n, 2.5f);                                 // 一様な値は、ならしても変わらない
    same("ならす", smooth(m, gpu().array(one), 5), one);
});

// ---- 川の流れ ----
template <class T = float> static std::vector<T> get(const Gpu::Buf& b) { return gpu().list<T>(b); }
template <class T> static Gpu::Buf put(const std::vector<T>& v) { return gpu().array(v); }
static std::vector<int32_t> below(const std::vector<float>& z, double level) {
    std::vector<int32_t> r(z.size());
    for (size_t c = 0; c < z.size(); c++) r[c] = z[c] < level;
    return r;
}
static std::vector<int64_t> steps(const std::vector<int32_t>& rec) {     // 終点までの歩数
    std::vector<int64_t> d(rec.size(), -1);
    for (size_t c = 0; c < rec.size(); c++) {
        std::vector<int32_t> way;
        int32_t r = (int32_t)c;
        for (; d[r] < 0 && rec[r] != r; r = rec[r]) way.push_back(r);
        if (d[r] < 0) d[r] = 0;
        for (int64_t k = d[r]; way.size(); way.pop_back()) d[way.back()] = ++k;
    }
    return d;
}

static Test route("flow.route", [](Check& c) {                          // 優先度付き待ち行列で水を満たす、素朴な計算と比べる
    const Mesh& m = get_mesh(32);
    Flow fl(m);
    for (int seed : {0, 1, 2}) {
        auto z = terrain(m, seed);
        auto base = below(z, quantile(z, seed ? 0.6 : 0.02));
        fl.route(put(z), put(base));
        auto rec = get<int32_t>(fl.rec);
        auto zfill = get(fl.zfill);
        for (int64_t i = 0; i < m.n; i++) {
            bool near = rec[i] == i;
            for (int k = 0; k < 6; k++) near |= rec[i] == m.nb[i * 6 + k];
            c.number("行き先はとなり", near, 1);
            int32_t r = (int32_t)i;
            for (int k = 0; k < m.n && rec[r] != r; k++) r = rec[r];
            c.number("必ず海へ着く", base[r], 1);
        }
        using At = std::pair<float, int32_t>;
        std::priority_queue<At, std::vector<At>, std::greater<At>> q;
        std::vector<float> want(m.n, INFINITY);
        for (int64_t i = 0; i < m.n; i++)
            if (base[i]) q.push({want[i] = z[i], (int32_t)i});
        while (q.size()) {
            auto [v, i] = q.top();
            q.pop();
            for (int k = 0; k < 6; k++)
                if (int32_t j = m.nb[i * 6 + k]; j >= 0 && want[j] == INFINITY) q.push({want[j] = std::max(v, z[j]), j});
        }
        for (int64_t i = 0; i < m.n; i++)
            if (!base[i]) c.number("水面", zfill[i], want[i], 1e-5);
    }
});

static Test sums("flow.sums", [](Check& c) {
    const Mesh& m = get_mesh(32);
    auto z = terrain(m, 3);
    Flow fl(m);
    fl.route(put(z), put(below(z, np_median(z))));
    auto rec = get<int32_t>(fl.rec);
    auto depth = steps(rec);
    Rng r({0});
    std::vector<float> v(m.n), b(m.n);
    for (float& x : v) x = (float)r.uniform(0, 5);
    std::vector<double> acc(v.begin(), v.end()), h(z.begin(), z.end());
    for (int64_t i : np_argsort(m.n, [&](int64_t i) { return -depth[i]; }))
        if (rec[i] != i) acc[rec[i]] += acc[i];
    auto got = get(fl.accumulate(put(v)));
    double ends = 0, all = 0;
    for (int64_t i = 0; i < m.n; i++) {
        c.number("上流の合計", got[i], acc[i], 1e-4), all += v[i];      // 固定小数点の刻みは 2^-20
        if (rec[i] == i) ends += got[i];
        b[i] = rec[i] == i ? 0.0f : 0.7f;
    }
    c.number("終点へ、全部が着く", ends, all, 1e-5);
    auto out = m.zeros();
    fl.solve(put(z), put(b), out);
    for (int64_t i : np_argsort(m.n, [&](int64_t i) { return depth[i]; }))
        if (rec[i] != i) h[i] = z[i] + b[i] * h[rec[i]];
    auto x = get(out);
    for (int64_t i = 0; i < m.n; i++) c.number("solve", x[i], h[i], 2e-5);
});

static std::vector<float> fast(const std::vector<float>& acc) {         // K Q^m
    std::vector<float> r(acc.size());
    for (size_t i = 0; i < r.size(); i++) r[i] = 1e-6f * std::sqrt(acc[i] * 1e6f);
    return r;
}
static Test mass("flow.mass", [](Check& c) {                            // 陸で減った土砂の量 = 海へ出た量
    const Mesh& m = get_mesh(64);
    auto z = terrain(m, 5);
    auto base = below(z, np_median(z));
    Flow fl(m);
    auto z0 = put(z), z1 = m.zeros(), qs = m.zeros();
    fl.route(z0, put(base));
    auto acc = get(fl.accumulate(fl.area_km2)), a = get(fl.area_km2), ga = a;
    for (int64_t i = 0; i < m.n; i++) ga[i] = a[i] / acc[i];
    fl.erode(z0, put(fast(acc)), put(ga), put(std::vector<float>(m.n, 2e5f)), 1e5, 1, z1, qs);
    auto h = get(z1), q = get(qs);
    double lost = 0, sea = 0, land = 0, lower = 0;
    for (int64_t i = 0; i < m.n; i++)
        if (base[i]) sea += q[i]; else lost += ((double)z[i] - h[i]) * a[i], land++, lower += h[i] < z[i];
    c.number("土砂の量", sea / lost, 1, 1e-3), c.number("削れた", lost > 0 && lower / land > 0.5, 1);
});

static Test lake("flow.lake", [](Check& c) {
    // 山に囲まれた湖。入った土砂の95%が、川の通り道だけでなく、湖の底全体に積もる。浅い湖は水面まで埋まり、残りは海へ出る
    const Mesh& m = get_mesh(64);
    for (double deep : {600.0, 4.0}) {
        Rng r({1});
        std::vector<double> d(m.n);
        std::vector<float> z(m.n);
        std::vector<int32_t> base(m.n);
        for (int64_t i = 0; i < m.n; i++) {
            const double x = d[i] = std::acos(clip(m.pos[i * 3 + 2], -1, 1)) * 6371, rough = r.uniform(0, 20);
            z[i] = (float)(x < 1500 ? 300 - deep : x < 3000 ? 300 + (x - 1500) + rough : x < 4500 ? 1800 - 1.2 * (x - 3000) + rough : -100);
            if (x >= 1500 && x < 4500 && std::abs(m.lon[i]) < 0.08) z[i] = 300;      // 湖の出口になる谷
            base[i] = x >= 4500;
        }
        Flow fl(m);
        auto z0 = put(z), z1 = m.zeros(), qs = m.zeros();
        fl.route(z0, put(base));
        fl.erode(z0, put(fast(get(fl.accumulate(fl.area_km2)))), m.zeros(), put(std::vector<float>(m.n, 2e5f)), 2e5, 1, z1, qs);
        auto h = get(z1), q = get(qs), a = get(fl.area_km2);
        auto rec = get<int32_t>(fl.rec);
        double into = 0, kept = 0, out = 0, lost = 0, lo = 1e9, hi = 0, least = 0;
        for (int64_t i = 0; i < m.n; i++) {
            const double dz = (double)h[i] - z[i];
            const bool in = d[i] < 1500;
            if (!in && !base[i] && d[rec[i]] < 1500) into += q[i];
            if (in) kept += dz * a[i], lo = std::min(lo, dz), hi = std::max(hi, dz);
            if (base[i]) out += q[i], least = std::min(least, (double)q[i]); else lost -= dz * a[i];
            if (in && deep < 100) c.number("水面まで埋まる", h[i], 300, 1e-4);
        }
        c.number("土砂が入る", into > 0, 1), c.number("海へ出た量", out / lost, 1, 1e-3), c.number("逆流しない", least > -1e-3 * out, 1);
        if (deep > 100) c.number("たまる割合", kept / into, 0.95, 0.02), c.number("底全体に積もる", lo > 0.9 * hi && hi > 0, 1);
        else c.number("あふれる", kept < 0.9 * into, 1);
    }
});
