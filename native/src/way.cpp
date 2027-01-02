// 軍の道。planet/armies.py の way と同じ A*
#include <numeric>
#include <queue>

#include "num.h"
#include "parts.h"

void sea_links(State& w) {
    std::vector<int32_t> o(w.N);
    std::iota(o.begin(), o.end(), 0);
    std::stable_sort(o.begin(), o.end(), [&](int a, int b) { return w.SD[a] < w.SD[b]; });
    w.sea.assign(w.K, {});
    for (int i : o) {
        if (w.SD[i] >= 500) break;
        int a = w.SI[i], b = w.SJ[i];
        if (w.sea[a].size() < 4) w.sea[a].push_back({b, w.SD[i]});
        if (w.sea[b].size() < 4) w.sea[b].push_back({a, w.SD[i]});
    }
}

int64_t armies::holder(const State& w, int64_t c) { return w.occ[c] >= 0 ? w.occ[c] : w.own[c]; }
int64_t armies::land(const State& w, int64_t c) {
    const int64_t o = holder(w, c), h = w.host[c];
    return o >= 0 || h < 0 ? o : holder(w, h);
}
bool armies::shut(const State& w, const int8_t* gate, int64_t c) {
    const int64_t o = land(w, c);
    return w.is_state(o) && gate[o] <= 0;
}

int armies::way(const State& w, const int8_t* gate, int from, int goal, int most, int32_t* out) {
    using Item = std::pair<double, int32_t>;
    struct Node {
        double cost;
        int32_t came;
        uint32_t seen;
        bool done;
    };
    static thread_local std::vector<Node> node;                     // seen がいまの回の番号のものだけが有効。毎回消さなくてよい
    static thread_local uint32_t turn = 0;
    static thread_local std::vector<Item> heap;
    if ((int64_t)node.size() < w.K) node.assign(w.K, {});
    if (++turn == 0) std::fill(node.begin(), node.end(), Node{}), turn = 1;
    heap.clear();

    auto km = [&](int a) {
        const double *p = w.pos + a * 3, *q = w.pos + goal * 3;
        return std::acos(clip(p[0] * q[0] + p[1] * q[1] + p[2] * q[2], -1, 1)) * R_KM;
    };
    auto in = [&](int64_t i) { int64_t o = land(w, i); return w.is_state(o) ? (int)gate[o] : 9; };
    const double reach = 250 + 0.12 * w.y;
    heap.push_back({0.0, from});
    node[from] = {0.0, -1, turn, false};
    int done = 0;
    while (!heap.empty() && done < most) {
        int c = heap.front().second;
        std::pop_heap(heap.begin(), heap.end(), std::greater<>());
        heap.pop_back();
        if (c == goal || (goal < 0 && c != from && in(c) == 1)) {
            int n = 0;
            for (; c != from; c = node[c].came) out[n++] = c;
            std::reverse(out, out + n);
            return n;
        }
        if (node[c].done) continue;
        node[c].done = true, done++;
        const double g = node[c].cost;
        auto step = [&](int j, double road, double d) {
            if (shut(w, gate, j)) return;
            const int p = in(j);
            double k = p == 9 ? 1.5 : p == 1 ? 1.0 : p == 2 ? 2.5 : 3.0;
            double v = g + (d != 0 ? 0.6 * d + 250 : 125 * w.rough[j] * k * road);
            Node& t = node[j];
            if (t.seen != turn) t = {1e18, -1, turn, false};
            if (v < t.cost) {
                t.cost = v, t.came = c;
                heap.push_back({goal >= 0 ? v + 0.8 * km(j) : v, j});
                std::push_heap(heap.begin(), heap.end(), std::greater<>());
            }
        };
        for (int i = 0; i < 6; i++) {
            int64_t j = w.nb[c * 6 + i];
            if (j < 0) continue;
            int64_t e = w.roads_eid[c * 6 + i];
            step((int)j, e >= 0 && w.roads_q[e] > 0 ? 1 - w.roads_gain * w.roads_q[e] : 1.0, 0);
        }
        for (auto& [j, d] : w.sea[c])
            if (d < reach) step(j, 1, d);
    }
    return 0;
}
