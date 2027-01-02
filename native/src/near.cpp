// scipy の cKDTree（scipy/spatial/ckdtree、BSD-3-Clause、native/third_party/scipy/LICENSE.txt）の、木の作り方とたどり方をまねたもの。
// 組の並ぶ順は歴史の乱数の使い方に関わるので、いつも同じ順にする。並べ替えの手順は GCC の標準ライブラリに合わせてあり、コンパイラの版が変わっても並びは変わらない
#include "near.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr int LEAF = 16;

template <class F> int64_t* partition(int64_t* a, int64_t* b, F yes) {
    for (;; ++a) {
        for (;; ++a)
            if (a == b) return a;
            else if (!yes(*a)) break;
        for (--b;; --b)
            if (a == b) return a;
            else if (yes(*b)) break;
        std::swap(*a, *b);
    }
}

// 根 top の下の、hole から下を、大きいものが上に来るように並べ直して v を入れる
template <class F> void sink(int64_t* a, int64_t hole, int64_t n, int64_t v, F less) {
    const int64_t top = hole;
    int64_t k = hole;
    while (k < (n - 1) / 2) {
        k = 2 * (k + 1);
        if (less(a[k], a[k - 1])) k--;
        a[hole] = a[k], hole = k;
    }
    if (n % 2 == 0 && k == (n - 2) / 2) k = 2 * (k + 1), a[hole] = a[k - 1], hole = k - 1;
    for (int64_t up = (hole - 1) / 2; hole > top && less(a[up], v); up = (hole - 1) / 2) a[hole] = a[up], hole = up;
    a[hole] = v;
}
template <class F> void heap(int64_t* first, int64_t* at, int64_t* last, F less) {
    const int64_t n = at + 1 - first;
    for (int64_t k = (n - 2) / 2; n > 1 && k >= 0; k--) sink(first, k, n, first[k], less);
    for (int64_t* i = at + 1; i < last; ++i)
        if (less(*i, *first)) {
            int64_t v = *i;
            *i = *first;
            sink(first, 0, n, v, less);
        }
    std::swap(*first, *at);
}

// std::nth_element: nth より前に小さいもの、後ろに大きいものが来るようにする
template <class F> void nth(int64_t* first, int64_t* at, int64_t* last, F less) {
    if (first == last || at == last) return;
    int depth = 0;
    for (int64_t n = last - first; n > 1; n >>= 1) depth += 2;
    while (last - first > 3) {
        if (depth-- == 0) return heap(first, at, last, less);      // 割り方が偏ったとき
        int64_t *a = first + 1, *b = first + (last - first) / 2, *c = last - 1;
        int64_t* mid = less(*a, *b) ? (less(*b, *c) ? b : less(*a, *c) ? c : a) : (less(*a, *c) ? a : less(*b, *c) ? c : b);
        std::swap(*first, *mid);
        int64_t *i = first + 1, *j = last;
        for (;; ++i) {
            while (less(*i, *first)) ++i;
            --j;
            while (less(*first, *j)) --j;
            if (i >= j) break;
            std::swap(*i, *j);
        }
        (i <= at ? first : last) = i;
    }
    for (int64_t* i = first; i != last; ++i) {
        int64_t v = *i, *j = i;
        for (; j != first && less(v, j[-1]); --j) *j = j[-1];
        *j = v;
    }
}

struct Tree {
    struct Node {
        int dim = -1;                      // -1 は葉
        double split = 0;
        int64_t from, to;
        int less = -1, more = -1;
    };
    struct Box {
        double lo[3], hi[3];
    };
    const double* x;
    double far2;                           // 距離の2乗の上限
    std::vector<int64_t> id;
    std::vector<Node> node;
    std::vector<std::array<int32_t, 2>> out;

    Box bounds(int64_t from, int64_t to) const {
        Box b;
        for (int k = 0; k < 3; k++) {
            b.lo[k] = b.hi[k] = x[id[from] * 3 + k];
            for (int64_t i = from + 1; i < to; i++) b.lo[k] = std::min(b.lo[k], x[id[i] * 3 + k]), b.hi[k] = std::max(b.hi[k], x[id[i] * 3 + k]);
        }
        return b;
    }
    int build(int64_t from, int64_t to) {
        const int me = (int)node.size();
        node.push_back({});
        node[me].from = from, node[me].to = to;
        if (to - from <= LEAF) return me;
        Box b = bounds(from, to);
        int d = 0;
        double size = 0;
        for (int k = 0; k < 3; k++)
            if (b.hi[k] - b.lo[k] > size) d = k, size = b.hi[k] - b.lo[k];
        if (b.hi[d] == b.lo[d]) return me;
        auto at = [&](int64_t i) { return x[i * 3 + d]; };
        auto less = [&](int64_t i, int64_t j) { return at(i) < at(j); };
        int64_t *p = id.data(), *first = p + from, *last = p + to, *mid = first + (to - from) / 2;
        nth(first, mid, last, less);
        double split = at(*mid);
        auto cut = [&](int64_t* end) { return partition(first, end, [&](int64_t i) { return at(i) < split; }) - p; };
        int64_t q = cut(mid);
        if (q == from) split = std::nextafter(at(*std::min_element(first, last, less)), HUGE_VAL), q = cut(last);
        int l = build(from, q), m = build(q, to);
        node[me].dim = d, node[me].split = split, node[me].less = l, node[me].more = m;
        return me;
    }
    void add(int64_t i, int64_t j) { out.push_back({(int32_t)std::min(i, j), (int32_t)std::max(i, j)}); }
    void leaves(int a, int b, bool check) {
        for (int64_t i = node[a].from; i < node[a].to; i++)
            for (int64_t j = a == b ? i + 1 : node[b].from; j < node[b].to; j++) {
                double s = 0;
                for (int k = 0; check && k < 3; k++) {
                    double d = x[id[i] * 3 + k] - x[id[j] * 3 + k];
                    s += d * d;
                }
                if (s <= far2) add(id[i], id[j]);
            }
    }
    void all(int a, int b) {               // 全部の組が近い
        const Node &p = node[a], &q = node[b];
        if (p.dim < 0 && q.dim < 0)
            leaves(a, b, false);
        else if (p.dim < 0)
            all(a, q.less), all(a, q.more);
        else if (a == b)
            all(p.less, p.less), all(p.less, p.more), all(p.more, p.more);
        else
            all(p.less, b), all(p.more, b);
    }
    void walk(int a, int b, const Box& A, const Box& B) {
        double lo = 0, hi = 0;
        for (int k = 0; k < 3; k++) {
            double n = std::max(0.0, std::max(A.lo[k] - B.hi[k], B.lo[k] - A.hi[k])), f = std::max(A.hi[k] - B.lo[k], B.hi[k] - A.lo[k]);
            lo += n * n, hi += f * f;
        }
        if (lo > far2) return;
        if (hi < far2) return all(a, b);
        const Node &p = node[a], &q = node[b];
        auto half = [](const Node& n, Box box, bool less) { return (less ? box.hi : box.lo)[n.dim] = n.split, box; };
        if (p.dim < 0 && q.dim < 0) return leaves(a, b, true);
        if (p.dim < 0) return walk(a, q.less, A, half(q, B, true)), walk(a, q.more, A, half(q, B, false));
        Box l = half(p, A, true), m = half(p, A, false);
        if (q.dim < 0) return walk(p.less, b, l, B), walk(p.more, b, m, B);
        Box l2 = half(q, B, true), m2 = half(q, B, false);
        walk(p.less, q.less, l, l2), walk(p.less, q.more, l, m2);
        if (a != b) walk(p.more, q.less, m, l2);
        walk(p.more, q.more, m, m2);
    }
};
}  // namespace

std::vector<std::array<int32_t, 2>> near_pairs(const std::vector<double>& pos, double r) {
    Tree t{pos.data(), r * r};
    const int64_t n = pos.size() / 3;
    if (!n) return {};
    for (int64_t i = 0; i < n; i++) t.id.push_back(i);
    Tree::Box b = t.bounds(0, n);
    t.build(0, n);
    t.walk(0, 0, b, b);
    return std::move(t.out);
}
