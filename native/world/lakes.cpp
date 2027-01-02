// 湖の水の釣り合い。どのくぼ地が水で満ちてあふれ、どこで蒸発して川が終わるかを、1回で求める。
//
// くぼ地どうしが、峠を越えてつながる順に木を作る。流れ込む水が、満ちた湖の蒸発より多ければ、残りが峠を越えて隣へあふれる。
// 隣も満ちれば、2つは合わさって1つの大きなくぼ地になる。
// 木の作り方は Fill-Spill-Merge（Barnes, Callaghan & Wickert 2021）の考え方による。水の体積の代わりに、流れ込みと蒸発の釣り合いを解く。
#include "lakes.h"

#include <limits>
#include <numeric>
#include <utility>

namespace {
constexpr int32_t SEA = -1;
struct Pass { int32_t a, b; float h; int64_t at; };                       // くぼ地 a と b の間の、一番低い峠。at: 同じ高さのときの順番

// くぼ地の木。はじめの k 個が葉（1つの底に流れこむ範囲）、その後が、2つが合わさった大きなくぼ地
struct Tree {
    std::vector<std::array<int32_t, 2>> kids;
    std::vector<int32_t> up, goal;                                       // 上の枝、あふれた水が入る隣のくぼ地
    std::vector<double> spill, cap, water;                               // あふれる高さ、満ちた湖が蒸発で失う水、流れ込む水
    struct Pour { int32_t d; double water; int32_t stop; bool half; };
    std::vector<Pour> todo;

    // 隣どうしの s と t。s だけが満ちていれば、残りを t へあふれさせる
    void even(int32_t s, int32_t t) {
        if (!(water[s] > cap[s] && water[s] + water[t] < cap[s] + cap[t])) return;
        const double x = water[s] - cap[s];
        water[s] = cap[s];
        water[goal[s]] += x;
        todo.push_back({goal[s], x, t, false});
    }
    // あふれた水を、枝 stop まで釣り合わせる。その途中でまたあふれることがあるので、残りの仕事を積んでおく（木は深いので、関数の入れ子にはしない）
    void settle(int32_t s, int32_t t) {
        even(s, t);
        while (!todo.empty()) {
            auto& p = todo.back();
            if (p.d == p.stop) {
                todo.pop_back();
                continue;
            }
            const int32_t over = up[p.d];
            if (!p.half) {
                p.half = true;
                even(p.d, kids[over][kids[over][0] == p.d]);
            } else {                                                     // 下の枝には、すでにあふれた分も残っているので、合計し直さない
                water[over] += p.water;
                p.d = over, p.half = false;
            }
        }
    }
};
}  // namespace

Balance balance(const Mesh& m, const std::vector<float>& z, const std::vector<uint8_t>& sea, const std::vector<int32_t>& rec, const std::vector<double>& src, const std::vector<double>& need, double min_depth, int min_cells) {
    const int64_t n = m.n;
    Balance r;
    std::vector<int32_t> root = rec, leaf(n, SEA), pit;
    for (int64_t c = 0; c < n; c++) {
        int32_t e = (int32_t)c;
        while (root[e] != e) e = root[e];
        for (int32_t i = (int32_t)c; i != e;) i = std::exchange(root[i], e);      // 通った道を縮めておく
    }
    for (int64_t c = 0; c < n; c++)
        if (rec[c] == c && !sea[c]) leaf[c] = (int32_t)pit.size(), pit.push_back((int32_t)c);
    const int32_t k = (int32_t)pit.size();
    if (!k) return r;
    for (int64_t c = 0; c < n; c++)
        if (root[c] != c) leaf[c] = leaf[root[c]];                        // マス → くぼ地（海へ流れるなら SEA）

    // くぼ地どうしの峠（低い順）。同じ高さのときの順番は、川の道すじ（flow.hlsl の k_saddle）とそろえる
    std::vector<Pass> E;
    for (int64_t c = 0; c < n; c++)
        for (int j = 0; j < 6; j++) {
            const int32_t q = m.nb[c * 6 + j];
            if (q > c && leaf[c] != leaf[q]) E.push_back({std::min(leaf[c], leaf[q]), std::max(leaf[c], leaf[q]), std::max(z[c], z[q]), c * 6 + j});
        }
    std::sort(E.begin(), E.end(), [](auto& x, auto& y) { return std::tie(x.a, x.b, x.h, x.at) < std::tie(y.a, y.b, y.h, y.at); });
    E.erase(std::unique(E.begin(), E.end(), [](auto& x, auto& y) { return x.a == y.a && x.b == y.b; }), E.end());
    std::sort(E.begin(), E.end(), [](auto& x, auto& y) { return std::tie(x.h, x.at) < std::tie(y.h, y.at); });

    Tree t;
    t.kids.resize(k), t.up.assign(k, -1), t.goal.assign(k, SEA), t.spill.assign(k, std::numeric_limits<double>::infinity());
    std::vector<int32_t> dsu(k + 1), top(k + 1), wet;                     // k 番は海
    std::iota(dsu.begin(), dsu.end(), 0), std::iota(top.begin(), top.end(), 0);
    auto find = [&](int32_t x) {
        while (dsu[x] != x) x = dsu[x] = dsu[dsu[x]];
        return x;
    };
    for (auto& e : E) {
        int32_t x = e.a, y = e.b, A = find(x == SEA ? k : x), B = find(y);
        if (A == B) continue;
        const int32_t S = find(k);
        if (B == S) std::swap(x, y), std::swap(A, B);
        if (A == S) {                                                     // 海へつながった組に、y の組があふれる
            t.spill[top[B]] = e.h, t.goal[top[B]] = x;
            wet.push_back(top[B]);
            dsu[B] = A;
            continue;
        }
        const int32_t p = top[A], q = top[B], made = (int32_t)t.up.size();
        t.spill[p] = t.spill[q] = e.h, t.goal[p] = y, t.goal[q] = x, t.up[p] = t.up[q] = made;
        t.kids.push_back({p, q}), t.up.push_back(-1), t.goal.push_back(SEA), t.spill.push_back(std::numeric_limits<double>::infinity());
        dsu[B] = A, top[A] = made;
    }
    const int32_t N = (int32_t)t.up.size();
    std::vector<char> ends_at_sea(N);
    for (int32_t d : wet) ends_at_sea[d] = 1;

    // 木の葉を、同じ枝のものが続くように並べる。lo〜hi: その枝の葉の範囲
    std::vector<int32_t> lo(N), hi(N), tops, stack;
    int32_t pos = 0;
    for (int32_t d = 0; d < N; d++)
        if (t.up[d] < 0) tops.push_back(d);
    for (int32_t d : tops) {
        stack = {d};
        while (!stack.empty()) {
            const int32_t v = stack.back();
            stack.pop_back();
            if (v < k) lo[v] = pos, hi[v] = ++pos;
            else stack.push_back(t.kids[v][1]), stack.push_back(t.kids[v][0]);
        }
    }
    for (int32_t d = k; d < N; d++) lo[d] = lo[t.kids[d][0]], hi[d] = hi[t.kids[d][1]];

    // マスごとに、水につかる一番小さい枝を探す（あふれる高さは、上の枝ほど高い）
    std::vector<std::vector<int32_t>> anc(1, t.up);                       // 2^i 上の枝
    for (int32_t d = 0; d < N; d++)
        if (anc[0][d] < 0) anc[0][d] = d;
    while (true) {
        auto& a = anc.back();
        std::vector<int32_t> b(N);
        for (int32_t d = 0; d < N; d++) b[d] = a[a[d]];
        if (a == b) break;
        anc.push_back(std::move(b));
    }
    std::vector<int32_t> cell;                                            // 水につかるかもしれないマス
    std::vector<int64_t> num(N), from(k + 1);
    t.cap.assign(N, 0);
    for (int64_t c = 0; c < n; c++) {
        if (leaf[c] < 0 || !(z[c] < t.spill[anc.back()[leaf[c]]] - min_depth)) continue;
        cell.push_back((int32_t)c), from[lo[leaf[c]] + 1]++;
        int32_t at = leaf[c];
        for (size_t i = anc.size(); i-- > 0;)
            if (t.spill[anc[i][at]] - min_depth <= z[c]) at = anc[i][at];
        if (t.spill[at] - min_depth <= z[c]) at = anc[0][at];
        t.cap[at] += need[c], num[at]++;
    }
    for (int32_t d = k; d < N; d++)
        for (int32_t s : t.kids[d]) t.cap[d] += t.cap[s], num[d] += num[s];
    for (int32_t d = 0; d < N; d++)
        if (num[d] < min_cells) t.cap[d] = 0;
    t.water.assign(N, 0);
    for (int64_t c = 0; c < n; c++)
        if (leaf[c] >= 0) t.water[leaf[c]] += src[c];

    // 海から遠い組から順に、葉から上へ
    std::vector<int32_t> full, out, order, nodes;
    for (int32_t d : tops)
        if (!ends_at_sea[d]) order.push_back(d);
    order.insert(order.end(), wet.rbegin(), wet.rend());
    for (int32_t v : order) {
        nodes.clear(), stack = {v};
        while (!stack.empty()) {
            const int32_t d = stack.back();
            stack.pop_back();
            if (d >= k) nodes.push_back(d), stack.push_back(t.kids[d][0]), stack.push_back(t.kids[d][1]);
        }
        std::sort(nodes.begin(), nodes.end());
        for (int32_t d : nodes) {
            auto [l, q] = t.kids[d];
            t.settle(l, q), t.settle(q, l);
            t.water[d] = t.water[l] + t.water[q];
        }
        if (t.water[v] >= t.cap[v] && ends_at_sea[v]) {
            if (t.goal[v] != SEA) t.water[t.goal[v]] += t.water[v] - t.cap[v];
            full.push_back(v);
            continue;
        }
        stack = {v};
        while (!stack.empty()) {
            const int32_t d = stack.back();
            stack.pop_back();
            if (t.water[d] >= t.cap[d] && d != v) full.push_back(d);
            else if (d < k || t.water[d] >= t.cap[t.kids[d][0]] + t.cap[t.kids[d][1]]) out.push_back(d);      // 2つとも満ちて、合わさっている
            else stack.push_back(t.kids[d][0]), stack.push_back(t.kids[d][1]);
        }
    }

    // マスを、葉の並びの順にそろえておき、枝ごとに取り出す
    for (int32_t i = 0; i < k; i++) from[i + 1] += from[i];
    std::vector<int32_t> sorted(cell.size());
    auto put = from;
    for (int32_t c : cell) sorted[put[lo[leaf[c]]]++] = c;
    auto cells = [&](int32_t d) {
        std::vector<int32_t> v;
        for (int64_t i = from[lo[d]]; i < from[hi[d]]; i++)
            if (z[sorted[i]] < t.spill[d] - min_depth) v.push_back(sorted[i]);
        return v;
    };
    for (int32_t d : out) {
        auto v = cells(d);
        std::stable_sort(v.begin(), v.end(), [&](int32_t a, int32_t b) { return z[a] < z[b]; });
        if (v.empty() && d < k) v = {pit[d]};
        if (v.empty()) continue;                                          // 海のない世界の、浅いくぼ地だけ
        r.ends.push_back({v[0], t.water[d], v});
    }
    for (int32_t d : full)
        if (t.cap[d] > 0) {
            auto v = cells(d);
            r.full.insert(r.full.end(), v.begin(), v.end());
        }
    return r;
}
