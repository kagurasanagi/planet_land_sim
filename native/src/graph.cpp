#include "graph.h"

#include <limits>
#include <queue>

Graph::Graph(int64_t n, const std::vector<int32_t>& a, const std::vector<int32_t>& b) : at(n + 1), to(2 * a.size()), id(2 * a.size()) {
    for (size_t i = 0; i < a.size(); i++) at[a[i] + 1]++, at[b[i] + 1]++;
    for (int64_t i = 0; i < n; i++) at[i + 1] += at[i];
    auto k = at;
    for (size_t i = 0; i < a.size(); i++) {
        to[k[a[i]]] = b[i], id[k[a[i]]++] = (int32_t)i;
        to[k[b[i]]] = a[i], id[k[b[i]]++] = (int32_t)i;
    }
}

Paths shortest(const Graph& g, const std::vector<double>& w, const std::vector<int64_t>& from) {
    using Item = std::pair<double, int32_t>;
    Paths p{std::vector<double>(g.size(), std::numeric_limits<double>::infinity()), std::vector<int32_t>(g.size(), -1)};
    std::priority_queue<Item, std::vector<Item>, std::greater<>> q;
    for (int64_t s : from) p.d[s] = 0, q.push({0.0, (int32_t)s});
    while (!q.empty()) {
        auto [d, i] = q.top();
        q.pop();
        if (d > p.d[i]) continue;
        for (int32_t k = g.at[i]; k < g.at[i + 1]; k++) {
            double v = d + w[g.id[k]];
            int32_t j = g.to[k];
            if (v < p.d[j]) p.d[j] = v, p.up[j] = i, q.push({v, j});
        }
    }
    return p;
}

int components(const Graph& g, std::vector<int32_t>& label) {
    label.assign(g.size(), -1);
    std::vector<int32_t> todo;
    int n = 0;
    for (int64_t s = 0; s < g.size(); s++) {
        if (label[s] >= 0) continue;
        label[s] = n;
        todo.push_back((int32_t)s);
        while (!todo.empty()) {
            int32_t i = todo.back();
            todo.pop_back();
            for (int32_t k = g.at[i]; k < g.at[i + 1]; k++)
                if (label[g.to[k]] < 0) label[g.to[k]] = n, todo.push_back(g.to[k]);
        }
        n++;
    }
    return n;
}
