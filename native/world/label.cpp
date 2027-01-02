#include "label.h"

Gpu::Buf label(const Mesh& m, const Gpu::Buf& v) {
    auto& g = gpu();
    const uint32_t n = (uint32_t)m.n;
    constexpr int TURNS = 3;                           // 読み出しはほかの計算より遅いので、3回ごとに終わりを確かめる。終わったあとに続けても、番号は変わらない
    auto a = m.zeros<int32_t>(), b = m.zeros<int32_t>(), more = g.buffer(TURNS * 4);
    g.run("k_init", n, {a});
    for (;;) {
        g.fill(more);
        for (int t = 0; t < TURNS; t++) {
            g.copy(b, a);
            g.run("k_hook", n, {v, m.g_nb, a, b, more}, {t});
            for (int k = 0; k < 4; k++) g.run("k_label_jump", n, {b, a}), std::swap(a, b);
            std::swap(a, b);
        }
        if (!g.list<int32_t>(more).back()) return a;
    }
}

void drop_small(const Mesh& m, const Gpu::Buf& v, int cells) {
    auto lab = label(m, v), n = m.zeros<int32_t>();
    gpu().run("k_count", (uint32_t)m.n, {lab, n});
    gpu().run("k_big", (uint32_t)m.n, {lab, n, v}, {cells});
}
