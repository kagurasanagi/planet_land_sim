#include "toy.h"

#include <numeric>

Store toy_input(uint64_t seed, const Toy& o) {
    const Mesh& m = get_mesh(o.f);
    const int64_t n = m.n;
    Rng g{seed};
    std::vector<double> zero(n), walk(n, 1.0), crop(n), dens(n), relief(n), farm(n, -1.0), landf(n), X(n * 4), T(n * 12), P(n * 12);
    std::vector<uint8_t> land(n), near(n);
    Ints biome(n), E(n * 4, -1), shore;
    std::vector<float> area(n);
    for (int64_t c = 0; c < n; c++) {
        const double *x = &m.pos[c * 3], lat = std::asin(clip(x[2], -1, 1));
        land[c] = x[0] > o.edge;
        if (land[c]) crop[c] = 0.6, biome[c] = 5, dens[c] = 5, farm[c] = 9000, landf[c] = 1, shore.push_back(c);
        if (o.mountains) relief[c] = land[c] && x[2] > 0 ? 900 : 0, walk[c] = relief[c] > 0 ? 4 : 1;
        area[c] = m.area[c] * (float)(6371 * 6371);
        for (int k = 0; k < 12; k++) {                                       // 緯度だけで決めた気温と降水。1月の終わりが、北半球で一番寒い
            const double w = std::cos((k - 0.7) / 12 * 2 * M_PI), side = (lat > 0) - (lat < 0);
            T[k * n + c] = 28 - 42 * std::pow(std::fabs(std::sin(lat)), 1.6) - 16 * std::sin(lat) * w;
            P[k * n + c] = 2.5 * (1 - 0.5 * side * std::min(std::fabs(lat) / 0.3, 1.0) * w);
        }
    }
    for (int64_t c : shore)
        for (int k = 0; k < 6; k++) near[c] |= !land[std::max(m.nb[c * 6 + k], 0)];
    const Ints home = g.pick((int64_t)shore.size(), o.tongues);               // 言語ごとの中心。一番近い中心の言語を話す
    for (int64_t c : shore) {
        double best = -9;
        for (int k = 0; k < o.tongues; k++)
            if (double v = dot3(&m.pos[c * 3], &m.pos[shore[home[k]] * 3]); v > best) best = v, E[c * 4] = k;
        X[c * 4] = 1;
    }
    Ints par(o.tongues, -1), tongue(o.tongues);
    std::vector<double> age(o.tongues, 7000.0);
    std::iota(tongue.begin(), tongue.end(), 0);
    for (int k = 8; k < o.tongues; k++) par[k] = (k - 8) % 8, age[k] = 5200 + (k - 8) * 1600.0 / (o.tongues - 9);
    Store s;
    auto put = [&](const char* k, const auto& v) { s[k] = make_array(v); };
    for (const char* k : {"elev", "wet", "q", "aet", "heat"}) put(k, zero);
    put("land", land), put("crop", crop), put("biome", biome), put("walk", walk), put("relief", relief), put("sea_near", near), put("dens", dens), put("area", area), put("landf", landf);
    s["nb"] = make_array(m.nb, {n, 6}), s["pos"] = make_array(m.pos, {n, 3}), s["E"] = make_array(E, {n, 4}), s["X"] = make_array(X, {n, 4});
    s["T"] = make_array(T, {12, n}), s["P"] = make_array(P, {12, n});
    put("farm", farm), put("par", par), put("age", age), put("tongue", tongue);
    put("seed", Ints{(int64_t)seed}), put("start", Ints{o.start}), put("seats", Ints{768});
    return s;
}

std::unique_ptr<State> toy_world(uint64_t seed, int years, const Toy& o) {
    auto w = nations::begin(toy_input(seed, o));
    for (int y = 0; y < years; y++) nations::step(*w, y);
    return w;
}

const State& toy_history() {
    static const std::unique_ptr<State> w = [] {
        auto w = toy_world(1, 1501);
        nations::close(*w, 1500);
        return w;
    }();
    return *w;
}

void sound(Check& c, const std::string& what, State& w) {
    const int64_t S = w.S;
    Ints n(S);
    bool dead = false, far = false, kings = true, people = true, wars = true, lords = true, folk = true, held = true, roads = true, hosts = true;
    for (int64_t i = 0; i < w.K; i++) {
        const int64_t s = w.own[i], o = w.occ[i];
        if (w.is_state(s)) n[s]++, dead |= !w.alive[s];
        people &= std::isfinite(w.eco_N[i]) && w.eco_N[i] >= 0;
        float sum = 0;
        for (int k = 0; k < 4; k++) sum += w.folk_X[i * 4 + k];
        folk &= std::fabs(sum - 1) < 1e-3;
        if (o >= 0) held &= w.alive[o] && w.wars_war[o * S + s] > 0;
        roads &= w.roads_ease[i] <= 1 + 1e-9 && w.roads_ease[i] >= 1 - w.roads_gain - 1e-9;
    }
    for (int64_t s = 0; s < S; s++) {
        const bool a = w.alive[s];
        if (a) far |= n[s] != w.n[s] || w.own[w.cap[s]] != s, people &= w.eco_gold[s] >= 0;
        else roads &= w.roads_km[s] == 0;
        kings &= a ? w.n[s] < 3 || w.rulers_row[s] >= 0 : w.rulers_row[s] < 0;
        if (int64_t l = w.wars_lord[s]; a && l >= 0) lords &= w.alive[l] && w.wars_lord[l] < 0;
        for (int64_t t = 0; t < S; t++) {
            const int k = w.wars_war[s * S + t];
            wars &= k == w.wars_war[t * S + s] && (a || !k) && !(k > 0 && w.wars_ally[s * S + t]);
        }
        hosts &= w.armies_field[s] >= 0 && w.armies_home[s] >= 0 && w.armies_home[s] <= 1;
    }
    for (int64_t e = 0; e < w.E; e++) roads &= w.roads_q[e] >= 0 && w.roads_q[e] <= 1 && (w.roads_level[e] > 0) == (w.roads_q[e] > 0);
    for (auto& [k, v] : w.armies_at.items) {
        hosts &= w.wars_id.has(k);
        for (int i : {0, 1})
            for (auto& h : v[i]) hosts &= w.alive[h->s] && w.wars_side[k * S + h->s] == i + 1 && h->men > 0;
    }
    yes(c, what + ": 滅んだ国の領土がない", !dead), yes(c, what + ": 国の広さと都", !far), yes(c, what + ": 3マスからの国には君主がいる", kings);
    yes(c, what + ": 人口と国庫が負でない", people), yes(c, what + ": 戦争と同盟の表", wars), yes(c, what + ": 宗主に宗主がいない", lords);
    yes(c, what + ": 民族の割合", folk), yes(c, what + ": 終わった戦争の占領がない", held), yes(c, what + ": 街道", roads), yes(c, what + ": 軍", hosts);
}
