#include "roadmap.h"

#include <stdexcept>

#include "npz.h"
#include "num.h"

namespace {
// 道の通る所: 町から町へ、細かい地形（約7.5km）の上で一番楽な道を求める。
// 表示のためだけに使う。歴史の計算は、マスどうしの距離と険しさだけで決まっている。谷、平地を選び、湖と海をさける。重みは、ここで決めた値
Reals trace(const People& P, const std::vector<Ints>& land, int64_t a, int64_t b, std::vector<int32_t>& loc) {
    const Fine& w = P.w;
    const State& st = *P.st;
    auto point = [&](Reals& r, const double* p) { r.insert(r.end(), p, p + 3); };
    Reals line;
    for (int64_t i : {a, b}) point(line, P.site[i] >= 0 ? &w.m.pos[P.site[i] * 3] : st.pos + i * 3);
    if (P.site[a] >= 0 && P.site[b] >= 0) {
        Ints c = land[st.cell[a]];
        c.insert(c.end(), land[st.cell[b]].begin(), land[st.cell[b]].end());
        for (size_t i = 0; i < c.size(); i++) loc[c[i]] = (int32_t)i;
        auto bad = [&](int64_t i) { return w.sea[i] ? 40.0f : w.lake[i] > 0 ? 20.0f : w.q[i] > 400 ? 1.5f : 0.0f; };
        std::vector<int32_t> from, to;
        Reals v;
        for (size_t i = 0; i < c.size(); i++)
            for (int k = 0; k < 6; k++)
                if (const int64_t q = w.m.nb[c[i] * 6 + k]; q >= 0 && loc[q] > (int32_t)i)
                    from.push_back((int32_t)i), to.push_back(loc[q]), v.push_back(1 + std::abs(w.z[c[i]] - w.z[q]) / 75 + 0.5f * (bad(c[i]) + bad(q)));
        const int64_t s = loc[P.site[a]], t = loc[P.site[b]];
        for (int64_t i : c) loc[i] = -1;
        if (s >= 0 && t >= 0) {
            const Paths p = shortest(Graph(c.size(), from, to), v, {s});
            if (std::isfinite(p.d[t])) {
                Ints path{t};
                while (path.back() != s) path.push_back(p.up[path.back()]);
                line.clear();
                for (size_t i = path.size(); i--;) point(line, &w.m.pos[c[path[i]] * 3]);
                const size_t n = path.size();
                for (int step = 0; step < 3; step++) {              // 格子のぎざぎざをならす
                    const Reals old = line;
                    for (size_t i = 3; i + 3 < n * 3; i++) line[i] = 0.25 * old[i - 3] + 0.5 * old[i] + 0.25 * old[i + 3];
                }
                Reals thin;
                for (size_t i = 0; i + 1 < n; i += 2) point(thin, &line[i * 3]);
                point(thin, &line[(n - 1) * 3]);
                line = thin;
            }
        }
    }
    for (size_t i = 0; i < line.size(); i += 3) {
        const double l = std::sqrt(dot3(&line[i], &line[i]));
        for (int k = 0; k < 3; k++) line[i + k] /= l;
    }
    return line;
}
}  // namespace

Store roadmap(const People& P) {
    const State& st = *P.st;
    auto& [edge, level] = st.roads_log.data;
    Ints used(edge.begin(), edge.end());
    std::sort(used.begin(), used.end()), used.erase(std::unique(used.begin(), used.end()), used.end());
    if (used.size() >= 65536) throw std::runtime_error("道が多すぎます");
    std::vector<uint32_t> at(st.y + 3), line_at{0};                 // 年 → 変化の始まり
    for (auto& r : st.roads_log.rows) if (r[0] + 1 < (int64_t)at.size()) at[r[0] + 1] += (uint32_t)r[1];
    for (size_t i = 1; i < at.size(); i++) at[i] += at[i - 1];
    std::vector<uint16_t> no, a, b;
    for (int32_t e : edge) no.push_back((uint16_t)(std::lower_bound(used.begin(), used.end(), e) - used.begin()));
    std::vector<Ints> land(P.S.m.n);
    for (int64_t i = 0; i < P.w.m.n; i++) if (P.cell[i] >= 0) land[P.cell[i]].push_back(i);
    std::vector<Reals> lines(used.size());
    parallel((int64_t)used.size() * 64, [&](int64_t from, int64_t to) {
        std::vector<int32_t> loc(P.w.m.n, -1);
        for (int64_t i = (from + 63) / 64; i < (to + 63) / 64; i++) lines[i] = trace(P, land, st.EI[used[i]], st.EJ[used[i]], loc);
    });
    std::vector<int16_t> pos;
    for (size_t i = 0; i < used.size(); i++) {
        a.push_back((uint16_t)st.cell[st.EI[used[i]]]), b.push_back((uint16_t)st.cell[st.EJ[used[i]]]);
        for (double v : lines[i]) pos.push_back((int16_t)std::nearbyint(v * 32767));
        line_at.push_back((uint32_t)pos.size() / 3);
    }
    return {{"rd_at", make_array(at)}, {"rd_edge", make_array(no)}, {"rd_level", make_array(std::vector<uint8_t>(level.begin(), level.end()))}, {"re_a", make_array(a)}, {"re_b", make_array(b)},
            {"rl_at", make_array(line_at)}, {"rl_pos", make_array(pos, {(int64_t)pos.size() / 3, 3})}};
}
