// 軍が通ってよい土地と、退き方
#include <map>
#include <set>

#include "toy.h"

namespace {
enum Mode { GATHER, ADVANCE, TAKE, SIEGE, WINTER, REST, RETREAT, GUARD, GONE, STUCK };      // armies.cpp と同じ並び
double km(const State& w, int64_t a, int64_t b) { return arc_km(w.pos + a * 3, w.pos + b * 3); }
}

static Test moves("moves.land", [](Check& c) {                             // 軍が新しく入るのは、自分の側、同盟国、国のない土地、占領しながら進む敵の土地だけ
    auto p = toy_world(3, 0);
    State& w = *p;
    int64_t moved = 0, foe = 0, home = 0, walls = 0, back = 0;
    std::map<int64_t, Three> was;                                           // 先月の、軍のいる所、都、そこを占領している国
    w.watch = [&](const Host& h, int64_t from, int64_t mode, const Ints& path) {
        const int8_t* side = w.wars_side + h.w * w.S;
        const Three now{h.c, w.cap[h.s], w.occ[h.c]}, old = std::exchange(was[h.id], now);
        if (from == w.cap[h.s] && w.occ[from] < 0 && old == Three{from, from, -1}) {      // 先月から都にいる軍は、負けても城壁の中に残る
            yes(c, "囲まれた都から抜け出さない", mode != RETREAT);
            walls += mode == GUARD && h.wary > 0.9;
        }
        if (h.c == from) return;
        moved++, back += mode == RETREAT;
        for (int64_t i : path) {
            const int64_t o = armies::holder(w, i), l = armies::land(w, i);
            yes(c, "ほかの国の土地に入らない", !w.is_state(l) || side[l] || w.wars_ally[h.s * w.S + l]);
            if (w.is_state(o) && side[o] == 3 - h.side) foe++, yes(c, "敵の土地は、占領してから進む", mode == ADVANCE && i == h.c);
            home += w.is_state(o) && side[o] == h.side;
            if (i == h.c) break;
        }
        if (mode == RETREAT)
            for (auto& x : (*w.armies_at.find(h.w))[2 - h.side]) yes(c, "退く軍は、敵の軍のいる所に入らない", x->c != h.c);
    };
    for (int y = 0; y <= 300; y++) nations::step(w, y);
    printf("    動いた %lld、敵の土地 %lld、自分の側 %lld、都に残った %lld、退いた %lld\n", (long long)moved, (long long)foe, (long long)home, (long long)walls, (long long)back);
    yes(c, "動いた回数", moved > 200 && foe > 50 && home > 50 && walls > 10 && back > 20);
    std::set<std::pair<int64_t, int64_t>> sea;                              // 1か月に何マスも進んだときの、途中のマスも記録に残る
    for (int64_t a = 0; a < w.K; a++)
        for (auto& [b, d] : w.sea[a]) sea.insert({a, b});
    std::map<int64_t, int64_t> last;
    for (auto& t : w.armies_track.rows) {
        const int64_t b = w.back[t.cell], a = last.count(t.id) ? last[t.id] : b;
        last[t.id] = b;
        if (a != b) yes(c, "途中のマスをとばさない", std::find(w.nb + a * 6, w.nb + a * 6 + 6, b) != w.nb + a * 6 + 6 || sea.count({a, b}));
    }
});

static Test stranded("moves.stranded", [](Check& c) {                      // 同盟国でない国の中に取り残された軍は、動けずに弱り、降伏して捕虜になる。捕虜は、帰るか、奴隷にされる
    auto p = toy_world(3, 150);
    State& w = *p;
    std::shared_ptr<Host> h;
    for (int y = 150; y < 400 && !h; y++) {
        nations::step(w, y);
        for (auto& x : w.armies_at.items)
            for (auto& v : x.second)
                for (auto& q : v)
                    if (!h || q->men > h->men) h = q;
    }
    const int8_t* side = w.wars_side + h->w * w.S;
    int64_t at = -1;
    for (int64_t i = 0; i < w.K && at < 0; i++) {                           // まわりも同じ国の、奥のマス
        const int64_t s = w.own[i];
        bool deep = w.is_state(s) && w.alive[s] && !side[s] && !w.wars_ally[h->s * w.S + s] && w.occ[i] < 0;
        for (int k = 0; k < 6 && deep; k++)
            if (int64_t j = w.nb[i * 6 + k]; j >= 0) deep = w.own[j] == s && w.occ[j] < 0;
        if (deep) at = i;
    }
    const int64_t o = w.own[at], war = h->w, s = h->s, u = w.uid[s];
    h->c = at;
    w.armies_taken.clear();
    double men = h->men;
    bool there = true;
    for (int n = 0; n < 60 && there; n++) {
        armies::month(w, w.y, 5);
        w.mon++;
        there = false;
        if (auto* v = w.armies_at.find(war))
            for (auto& q : (*v)[h->side - 1]) there |= q == h;
        if (there) yes(c, "ほかの国の中で動かず、弱る", h->mode == STUCK && h->c == at && h->men < men), men = h->men;
    }
    yes(c, "60か月のうちに降伏する", !there);
    const Captive* got = nullptr;
    for (auto& x : w.armies_taken)
        if (x.u0 == u && x.s1 == o) got = &x;
    yes(c, "捕虜になる", got && got->u1 == w.uid[o] && got->men > 0);
    if (!got) return;
    w.armies_taken = {*got};
    const double held = w.armies_taken[0].men, was = w.wars_men[s];
    for (int k = 0; k < 600; k++) w.mon++, armies::captives(w);
    yes(c, "捕虜は、帰るか、奴隷にされる", w.armies_taken.empty() && w.wars_men[s] >= was && w.wars_men[s] <= was + 0.9 * held + 1e-6);
});

static Test sail("moves.sail", [](Check& c) {                              // 海をわたる道は、あいだがずっと海の岸どうしだけ
    Store in = toy_input(1, {.f = 64});
    const Mesh& m = get_mesh(64);
    std::vector<uint8_t> land(m.n), near(m.n);
    std::vector<double> crop(m.n), dens(m.n), farm(m.n, -1.0), X(m.n * 4);
    Ints E(m.n * 4, -1), biome(m.n);
    for (int64_t i = 0; i < m.n; i++) {                                     // 大陸の真ん中に、幅およそ500kmの海峡
        land[i] = m.pos[i * 3] > 0.45 && std::fabs(m.pos[i * 3 + 1]) * R_KM > 250;
        if (land[i]) crop[i] = .6, dens[i] = 5, farm[i] = 9000, biome[i] = 5, E[i * 4] = 0, X[i * 4] = 1;
    }
    for (int64_t i = 0; i < m.n; i++)
        for (int k = 0; k < 6; k++) near[i] |= land[i] && !land[std::max(m.nb[i * 6 + k], 0)];
    in["land"] = make_array(land), in["sea_near"] = make_array(near), in["crop"] = make_array(crop), in["dens"] = make_array(dens), in["farm"] = make_array(farm), in["biome"] = make_array(biome);
    in["E"] = make_array(E, {m.n, 4}), in["X"] = make_array(X, {m.n, 4});
    auto w = nations::begin(in);
    int64_t over = 0;
    for (int64_t i = 0; i < w->N; i++) {
        const double *a = w->pos + w->SI[i] * 3, *b = w->pos + w->SJ[i] * 3;
        over += a[1] * b[1] < 0;
        if (i % 40) continue;
        bool wet = true;
        for (int s = 1; s < 50; s++) {                                      // 道のまわりの、素朴な確かめ
            const double f = s / 50.0;
            double q[3];
            for (int k = 0; k < 3; k++) q[k] = a[k] * (1 - f) + b[k] * f;
            if (w->SD[i] * std::min(f, 1 - f) < 90) continue;
            int64_t best = 0;
            for (int64_t j = 1; j < m.n; j++)
                if (dot3(&m.pos[j * 3], q) > dot3(&m.pos[best * 3], q)) best = j;
            wet &= !land[best];
        }
        yes(c, "あいだがずっと海", wet);
    }
    yes(c, "海峡をわたれる", over > 0);
});
