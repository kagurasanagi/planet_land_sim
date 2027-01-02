#include "lines.h"
#include "story.h"
#include <algorithm>
#include <cstring>
#include <queue>
#include <thread>
#include <unordered_map>

namespace atlas {

static float packed(V3 u) { const uint32_t z = (uint32_t)(uint8_t)(int8_t)std::lround(u.x * 127) | (uint32_t)(uint8_t)(int8_t)std::lround(u.y * 127) << 8 | (uint32_t)(uint8_t)(int8_t)std::lround(u.z * 127) << 16; float f; memcpy(&f, &z, 4); return f; }
static V3 hermite(V3 p, V3 m, V3 q, V3 n, float x) { const float x2 = x * x, x3 = x2 * x; return p * (2 * x3 - 3 * x2 + 1) + m * (x3 - 2 * x2 + x) + q * (3 * x2 - 2 * x3) + n * (x3 - x2); }
static V3 slope(V3 p, V3 m, V3 q, V3 n, float x) { const float x2 = x * x; return (q - p) * (6 * x - 6 * x2) + m * (3 * x2 - 4 * x + 1) + n * (3 * x2 - 2 * x); }
static uint64_t keyOf(const float* p) { uint32_t u[3]; memcpy(u, p, 12); uint64_t h = u[0] * 0x9e3779b97f4a7c15ull; h = (h ^ h >> 31 ^ u[1]) * 0xbf58476d1ce4e5b9ull; return (h ^ h >> 29 ^ u[2]) * 0x94d049bb133111ebull; }

// 場所だけで決まる、なめらかなずれ（各成分 -1〜1）
static V3 hash(int x, int y, int z) { uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; h *= 0x9e3779b1u; h ^= h >> 16; return {(h & 1023) / 511.5f - 1, (h >> 10 & 1023) / 511.5f - 1, (h >> 20 & 1023) / 511.5f - 1}; }
static V3 wave(V3 p) {
    const int x = (int)std::floor(p.x), y = (int)std::floor(p.y), z = (int)std::floor(p.z); float fx = p.x - x, fy = p.y - y, fz = p.z - z;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
    auto row = [&](int j, int l) { return hash(x, j, l) * (1 - fx) + hash(x + 1, j, l) * fx; };
    return (row(y, z) * (1 - fy) + row(y + 1, z) * fy) * (1 - fz) + (row(y, z + 1) * (1 - fy) + row(y + 1, z + 1) * fy) * fz;
}

// ---- 川 ----------------------------------------------------------------------
// 1行は、格子点 a から b、c へ流れる所の、a と b の中間から b と c の中間まで。流量の大きい順に並ぶ
std::vector<float> riverLines(const float* rv, size_t rn) {
    std::vector<float> seg(rn * LINE * BEND);
    if (!rn) return seg;
    auto at = [&](size_t i, int k) { const float* q = rv + i * 10 + k * 3; return V3{q[0], q[1], q[2]}; };
    double span = 0; for (size_t i = 0; i < rn; i += 64) span += length(at(i, 2) - at(i, 0));
    const float cellLen = (float)std::fmax(span / std::fmax((double)((rn + 63) / 64), 1), 1e-5);      // 計算の格子の間隔
    // 行 i の a を、節 i とする。川の終わり（海や氷に入る所）は、行のない節
    std::unordered_map<uint64_t, int> head, last; head.reserve(rn * 2);
    for (size_t i = 0; i < rn; i++) head.emplace(keyOf(rv + i * 10), (int)i);
    std::vector<V3> p(rn); std::vector<int> down(rn, -1), up(rn, -1), to(rn);                        // 節の位置、下流の節、一番大きな上流の節、行の b の節
    auto across = [](V3 m, V3 q) { return normalize(m * (2 * dot(m, q)) - q); };                     // 中間の点 m をはさんで、q の反対側
    for (size_t i = 0; i < rn; i++) p[i] = across(at(i, 0), at(i, 1));
    for (size_t i = 0; i < rn; i++) {
        auto j = head.find(keyOf(rv + i * 10 + 6));
        if (j != head.end() && j->second != (int)i) { to[i] = down[i] = j->second; if (up[to[i]] < 0) up[to[i]] = (int)i; continue; }
        const auto e = last.emplace(keyOf(rv + i * 10 + 3), (int)p.size());
        to[i] = e.first->second;
        if (e.second) { p.push_back(at(i, 1)); up.push_back((int)i); down.push_back(-1); }
        down[i] = to[i];
    }
    // 格子のぎざぎざをならす。格子の間隔の0.4倍までしか動かさない
    const std::vector<V3> raw = p;
    for (int k = 0; k < 5; k++) { const std::vector<V3> q = p; for (size_t i = 0; i < rn; i++) if (up[i] >= 0) {
        const V3 o = normalize(q[i] * 2 + q[up[i]] + q[down[i]]) - raw[i]; const float l = length(o), m = 0.4f * cellLen;
        p[i] = normalize(raw[i] + o * (l > m ? m / l : 1));
    } }
    std::vector<V3> way(p.size());                                                                    // 節での流れ。支流も、本流のこの向きに合わせて入る
    for (size_t i = 0; i < p.size(); i++) way[i] = up[i] >= 0 && down[i] >= 0 ? (p[down[i]] - p[up[i]]) * 0.5f : down[i] >= 0 ? p[down[i]] - p[i] : up[i] >= 0 ? p[i] - p[up[i]] : V3{0, 0, 0};
    // 蛇行（表示用）。場所だけで決まるずれなので、上流と下流の線分は離れない
    auto wander = [&](V3 p) { V3 o = wave(p * (1 / (0.55f * cellLen))) * (0.30f * cellLen) + wave(p * (1 / (0.20f * cellLen))) * (0.11f * cellLen); return normalize(p + (o - p * dot(o, p))); };
    auto work = [&](size_t from, size_t till) { for (size_t i = from; i < till; i++) {
        const int b = to[i], c = b < (int)rn ? down[b] : -1;                                          // c がなければ、b で終わる
        const float flow = rv[i * 10 + 9];
        auto part = [&](float s, auto&& f) {
            if (c < 0) return f(p[i], way[i], p[b], way[b], 0.5f + 0.5f * s);
            return s < 0.5f ? f(p[i], way[i], p[b], way[b], 0.5f + s) : f(p[b], way[b], p[c], way[c], s - 0.5f);
        };
        V3 w[BEND + 1]; float turn[BEND + 1];      // turn: つなぎ目ごとの流れの向き。となりの線分と同じ向きに切ると、太い川でも岸がつながる
        for (int t = 0; t <= BEND; t++) w[t] = wander(normalize(part(t / (float)BEND, hermite)));
        const float half = 0.9f * std::pow(flow / 500, 0.42f) / 6371, reach = std::fmax(cellLen * 0.08f, half);
        for (int t = 0; t <= BEND; t++) {
            if (t && t < BEND && half < cellLen * 0.08f) { turn[t] = packed(normalize(w[t + 1] - w[t - 1])); continue; }
            const float s = t / (float)BEND; const V3 o = normalize(part(s, hermite)), g = normalize(part(s, slope)) * reach;
            turn[t] = packed(normalize(wander(normalize(o + g)) - wander(normalize(o - g))));
        }
        float* o = &seg[i * LINE * BEND];
        for (int t = 0; t < BEND; t++) for (float x : {w[t].x, w[t].y, w[t].z, flow, w[t + 1].x, w[t + 1].y, w[t + 1].z, turn[t], turn[t + 1]}) *o++ = x;
    } };
    std::vector<std::thread> th; const size_t each = rn / 4 + 1;
    for (size_t k = 0; k < rn; k += each) th.emplace_back(work, k, std::min(k + each, rn));
    for (auto& x : th) x.join();
    return seg;
}

// ---- 街道 --------------------------------------------------------------------
void RoadNet::build(const Story& s) {
    const int n = s.roads;
    line.assign(n, {}); rank.clear(); load.clear(); a.resize(n); b.resize(n); km.assign(n, 0); cell.clear();
    std::unordered_map<int, int> node;
    auto nodeOf = [&](int c) { const auto e = node.emplace(c, (int)cell.size()); if (e.second) cell.push_back(c); return e.first->second; };
    std::vector<float> life(n, 0); std::vector<int> since(n, -1);                                      // 街道だった年数
    for (int y = 0; y < s.roadYears; y++) for (uint32_t i = s.rd_at[y]; i < s.rd_at[y + 1]; i++) { const int e = s.rd_edge[i]; if (e >= n) continue; if (since[e] >= 0) life[e] += y - since[e]; since[e] = s.rd_level[i] == 2 ? y : -1; }
    for (int e = 0; e < n; e++) if (since[e] >= 0) life[e] += s.roadYears - since[e];
    // 道すじを、両端から30kmおきの点にまとめる（同じ町から並んで出る道は、分かれる所まで重なる）。平らな土地の長い直線は、4kmまでのゆるい曲がりを付ける（表示用）
    std::vector<std::vector<V3>> way(n);
    for (int e = 0; e < n; e++) {
        a[e] = nodeOf(s.re_a[e]); b[e] = nodeOf(s.re_b[e]);
        std::vector<V3> p; std::vector<float> d;
        for (uint32_t i = s.rl_at[e]; i < s.rl_at[e + 1]; i++) { const V3 q = normalize({s.rl_pos[3 * i] / 32767.0f, s.rl_pos[3 * i + 1] / 32767.0f, s.rl_pos[3 * i + 2] / 32767.0f}); d.push_back(p.empty() ? 0 : d.back() + length(q - p.back())); p.push_back(q); }
        if (p.size() < 2 || d.back() < 1e-6f) continue;
        km[e] = d.back() * 6371;
        const int m = std::max((int)((km[e] - 30) / 60), 0); const float all = d.back(), gap = 30 / 6371.0f;
        std::vector<float> stop{0}; for (int j = 1; j <= m; j++) stop.push_back(j * gap);
        if (all - 2 * m * gap > 2 * gap) stop.push_back(all / 2);
        for (int j = m; j >= 0; j--) stop.push_back(all - j * gap);
        size_t k = 0;
        for (const float x : stop) { while (k + 2 < p.size() && d[k + 1] < x) k++; way[e].push_back(normalize(p[k] + (p[k + 1] - p[k]) * clampf((x - d[k]) / std::fmax(d[k + 1] - d[k], 1e-9f), 0, 1)));
            const V3 q = way[e].back(), o = wave(q * (6371 / 55.0f)) * (4 / 6371.0f * std::fmin(std::fmin(x, all - x) / gap, 1)); way[e].back() = normalize(q + (o - q * dot(o, q))); }
    }
    at.assign(cell.size() + 1, 0); next.assign(2 * n, 0);
    for (int e = 0; e < n; e++) at[a[e] + 1]++, at[b[e] + 1]++;
    for (size_t i = 1; i < at.size(); i++) at[i] += at[i - 1];
    { auto k = at; for (int e = 0; e < n; e++) next[k[a[e]]++] = e, next[k[b[e]]++] = e; }
    // 節での線の向き。まっすぐに近い2本の道を組にして、同じ向きで通す。組にならない道は枝で、並んで出る道があればその向き、なければ自分の向きで出る
    std::vector<std::pair<V3, V3>> tip(n);                                                            // 両端での、区間の外へ（a では後ろ、b では前）続く向き
    auto lead = [&](int e, int v) { const auto& w = way[e]; return v == a[e] ? normalize(w[1] - w[0]) : normalize(w[w.size() - 2] - w.back()); };
    for (int e = 0; e < n; e++) if (way[e].size() > 1) tip[e] = {lead(e, a[e]), lead(e, b[e]) * -1};
    struct Pair { float score; int e, f; };
    for (int v = 0; v < (int)cell.size(); v++) {
        std::vector<Pair> t;
        for (int i = at[v]; i < at[v + 1]; i++) for (int j = at[v]; j < i; j++) {
            const int e = next[i], f = next[j]; if (way[e].size() < 2 || way[f].size() < 2) continue;
            const float c = -dot(lead(e, v), lead(f, v));
            if (c > -0.5f) t.push_back({(1 + c) * (0.2f + std::sqrt(std::fmin(life[e], life[f]) / std::max(s.roadYears, 1))), e, f});      // 長く使った道どうしを優先する
        }
        std::stable_sort(t.begin(), t.end(), [](const Pair& x, const Pair& y) { return x.score > y.score; });
        std::vector<int> done;
        for (const Pair& q : t) {
            if (std::count(done.begin(), done.end(), q.e) || std::count(done.begin(), done.end(), q.f)) continue;
            done.push_back(q.e); done.push_back(q.f);
            const V3 u = normalize(lead(q.e, v) - lead(q.f, v));                                       // f から来て、e へ出る向き
            (a[q.e] == v ? tip[q.e].first : tip[q.e].second) = a[q.e] == v ? u : u * -1;
            (a[q.f] == v ? tip[q.f].first : tip[q.f].second) = a[q.f] == v ? u * -1 : u;
        }
        auto leave = [&](int e) { return a[e] == v ? tip[e].first : tip[e].second * -1; };            // 町から外への向き
        for (int i = at[v]; i < at[v + 1]; i++) {
            const int e = next[i]; if (way[e].size() < 2 || std::count(done.begin(), done.end(), e)) continue;
            int f = -1; float most = 0.85f; for (int g : done) if (const float c = dot(lead(e, v), lead(g, v)); c > most) most = c, f = g;
            if (f >= 0) { const V3 u = leave(f); (a[e] == v ? tip[e].first : tip[e].second) = a[e] == v ? u : u * -1; }
        }
    }
    for (int e = 0; e < n; e++) {
        const auto& p = way[e]; const int m = (int)p.size(); if (m < 2) continue;
        // 点の間隔の平方根で刻む形の Catmull-Rom。間隔がばらばらでも輪にならない
        auto step = [&](int i) { return std::sqrt(std::fmax(length(p[i + 1] - p[i]), 1e-6f)); };
        std::vector<V3> g(m);
        for (int i = 1; i + 1 < m; i++) g[i] = (p[i] - p[i - 1]) * (1 / step(i - 1)) - (p[i + 1] - p[i - 1]) * (1 / (step(i - 1) + step(i))) + (p[i + 1] - p[i]) * (1 / step(i));
        g[0] = tip[e].first * step(0); g[m - 1] = tip[e].second * step(m - 2);
        for (int i = 0; i + 1 < m; i++) {
            const float d = step(i); const V3 u = g[i] * d, v = g[i + 1] * d, c = normalize(p[i + 1] - p[i]);
            const float bend = std::acos(clampf(dot(normalize(u), c), -1, 1)) + std::acos(clampf(dot(normalize(v), c), -1, 1));
            const int cut = std::min(std::max((int)std::ceil(bend / 0.10f), 1), 8);                       // 曲がる所ほど、細かく分ける
            V3 q = p[i]; float t = packed(normalize(u));
            for (int k = 1; k <= cut; k++) {
                const float x = k / (float)cut; const V3 r = k == cut ? p[i + 1] : normalize(hermite(p[i], u, p[i + 1], v, x)); const float w = packed(normalize(slope(p[i], u, p[i + 1], v, x)));
                for (float z : {q.x, q.y, q.z, 0.0f, r.x, r.y, r.z, t, w}) line[e].push_back(z);
                q = r; t = w;
            }
        }
    }
}

// 道の太さ。国ごとに、人が都へ一番近い道を通るとして、区間ごとに通る人口を足していく。となりの国との道では、両国の小さいほうの2割を、都から都へ通す
void RoadNet::rate(const std::vector<uint8_t>& level, const std::vector<uint16_t>& own, const std::vector<float>& mass, const std::vector<int>& seat) {
    const int n = (int)line.size(), K = (int)cell.size();
    std::vector<int> land(K, 0), up(K, -1), order; std::vector<float> dist(K, 1e30f), sum(K, 0), pass(K, 0); std::vector<char> done(K, 0);
    load.assign(n, 0); rank.assign(n, NO_ROAD); order.reserve(K);
    for (int v = 0; v < K; v++) if (cell[v] < (int)own.size()) land[v] = own[cell[v]], sum[v] = mass[cell[v]];
    typedef std::pair<float, int> Q; std::priority_queue<Q, std::vector<Q>, std::greater<Q>> go;
    auto walk = [&](int root) {
        dist[root] = 0; go.push({0.0f, root});
        while (!go.empty()) {
            const int v = go.top().second; go.pop();
            if (done[v]) continue;
            done[v] = 1; order.push_back(v);
            for (int i = at[v]; i < at[v + 1]; i++) {
                const int e = next[i], w = a[e] == v ? b[e] : a[e]; if (!level[e] || done[w] || land[w] != land[v]) continue;
                const float d = dist[v] + km[e] * (level[e] == 2 ? 1 : 1.3f);
                if (d < dist[w]) { dist[w] = d; up[w] = e; go.push({d, w}); }
            }
        }
    };
    for (int v = 0; v < K; v++) if (land[v] && land[v] < (int)seat.size() && seat[land[v]] == cell[v]) walk(v);
    std::vector<int> rest; for (int v = 0; v < K; v++) if (!done[v]) rest.push_back(v);                // 都とつながっていない道は、一番人の多い町へ集める
    std::stable_sort(rest.begin(), rest.end(), [&](int x, int y) { return sum[x] > sum[y]; });
    for (int v : rest) if (!done[v]) walk(v);
    auto drain = [&](std::vector<float>& x) { for (size_t i = order.size(); i--;) if (const int v = order[i], e = up[v]; e >= 0) { load[e] += x[v]; x[a[e] == v ? b[e] : a[e]] += x[v]; } };
    drain(sum);
    std::vector<int> root(K); for (int v : order) root[v] = up[v] < 0 ? v : root[a[up[v]] == v ? b[up[v]] : a[up[v]]];
    std::unordered_map<uint64_t, int> gate;                                                            // 2つの都の組 → 一番近い国境の道
    auto trip = [&](int e) { return dist[a[e]] + km[e] + dist[b[e]]; };
    for (int e = 0; e < n; e++) if (level[e] && land[a[e]] != land[b[e]] && land[a[e]] && land[b[e]]) {
        const int r = root[a[e]], q = root[b[e]]; const auto g = gate.emplace((uint64_t)std::min(r, q) << 32 | (uint32_t)std::max(r, q), e);
        if (!g.second && trip(e) < trip(g.first->second)) g.first->second = e;
    }
    for (const auto& g : gate) { const int e = g.second; const float x = 0.2f * std::fmin(sum[root[a[e]]], sum[root[b[e]]]); load[e] += x; pass[a[e]] += x; pass[b[e]] += x; }
    drain(pass);
    for (int e = 0; e < n; e++) rank[e] = !level[e] ? NO_ROAD : level[e] == 1 ? RUIN : load[e] >= 1.5e6f ? TRUNK : load[e] >= 3e5f ? ROAD : LANE;
}
}  // namespace atlas
