#include "refine.h"

#include <map>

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
