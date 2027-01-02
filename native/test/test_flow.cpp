// つながった領域、格子の変換、川の流れと侵食。見本は tools/golden_b.py
#include "gold.h"
#include "npz.h"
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
