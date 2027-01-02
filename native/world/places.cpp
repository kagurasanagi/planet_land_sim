#include "places.h"

#include <numeric>

#include "chronicle.h"

namespace {
double deg(double x) { return x * 180 / M_PI; }

// 点の集まりを k 個のまとまりに分ける。scipy の kmeans2(minit="++") と同じ手順
Ints kmeans(const Reals& x, int k, Rng& rng) {
    const int64_t n = x.size() / 3;
    auto far2 = [&](const double* a, const double* b) {
        double d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
        return dot3(d, d);
    };
    Reals c;
    for (int i = 0; i < k; i++) {                       // はじめの中心は、もうある中心から遠い点ほど選ばれやすい
        int64_t at = 0;
        if (!i) at = rng.integers(n);
        else {
            Reals p(n, 1e300);
            for (int64_t j = 0; j < n; j++)
                for (int q = 0; q < i; q++) p[j] = std::min(p[j], far2(&c[q * 3], &x[j * 3]));
            const double all = np_sum(p), r = rng.uniform(0, 1);
            double s = 0;
            for (at = 0; at < n - 1 && (s += p[at] / all) < r; at++) {}
        }
        c.insert(c.end(), &x[at * 3], &x[at * 3] + 3);
    }
    Ints lab(n);
    for (int step = 0; step < 10; step++) {
        Reals sum(k * 3), cnt(k);
        for (int64_t j = 0; j < n; j++) {
            double best = 1e300;
            for (int q = 0; q < k; q++)
                if (const double d = far2(&c[q * 3], &x[j * 3]); d < best) best = d, lab[j] = q;
            cnt[lab[j]]++;
            for (int a = 0; a < 3; a++) sum[lab[j] * 3 + a] += x[j * 3 + a];
        }
        for (int q = 0; q < k * 3; q++) if (cnt[q / 3] > 0) c[q] = sum[q] / cnt[q / 3];
    }
    return lab;
}

class Places {
public:
    Json out = Json::array();
    explicit Places(People& P) : P(P), C(*P.C), m(P.w.m), L(&P.L) {}
    void land_features(), seas(), lakes(), rivers();

private:
    People& P;
    Chronicle& C;
    const Mesh& m;                                     // 細かい格子
    const Land* L;                                     // いま見ている格子
    Set used;
    int64_t count = 0;

    // つながったかたまり（大きい順）
    std::vector<Ints> parts_of(const Mask& mask, size_t least) const {
        std::vector<int32_t> lab;
        std::vector<Ints> c(parts(L->m, mask, lab)), r;
        for (int64_t i = 0; i < L->m.n; i++) if (mask[i]) c[lab[i]].push_back(i);
        for (int64_t k : np_argsort(c.size(), [&](int64_t k) { return -(int64_t)c[k].size(); }))
            if (c[k].size() >= std::max<size_t>(least, 1)) r.push_back(std::move(c[k]));
        return r;
    }
    // 大きすぎるかたまりを、まとまりごとに分ける
    std::vector<Ints> split(const Ints& cells, int most) {
        const int k = (int)((cells.size() + most - 1) / most);
        if (k <= 1) return {cells};
        Reals x;
        for (int64_t c : cells) x.insert(x.end(), &L->m.pos[c * 3], &L->m.pos[c * 3] + 3);
        const Ints lab = kmeans(x, k, P.rng);
        std::vector<Ints> r(k);
        for (size_t i = 0; i < cells.size(); i++) r[lab[i]].push_back(cells[i]);
        std::erase_if(r, [](const Ints& c) { return c.size() <= 8; });
        return r;
    }
    // かたまりの中で、真ん中に一番近いマス
    static int64_t center(const Mesh& m, const Ints& cells) {
        double c[3] = {}, best = -1e9;
        for (int64_t i : cells) for (int k = 0; k < 3; k++) c[k] += m.pos[i * 3 + k] / cells.size();
        int64_t r = cells[0];
        for (int64_t i : cells) if (const double d = dot3(&m.pos[i * 3], c); d > best) best = d, r = i;
        return r;
    }
    double area(const Ints& cells) const {
        std::vector<float> a;
        for (int64_t c : cells) a.push_back(L->area[c]);
        return np_sum(a);
    }
    // 一番近い、人の住む所の言葉で名づける。戻り値: 移り変わり（年前, 名, よみ, 意味, 言語, 起こり）
    Json name(const double* pos, const std::string& head, const std::string& suffix, double stay) {
        const State& st = *P.st;
        int64_t k = 0;
        double best = -2;
        for (int64_t i = 0; i < st.K; i++) if (const double d = dot3(st.pos + i * 3, pos); d > best) best = d, k = i;
        Rng g = C.N->rng({6, count++});
        const auto h = C.N->history(C.line(k), [&](const tongues::Tongue& t, Rng& g) {
            names::Name n;
            for (int i = 0; i < 12; i++) {
                n = C.N->feature(t, g, head, [&](const std::string& s) { return used.contains(s); });
                if (!names::AVOID.contains(names::label(n, suffix))) break;       // 地球の有名な地名と同じにしない
            }
            used.insert(n.text);
            return n;
        }, stay, g);
        Json rows = Json::array();
        for (size_t i = 0; i < h.size(); i++) {
            const names::Name& n = h[i].n;
            Json r = Json::array();
            r.push(i ? st.start - h[i].y : 99999), r.push(names::label(n, suffix)), r.push(n.yomi), r.push(n.mean), r.push(n.lang), r.push(h[i].how);
            rows.push(std::move(r));
        }
        return rows;
    }
    static double stay(const std::string& suffix) {
        const auto i = names::STAY.find(suffix);
        return i == names::STAY.end() ? -1.8 : i->second;
    }
    static std::string kana(const Json& hist) { return hist.arr.back().arr[1].s; }
    Json& put(const char* kind, Json hist, double lon, double lat, double area, double angle, double length) {
        Json o = Json::object();
        o["kind"] = kind, o["kana"] = kana(hist), o["hist"] = std::move(hist), o["lon"] = lon, o["lat"] = lat, o["area"] = area, o["angle"] = angle, o["length"] = length;
        out.push(std::move(o));
        return out.arr.back();
    }
    Json& add(const char* kind, const char* suffix, const Ints& cells, const char* head, double area) {
        const double* x = &L->m.pos[center(L->m, cells) * 3];
        // 名前の向き: かたまりの長い方向。e は東向き、q は北向き
        const double l = std::hypot(x[0], x[1]) + 1e-9, e[3] = {-x[1] / l, x[0] / l, 0}, q[3] = {x[1] * e[2] - x[2] * e[1], x[2] * e[0] - x[0] * e[2], x[0] * e[1] - x[1] * e[0]};
        double ang = 0, wide = 0;
        if (const size_t n = cells.size(); n > 5) {
            double mu = 0, mv = 0, a = 0, b = 0, c = 0;
            std::vector<std::pair<double, double>> uv;
            for (int64_t i : cells) {
                double d[3];
                for (int k = 0; k < 3; k++) d[k] = L->m.pos[i * 3 + k] - x[k];
                uv.push_back({dot3(d, e), dot3(d, q)}), mu += uv.back().first / n, mv += uv.back().second / n;
            }
            for (auto [u, v] : uv) a += (u - mu) * (u - mu) / (n - 1), b += (u - mu) * (v - mv) / (n - 1), c += (v - mv) * (v - mv) / (n - 1);
            const double mid = (a + c) / 2, r = std::hypot((a - c) / 2, b);
            if (mid + r >= 2.0 * (mid - r)) ang = deg(0.5 * std::atan2(2 * b, a - c));
            wide = std::sqrt(std::max(mid + r, 0.0) * 12) * R_KM;
        }
        return put(kind, name(x, head, suffix, stay(suffix)), deg(std::atan2(x[1], x[0])), deg(std::asin(x[2])), area, ang, wide);
    }
    Json& add(const char* kind, const char* suffix, const Ints& cells, const char* head) { return add(kind, suffix, cells, head, area(cells)); }
};

void Places::land_features() {
    const Fine& w = P.w;
    const Land& G = *L;
    const int64_t n = G.m.n;
    auto where = [&](auto f) {
        Mask r(n);
        for (int64_t c = 0; c < n; c++) r[c] = G.land[c] && f(c);
        return r;
    };
    auto first = [](std::vector<Ints> v, size_t most) { if (v.size() > most) v.resize(most); return v; };
    for (const Ints& c : first(parts_of(G.land, 6), 45)) {
        const double a = area(c);
        a > 5e6 ? add("大陸", "大陸", c, "国", a) : add("島", "島", c, "島", a);
    }
    std::vector<float> top(n, -1e9f);
    for (int64_t i = 0; i < m.n; i++) if (!w.sea[i]) top[G.par[i]] = std::max(top[G.par[i]], w.z[i]);
    const Mask mountain = where([&](int64_t c) { return G.relief[c] > 260 || G.elev[c] > 1900; });
    for (const Ints& c : first(parts_of(mountain, 14), 60))
        for (const Ints& s : split(c, 300)) {
            const int64_t k = *std::max_element(s.begin(), s.end(), [&](int64_t a, int64_t b) { return top[a] < top[b]; });
            const std::string peak = kana(name(&G.m.pos[k * 3], "山", "山", stay("山")));
            Json& o = add("山脈", "山脈", s, "山");
            o["height"] = top[k], o["peak"] = peak;
        }
    struct Kind { const char *kind, *suffix, *head; std::vector<int> biome; int least, most, cap; };
    for (const Kind& q : {Kind{"砂漠", "砂漠", "砂", {15, 16}, 40, 1300, 24}, Kind{"平原", "平原", "野", {12, 13}, 50, 900, 20}, Kind{"平原", "平原", "野", {3}, 60, 900, 14},
                          Kind{"森", "大森林", "森", {1, 2, 4, 5, 6, 7, 8}, 50, 700, 20}, Kind{"凍土", "凍原", "氷", {14, 17}, 60, 900, 8}}) {
        int k = 0;
        for (const Ints& c : parts_of(where([&](int64_t c) { return !mountain[c] && std::count(q.biome.begin(), q.biome.end(), G.biome[c]); }), q.least))
            for (const Ints& s : split(c, q.most))
                if (k < q.cap) add(q.kind, q.suffix, s, q.head), k++;
    }
    for (const Ints& c : first(parts_of(where([&](int64_t c) { return G.wet[c] > 0.35; }), 7), 30)) add("湿原", "湿原", c, "沼");
    for (const Ints& c : first(parts_of(where([&](int64_t c) { return G.ice[c] > 0.5; }), 5), 16)) add("氷原", c.size() > 60 ? "氷床" : "氷原", c, "氷");
}

// 海を、岸からの距離の山ごとに分ける。広いものは洋、せまいものは海や湾
void Places::seas() {
    L = &P.S;
    const Mesh& g = L->m;
    const int64_t n = g.n;
    Mask water(n), sea(n);
    for (int64_t c = 0; c < n; c++) water[c] = !L->land[c];
    for (const Ints& c : parts_of(water, 12)) for (int64_t i : c) sea[i] = 1;
    Reals cost(n), d;
    for (int64_t c = 0; c < n; c++) cost[c] = sea[c] ? 1.0 : INFINITY;
    const Way w = way(g, cost);
    Ints shore, seeds;
    for (int64_t c = 0; c < n; c++) {
        bool near = false;
        for (int k = 0; k < 6; k++) near = near || L->land[std::max(g.nb[c * 6 + k], 0)];
        if (sea[c] && near) shore.push_back(c);
    }
    d = shortest(w.g, w.w, shore).d;
    for (int64_t c = 0; c < n; c++) if (!sea[c] || !std::isfinite(d[c])) d[c] = -1;
    for (Reals free = d; seeds.size() < 60;) {
        const int64_t c = std::max_element(free.begin(), free.end()) - free.begin();
        if (free[c] < 230) break;
        seeds.push_back(c);
        const Reals r = shortest(w.g, w.w, {c}).d;
        for (int64_t i = 0; i < n; i++) if (r[i] <= std::max(2.1 * d[c], 900.0)) free[i] = -1;
    }
    if (seeds.empty()) return;
    for (int64_t c = 0; c < n; c++) cost[c] = sea[c] ? 1 + 2500 / (d[c] + 200) : INFINITY;       // 深い所ほど通りやすくして、せまい海峡で境ができるようにする
    const Way w2 = way(g, cost);
    const Paths p = shortest(w2.g, w2.w, seeds);
    std::map<int64_t, Ints> own;
    Ints from(n, -1);
    for (int64_t c : np_argsort(n, [&](int64_t i) { return p.d[i]; }))
        if (std::isfinite(p.d[c])) from[c] = p.up[c] < 0 ? c : from[p.up[c]];
    for (int64_t c = 0; c < n; c++) if (sea[c] && from[c] >= 0) own[from[c]].push_back(c);
    for (int64_t s : seeds) {
        const Ints& c = own[s];
        if (c.empty()) continue;
        const double a = area(c), closed = (double)std::count_if(c.begin(), c.end(), [&](int64_t i) { return d[i] < 350; }) / c.size();
        const double* x = &g.pos[s * 3];
        Json& o = add(a > 2.0e7 ? "洋" : "海", a > 2.0e7 ? "洋" : a < 7e5 && closed > .8 ? "湾" : "海", c, "海", a);
        o["lon"] = deg(std::atan2(x[1], x[0])), o["lat"] = deg(std::asin(x[2])), o["angle"] = 0.0;       // 名前は一番広い所に置く
    }
}

void Places::lakes() {
    const Fine& w = P.w;
    std::vector<int32_t> lab(m.n, -1);
    std::vector<Ints> all;
    Reals area;
    for (int64_t i = 0; i < m.n; i++) {
        if (w.lake[i] <= 0 || lab[i] >= 0) continue;
        const int32_t k = (int32_t)all.size();
        Ints c{i};
        lab[i] = k;
        for (size_t a = 0; a < c.size(); a++)
            for (int j = 0; j < 6; j++)
                if (const int32_t q = m.nb[c[a] * 6 + j]; q >= 0 && w.lake[q] > 0 && lab[q] < 0) lab[q] = k, c.push_back(q);
        std::sort(c.begin(), c.end());
        double s = 0;
        for (int64_t j : c) s += m.area[j];
        all.push_back(std::move(c)), area.push_back(s * R_KM * R_KM);
    }
    Ints order = np_argsort(all.size(), [&](int64_t k) { return -area[k]; });
    if (order.size() > 40) order.resize(40);
    for (int64_t k : order) {
        if (area[k] < 4000) break;
        double salt = 0;
        for (int64_t i : all[k]) salt += w.salt[i];
        const double* x = &m.pos[center(m, all[k]) * 3];
        put("湖", name(x, "湖", salt / all[k].size() > 0.5 ? "塩湖" : "湖", 0.8), deg(std::atan2(x[1], x[0])), deg(std::asin(x[2])), area[k], 0, 0);
    }
}

// 河口から、流域の広いほうへさかのぼって本流をたどる
void Places::rivers() {
    const Fine& w = P.w;
    Ints act, cand, trib;
    for (int64_t i = 0; i < m.n; i++) if (!w.sea[i] && w.q[i] > 30) act.push_back(i);
    std::vector<int32_t> up(m.n, -1);                  // いちばん大きい支流
    for (int64_t k : np_argsort(act.size(), [&](int64_t k) { return w.q[act[k]]; }))
        if (const int64_t o = act[k]; w.rec[o] != o) up[w.rec[o]] = (int32_t)o;
    for (int64_t i : act) {                            // 出口（内陸の盆地をふくむ）と、本流に合わさる大きな支流
        const int64_t r = w.rec[i];
        if (w.sea[r] || r == i || w.rec[r] == r) cand.push_back(i);
        if (up[r] != i && !w.sea[r] && r != i && w.q[i] > 900) trib.push_back(i);
    }
    cand.insert(cand.end(), trib.begin(), trib.end());
    std::stable_sort(cand.begin(), cand.end(), [&](int64_t a, int64_t b) { return w.q[a] > w.q[b]; });
    if (cand.size() > 600) cand.resize(600);
    struct River { double size, km; Ints path; };
    std::vector<River> got;
    for (int64_t s : cand) {
        River r{0, 0, {s}};
        while (up[r.path.back()] >= 0 && r.path.size() < 5000) r.path.push_back(up[r.path.back()]);
        for (size_t i = 1; i < r.path.size(); i++) {
            double d[3];
            for (int k = 0; k < 3; k++) d[k] = m.pos[r.path[i] * 3 + k] - m.pos[r.path[i - 1] * 3 + k];
            r.km += std::sqrt(dot3(d, d)) * R_KM * 1.25;                   // 1.25: 細かい蛇行の分
        }
        r.size = r.km * std::pow((double)w.q[s], 0.35);
        got.push_back(std::move(r));
    }
    std::stable_sort(got.begin(), got.end(), [](const River& a, const River& b) { return a.size > b.size; });
    if (got.size() > 70) got.resize(70);
    for (const River& r : got) {
        if (r.km < 350) continue;
        Ints land;
        for (int64_t c : r.path) if (w.lake[c] <= 0) land.push_back(c);
        if (land.empty()) land = r.path;
        const int64_t n = land.size(), at = (int64_t)(n * 0.35), c = land[at], a = land[std::max<int64_t>(at - 6, 0)], b = land[std::min(at + 6, n - 1)];
        const double dx = std::remainder((double)m.lon[a] - m.lon[b], 2 * M_PI), ang = deg(std::atan2((double)m.lat[a] - m.lat[b], dx * std::cos((double)m.lat[c])));
        Json& o = put("川", name(&m.pos[c * 3], "川", "川", r.km > 2500 ? stay("大河") : r.km > 1200 ? 0.4 : stay("川")), deg(m.lon[c]), deg(m.lat[c]), 0, ang - 180 * std::floor((ang + 90) / 180), r.km);
        std::erase_if(o.obj, [](auto& kv) { return kv.first == "area"; });
        o["flow"] = w.q[r.path[0]];
    }
}
}  // namespace

Json places(People& P) {
    Places p(P);
    p.land_features(), p.seas(), p.lakes(), p.rivers();
    return std::move(p.out);
}
