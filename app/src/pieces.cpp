// 地図の上の軍の駒（3D）。凸の形で、先の出たほうが前。進んだ道の赤は攻めた側、青は守った側。大きさは、兵の人数の段階で決まる
// 並べ方と形をここで作り、render.cpp が地形と同じ光で描く。名前と人数は、あとで ui_war.cpp が重ねる
#include "app.h"
#include <algorithm>

namespace atlas {

static const float MEN[4] = {3000, 10000, 30000, 100000}, BIG[5] = {0.58f, 0.78f, 1.04f, 1.38f, 1.85f};      // 段階の境目の人数と、段階ごとの大きさ
static float bigness(float men) { int r = 0; while (r < 4 && men >= MEN[r]) r++; return BIG[r]; }
static float ease(float x) { x = clampf(x, 0, 1); return x * x * (3 - 2 * x); }
static float turn(float a, float b, float x) { return a + std::remainder(b - a, 2 * PI) * x; }
static uint32_t blend(uint32_t a, uint32_t b, float x) { uint32_t o = 0; for (int n = 0; n < 24; n += 8) o |= (uint32_t)std::lround(mixf(a >> n & 255, b >> n & 255, x)) << n; return o | 0xff000000; }

struct P2 { float x = 0, y = 0; P2 operator+(P2 b) const { return {x + b.x, y + b.y}; } P2 operator*(float k) const { return {x * k, y * k}; } };
static P2 heading(float a) { return {std::sin(a), std::cos(a)}; }              // 0 = 北、時計回り

// 地面に立てた座標。x は東、y は北、z は上
struct Spot {
    V3 o, e, n, u; bool map;
    Spot(V3 d, const View& v) : map(v.map) {
        if (map) { float lon = std::atan2(d.y, d.x); while (lon - v.eye.x > PI) lon -= 2 * PI; while (lon - v.eye.x < -PI) lon += 2 * PI; o = {lon, std::asin(clampf(d.z, -1, 1)), 0}; e = {1, 0, 0}; n = {0, 1, 0}; u = {0, 0, 1}; }
        else { o = u = d; e = normalize(V3{-d.y, d.x, 0}); n = cross(d, e); }
    }
    V3 at(P2 p, float z) const { return o + e * p.x + n * p.y + u * z; }
    V3 dir(P2 p) const { return map ? fromLonLat((o.x + p.x) * 180 / PI, clampf(o.y + p.y, -1.57f, 1.57f) * 180 / PI) : normalize(o + e * p.x + n * p.y); }
    P2 flat(V3 d, V3 to) const {                                              // d から to への、地図の上の向きと距離
        const V3 r = to - d;
        if (!map) return {dot(r, e), dot(r, n)};
        const V3 E = normalize(V3{-d.y, d.x, 0}), N = cross(d, E);
        return {dot(r, E) / std::fmax(std::cos(o.y), 0.05f), dot(r, N)};
    }
};

// 駒の下の地面。足もとの一番高い所に立て、一番低い所まで側面を延ばす。動いても跳ねないように、離れた所ほど低く見積もる
static std::pair<float, float> footing(App& A, const Shot& s, V3 d, float r) {
    r = std::fmin(r, 0.02f); const float step = r / 3; const Spot p(d, View());
    float hi = -1, lo = 1;
    for (int j = -4; j <= 4; j++) for (int i = -4; i <= 4; i++) {
        const P2 q{i * step, j * step}; const float a = std::hypot(q.x, q.y), g = A.ground(p.dir(q), s);
        if (a > r * 1.34f) continue;
        hi = std::fmax(hi, g - 1.2f * std::fmax(a - r * 0.6f, 0)); lo = std::fmin(lo, g);
    }
    return {hi, lo};
}

// 道の下の地面。まわり約25kmの9か所で一番高い所
static float bedOf(App& A, const Shot& s, V3 d) {
    const Spot p(d, View()); float hi = -1;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) hi = std::fmax(hi, A.ground(p.dir({i * 0.0028f, j * 0.0028f}), s));
    return hi;
}

// 軍の進んだ道を、なめらかな曲線にしたもの（Catmull-Rom スプライン。点の間隔の平方根で刻む形なので、間隔がばらばらでも輪にならない）
struct Trail {
    std::vector<V3> p, in, out;                                               // 通る点と、そこに入る向き・出る向き（単位は、点の間を1とした速さ÷間隔の平方根）
    std::vector<int> at;                                                      // 記録の行 → 点の番号
    void smooth(const std::vector<bool>& stay) {
        const int n = (int)p.size();
        // マスの中心は六角形に並ぶので、まっすぐ進んでもジグザグになる。通りすぎただけの点を、前後の点へ35kmまで寄せる
        const std::vector<V3> was = p;
        for (int turn = 0; turn < 2; turn++) { const std::vector<V3> q = p; for (int i = 1; i + 1 < n; i++) if (!stay[i] && !back(q, i)) p[i] = normalize(q[i] * 2 + q[i - 1] + q[i + 1]); }
        for (int i = 0; i < n; i++) { const V3 o = p[i] - was[i]; const float l = length(o); if (l > 0.0055f) p[i] = normalize(was[i] + o * (0.0055f / l)); }
        in.assign(n, {0, 0, 0}); out = in;
        auto step = [&](int i) { return std::sqrt(std::fmax(length(p[i + 1] - p[i]), 1e-6f)); };
        for (int i = 0; i < n; i++) {
            const V3 a = i ? (p[i] - p[i - 1]) * (1 / step(i - 1)) : V3{0, 0, 0}, b = i + 1 < n ? (p[i + 1] - p[i]) * (1 / step(i)) : a;
            in[i] = i ? a : b; out[i] = b;
            if (i && i + 1 < n && !back(p, i)) in[i] = out[i] = a - (p[i + 1] - p[i - 1]) * (1 / (step(i - 1) + step(i))) + b;
        }
    }
    static bool back(const std::vector<V3>& q, int i) { return dot(normalize(q[i] - q[i - 1]), normalize(q[i + 1] - q[i])) < -0.6f; }      // 来た道を引き返す所。丸めずに、とがらせておく
    V3 point(int i, float x) const {
        if (x <= 0 || i + 1 >= (int)p.size()) return p[i];
        const float d = std::sqrt(std::fmax(length(p[i + 1] - p[i]), 1e-6f)), x2 = x * x, x3 = x2 * x;
        return normalize(p[i] * (2 * x3 - 3 * x2 + 1) + out[i] * (d * (x3 - 2 * x2 + x)) + p[i + 1] * (3 * x2 - 2 * x3) + in[i + 1] * (d * (x3 - x2)));
    }
    V3 way(int i, float x) const {                                            // 進む向き
        if (x <= 0 || i + 1 >= (int)p.size()) return out[i];
        const float d = std::sqrt(std::fmax(length(p[i + 1] - p[i]), 1e-6f)), x2 = x * x;
        return (p[i] - p[i + 1]) * (6 * x2 - 6 * x) + out[i] * (d * (3 * x2 - 4 * x + 1)) + in[i + 1] * (d * (3 * x2 - 2 * x));
    }
};

struct Maker {
    std::vector<Solid>& out;
    void tri(V3 a, V3 b, V3 c, V3 n, uint32_t col) { out.push_back({a, n, col}); out.push_back({b, n, col}); out.push_back({c, n, col}); }
    void quad(V3 a, V3 b, V3 c, V3 d, V3 n, uint32_t col) { tri(a, b, c, n, col); tri(a, c, d, n, col); }
};

void App::gather(const Shot& s) {
    const int T = month(s);
    if (T == liveT && liveFrom == S.hs_war) return;
    liveT = T; liveFrom = S.hs_war; liveHosts.clear();
    for (int i = 0; i < S.hosts; i++) if (S.hs_from[i] <= T && T <= S.hs_to[i]) liveHosts.push_back(i);
}

// 軍の通った敵の土地は、占領が終わる前でも、その軍の国の色にする。離れると、3か月でもとの色に戻る
void App::tread(const Shot& s) {
    R.natMarch.clear(); R.natFront.clear();
    if (!S.ready || !S.hosts || !s.look.held) return;
    gather(s);
    const float now = (s.pos + 1e-3f) * 12; const int T = month(s);
    std::map<int, int> slot;                                                  // 戦争 → 前線の番号
    for (int i : liveHosts) {
        const int w = S.hs_war[i]; if (w < 0 || (war >= 0 && w != war)) continue;
        const auto [at, fresh] = slot.emplace(w, (int)R.natFront.size());
        if (fresh) { R.natFront.push_back({}); for (int k : {0, 1}) R.natFront.back().side[k] = sidesOf(w, k + 1); }
        const Story::Span r = S.track(i); int j = r.a; while (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] <= T) j++;
        if (j < r.b) if (const int c = S.ar_cell[S.trackRow(j)]; c >= 0 && c < (int)S.spot.size()) R.natFront[at->second].hot.push_back(S.spot[c]);
    }
    for (int i : liveHosts) {
        const int w = S.hs_war[i]; if (w < 0 || (war >= 0 && w != war)) continue;
        std::vector<int> foes{S.hs_side[i] == 1 ? S.wr_d[w] : S.wr_a[w]};
        for (int o : S.hostsIn(w)) if (S.hs_side[o] != S.hs_side[i] && std::find(foes.begin(), foes.end(), S.hs_state[o]) == foes.end()) foes.push_back(S.hs_state[o]);
        const Story::Span r = S.track(i);
        int j = r.a; while (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] <= T) j++;
        if (j >= r.b || S.ar_t[S.trackRow(j)] > T || S.ar_mode[S.trackRow(j)] == 8) continue;
        for (int e = j; e >= r.a;) {
            int f = e; while (f > r.a && S.ar_cell[S.trackRow(f - 1)] == S.ar_cell[S.trackRow(e)]) f--;      // f〜e: 同じマスにいた行
            const float gone = e == j ? 0 : now - S.ar_t[S.trackRow(e + 1)];
            if (gone > 3) break;
            bool held = false, siege = false; for (int q = f; q <= e; q++) { const int o = S.ar_mode[S.trackRow(q)]; held |= o != 6; siege |= o == 3; }      // 退却で通っただけの所と、落ちていない町は塗らない
            if (held && !siege) R.natMarch.push_back({S.ar_cell[S.trackRow(e)], S.hs_state[i], std::fmin(ease((now - S.ar_t[S.trackRow(f)]) * 3), 1 - gone / 3), foes});
            e = f - 1;
        }
    }
}

int App::fought(const Piece& m, int T) const {
    int best = -1, out = 0;
    for (int b : S.battlesIn(S.hs_war[m.i])) {
        if (S.bt_t[b] > T || S.bt_t[b] <= T - 3 || S.bt_t[b] < best || S.bt_win[b] < 0) continue;
        const int u = S.hs_state[m.i], c = S.bt_cell[b], side = S.bt_a[b] == u ? 0 : S.bt_b[b] == u ? 1 : -1;
        if (side < 0 || c < 0 || c >= (int)S.spot.size() || length(S.spot[c] - m.d) > 0.09f) continue;      // 約570km より遠い軍は、別の軍
        best = S.bt_t[b]; out = S.bt_win[b] == side ? b + 1 : -b - 1;
    }
    return out;
}

void App::muster(const Shot& s, View& v, int h, float k) {
    pieces.clear(); fates.clear();
    if (s.ch != CH_NATION || !S.ready || !S.hosts || !s.look.army) return;
    if (playing && !filming && speed * last(CH_NATION) / span(CH_NATION) > 6) return;      // 1秒に6年より速いときは、駒と矢印を出さない。数コマちらつくだけになるため。前線と色は残る
    const float now = (s.pos + 1e-3f) * 12; const int T = month(s);
    gather(s);
    const float dist = v.map ? v.eye.z : s.cam.dist, ray = 2 * std::tan(v.fov / 2) / h, far_ = mixf(1, 0.55f, ease((dist - 0.6f) / 1.6f));
    auto ok = [&](int c) { return c >= 0 && c < (int)S.spot.size(); };
    auto cell = [&](int e) { return S.ar_cell[S.trackRow(e)]; };
    auto pixel = [&](V3 p) { return ray * std::sqrt(dist * length(v.eye - p)); };                       // 1画素ぶんの長さ。遠くの駒が小さくなりすぎないように、手前と平均する

    // ---- 居場所と、進む向き ----
    struct Unit { int i, a, j, mode, since, here, dest; Story::Span r; V3 p, leg, was, came; bool own; float men, z; Trail road; int seg; float x; float face = 0; V3 d; float room = 0; int camp = -1; };      // road, x: 進んだ道と、いまの区間のどこにいるか
    std::vector<Unit> units;
    auto legAt = [&](Story::Span r, int t) {                                  // t の月に進む区間。止まっていれば、最後に進んだ区間（まだなら、これから進む区間）
        auto leg = [&](int e) { return ok(cell(e)) && ok(cell(e + 1)) ? S.spot[cell(e + 1)] - S.spot[cell(e)] : V3{0, 0, 0}; };
        int j = r.a; while (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] <= t) j++;
        if (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] == t + 1 && cell(j + 1) != cell(j)) return leg(j);
        for (int e = j - 1; e >= r.a; e--) if (cell(e) != cell(e + 1)) return leg(e);
        for (int e = j; e + 1 < r.b; e++) if (cell(e) != cell(e + 1)) return leg(e);
        return V3{0, 0, 0};
    };
    for (int i : liveHosts) {
        if (war >= 0 && S.hs_war[i] != war) continue;
        Story::Span r = S.track(i);
        int j = r.a; while (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] <= T) j++;
        if (j >= r.b || S.ar_t[S.trackRow(j)] > T) continue;
        const int a = S.trackRow(j);
        if (!ok(S.ar_cell[a]) || S.ar_mode[a] == 8) continue;
        Trail road; std::vector<bool> stay; int came_ = 0;
        for (int e = r.a; e < r.b; e++) {
            const int c = ok(cell(e)) ? cell(e) : -1; const bool same = e > r.a && (c < 0 || (!road.p.empty() && length(S.spot[c] - road.p.back()) < 1e-6f));
            if (!same && c >= 0) { road.p.push_back(S.spot[c]); stay.push_back(false); came_ = S.ar_t[S.trackRow(e)]; }
            road.at.push_back(std::max((int)road.p.size() - 1, 0));
            if (!stay.empty() && (e + 1 < r.b ? S.ar_t[S.trackRow(e + 1)] : S.hs_to[i]) - came_ >= 3) stay.back() = true;      // 3か月いた所は、動かさない
        }
        road.smooth(stay);
        int here = road.at[j - r.a], next = j; while (next + 1 < r.b && S.ar_t[S.trackRow(next + 1)] == T + 1) next++;      // この月のうちに進む所。何マスも進むときは、途中のマスの行もある
        float x = 0;
        if (const int goal = road.at[next - r.a]; goal > here) {
            float all = 0; for (int e = here; e < goal; e++) all += length(road.p[e + 1] - road.p[e]);
            float gone = all * clampf(now - T, 0, 1);
            for (;; here++) { const float l = length(road.p[here + 1] - road.p[here]); if (gone <= l || here + 1 == goal) { x = clampf(gone / std::fmax(l, 1e-9f), 0, 1); break; } gone -= l; }
        }
        const V3 p = road.point(here, x);
        int since = j; while (since > r.a && cell(since - 1) == cell(since)) since--;
        const V3 leg = legAt(r, T), came = since > r.a && ok(cell(since - 1)) ? S.spot[cell(since)] - S.spot[cell(since - 1)] : leg;
        const float men = S.ar_men[a] * 10.0f, before = j > r.a ? S.ar_men[S.trackRow(j - 1)] * 10.0f : men;      // 段階が変わるときは、月の初めに大きさを移す
        const bool own = war >= 0 || (sel && S.hs_state[i] == sel);
        units.push_back({i, a, j, S.ar_mode[a], S.ar_t[S.trackRow(since)], cell(j), cell(next), r, p, leg, legAt(r, T - 1), came, own, men, mixf(bigness(before), bigness(men), ease((now - S.ar_t[a]) * 3)) * (own ? 1.08f : 1) * far_ * 11.5f * k, road, here, x});
    }

    units.erase(std::remove_if(units.begin(), units.end(), [&](const Unit& m) { return !v.map && dot(m.p, v.eye - m.p) <= 0; }), units.end());      // 惑星の裏側
    for (size_t a = 0; a < units.size(); a++) for (size_t b = a + 1; b < units.size();) {      // 同じ国の軍が同じ所にいるときは、1つの駒にまとめる
        Unit &p = units[a], &q = units[b];
        if (S.hs_war[p.i] != S.hs_war[q.i] || S.hs_state[p.i] != S.hs_state[q.i] || p.here != q.here || p.dest != q.dest || (p.mode == 6) != (q.mode == 6)) { b++; continue; }
        const float men = p.men + q.men, z = std::fmax(p.z, q.z) * bigness(men) / bigness(std::fmax(p.men, q.men));
        if (q.men > p.men) std::swap(p, q);
        p.men = men; p.z = z; units.erase(units.begin() + b);
    }
    // ---- 包囲と籠城 ---- 城にこもる軍は駒を出さず、囲む軍は、町のまわりに並ぶ何個もの駒にする。会戦のあった月だけは、両軍を1つずつ出す
    struct Camp { int cell, war, lead = -1, since, fight = -1; std::vector<int> out, in; float z = 0, men = 0, shut = 0, open = 1, size = 0; uint32_t lord = 0; };
    std::vector<Camp> camps;
    const auto &owners = R.owners(), &heldBy = R.heldBy();
    auto lordOf = [&](int c) { return c < (int)heldBy.size() && heldBy[c] ? heldBy[c] : c < (int)owners.size() ? owners[c] : 0; };
    for (size_t u = 0; u < units.size(); u++) {
        Unit& m = units[u]; m.room = m.z;
        if (m.dest != m.here || m.mode == 6 || m.camp >= 0) continue;
        const int w = S.hs_war[m.i], lord = lordOf(m.here), side = S.sideIn(w, lord);
        if (!side || side == S.hs_side[m.i]) continue;                        // 攻める側から調べる
        Camp c{m.here, w}; c.since = m.since; bool siege = false;
        for (size_t o = 0; o < units.size(); o++) if (units[o].here == m.here && units[o].dest == m.here && units[o].mode != 6 && S.hs_war[units[o].i] == w) {
            const bool att = S.hs_side[units[o].i] != side; (att ? c.out : c.in).push_back((int)o); if (att) siege |= units[o].mode == 3, c.since = std::min(c.since, units[o].since);
        }
        if (!siege && (c.in.empty() || S.capitalAt(lord, T / 12) != m.here)) continue;
        for (int b : S.battlesIn(w)) if (S.bt_cell[b] == m.here && S.bt_t[b] <= T && S.bt_t[b] >= c.since) c.fight = std::max(c.fight, (int)S.bt_t[b]);
        if (c.fight == T) continue;
        c.lead = c.out[0]; c.lord = tint(lord); c.open = ease(std::fmin(now - c.since, now - c.fight - 1) * 2 + 0.3f);
        for (int o : c.out) { Unit& q = units[o]; q.camp = (int)camps.size(); q.room = 0; c.men += q.men; if (q.men > units[c.lead].men) c.lead = o; }
        for (int o : c.in) { units[o].camp = (int)camps.size(); units[o].room = 0; c.shut += units[o].men; }
        c.z = bigness(c.men) / bigness(units[c.lead].men) * units[c.lead].z * 0.52f; c.size = c.z * 3.6f; units[c.lead].room = c.size;
        camps.push_back(c);
    }
    for (int i : liveHosts) {                                                 // 直前の3か月に終わった包囲
        if (war >= 0 && S.hs_war[i] != war) continue;
        const Story::Span r = S.track(i); int j = r.a; while (j + 1 < r.b && S.ar_t[S.trackRow(j + 1)] <= T) j++;
        for (int e = j; e > r.a && S.ar_t[S.trackRow(e)] > T - 3; e--) {
            const int c = cell(e - 1); if (S.ar_mode[S.trackRow(e - 1)] != 3 || !ok(c) || (cell(e) == c && S.ar_mode[S.trackRow(e)] == 3)) continue;
            const bool fell = S.sideIn(S.hs_war[i], lordOf(c)) == S.hs_side[i], camp = std::any_of(camps.begin(), camps.end(), [&](const Camp& q) { return q.cell == c; });
            const bool peace = fell && S.ar_mode[S.trackRow(e)] == 6;          // 負けて退いたのに攻めた側の土地になったのは、講和のため
            if (camp || peace || (!fell && cell(j) == c) || (!v.map && dot(S.spot[c], v.eye - S.spot[c]) <= 0) || std::any_of(fates.begin(), fates.end(), [&](const Fate& q) { return length(q.d - S.spot[c]) < 1e-6f; })) break;
            fates.push_back({S.spot[c], ground(S.spot[c], s) + 0.002f, fell}); break;
        }
    }
    static const std::string YIELD = "降伏";                                  // 直前の3か月に降伏した軍
    for (int e = (int)(std::lower_bound(S.ev_y, S.ev_y + S.events, T / 12 - 1) - S.ev_y); e < S.events && S.ev_y[e] * 12 <= T; e++) {
        const int t = S.ev_y[e] * 12 + (S.months ? S.ev_mon[e] : 0), c = S.ev_cell[e];
        if (t > T || t <= T - 3 || !ok(c) || S.kinds[S.ev_kind[e]] != YIELD || (!v.map && dot(S.spot[c], v.eye - S.spot[c]) <= 0)) continue;
        if (war >= 0) { const auto A = sidesOf(war, 1), B = sidesOf(war, 2); auto in = [&](const std::vector<int>& q) { return std::find(q.begin(), q.end(), S.ev_a[e]) != q.end(); }; if (!in(A) && !in(B)) continue; }
        fates.push_back({S.spot[c], ground(S.spot[c], s) + 0.002f, 2});
    }
    for (Unit& m : units) {
        if (m.camp >= 0) { m.d = m.p; continue; }
        const Spot g(m.p, v);
        const float px = pixel(g.o), Y = m.z * px * 0.86f;
        // ---- 向き ---- 進む方へ。約380km以内に敵がいれば、そちらへ
        float face = 0; P2 push;
        auto angle = [&](V3 d, float& o) { const P2 q = g.flat(m.p, m.p + d); if (std::hypot(q.x, q.y) < 1e-6f) return false; o = std::atan2(q.x, q.y); return true; };
        const int now_ = m.seg;
        float old = 0; if (angle(m.road.way(now_, m.x), face) && angle(m.road.in[now_], old)) face = turn(old, face, m.x > 0 ? ease(m.x * 3) : 0);      // 曲線の向き。引き返す所だけは、少しずつ向きを変える
        const Unit *foe = nullptr, *next = nullptr; float gap = 1, gap2 = 1;      // 一番近い敵と、2番目に近い敵
        for (const Unit& o : units) if (S.hs_war[o.i] == S.hs_war[m.i] && S.hs_side[o.i] != S.hs_side[m.i]) { const float a = length(o.p - m.p); if (a < gap) { gap2 = gap; next = foe; gap = a; foe = &o; } else if (a < gap2) { gap2 = a; next = &o; } }
        P2 side{dot(v.right, g.e), dot(v.right, g.n)}; side = side * (1 / std::fmax(std::hypot(side.x, side.y), 1e-3f));
        if (foe) {                                                            // 近い敵とは、間をあけて向き合う。同じマスなら、後から来たほうの道筋で
            const float room = Y + 0.86f * std::fmax(foe->room, foe->z) * px + 26 * k * px, near_ = ease((0.06f - gap) / 0.03f), close = ease((room * 1.2f - gap) / (room * 0.6f));
            // 同じマスで会うときの軸: 後から来たほうの道筋。離れていくにつれて、実際の向きへ移す
            const auto into = [&](const Unit& a, const Unit& b) { return a.dest != a.here && a.dest == b.dest; };
            const int tm = into(m, *foe) ? T + 1 : m.since, tf = into(*foe, m) ? T + 1 : foe->since; const bool mine = tm > tf || (tm == tf && m.i < foe->i);
            float aim = 0, axis = 0; bool ok2 = angle(foe->p - m.p, aim);
            if ((m.dest == foe->dest || m.here == foe->here) && angle(mine ? (into(m, *foe) ? m.leg : m.came) : (into(*foe, m) ? foe->leg : foe->came) * -1, axis)) { aim = ok2 ? turn(axis, aim, ease(gap / 0.014f)) : axis; ok2 = true; }
            if (float other; ok2 && next && angle(next->p - m.p, other)) aim = turn(aim, other, 0.5f * ease(1 - (gap2 - gap) / 0.014f) * ease(gap / 0.008f));      // 近い敵が入れ替わるときに、向きが跳ばないように
            if (ok2) {
                if (m.mode != 6) face = turn(face, aim, near_);
                push = heading(aim) * (-0.5f * std::fmax(room - gap, 0));
                P2 w{std::cos(aim), -std::sin(aim)}; if (w.x * side.x + w.y * side.y < 0) w = w * -1;
                side = side * (1 - close) + w * close; side = side * (1 / std::fmax(std::hypot(side.x, side.y), 1e-3f));
            }
        }
        for (const Unit& o : units) if (o.i != m.i && S.hs_war[o.i] == S.hs_war[m.i] && S.hs_side[o.i] == S.hs_side[m.i] && o.room > 0) {      // 味方と重なるなら、間をあける。同じ所なら横に並び、少し離れていれば、その向きに離れる
            const float w = (m.room + o.room) * 1.18f * px, a = length(o.p - m.p);
            if (a >= w) continue;
            const float sg = o.i < m.i ? 1.0f : -1.0f; float go = std::atan2(side.x * sg, side.y * sg), real;
            if (angle(m.p - o.p, real)) go = turn(go, real, ease(a / (0.6f * w)));
            push = push + heading(go) * (0.5f * (w - a));
        }
        m.face = face; m.d = g.dir(push);
    }
    for (int turnNo = 0; turnNo < 16; turnNo++) for (size_t i = 0; i < units.size(); i++) for (size_t j = i + 1; j < units.size(); j++) {      // まだ重なる駒を、少しずつ離す
        V3 &a = units[i].d, &b = units[j].d; const V3 r = b - a; const float l = length(r), w = (units[i].room + units[j].room) * 1.14f * pixel(Spot(a, v).o); const bool fa = units[i].camp >= 0, fb = units[j].camp >= 0;
        if ((fa && fb) || units[i].room <= 0 || units[j].room <= 0) continue;
        if (l < w && l > 1e-6f) { const V3 o = r * ((fa || fb ? 0.5f : 0.25f) * (w - l) / l); if (!fa) a = normalize(a - o); if (!fb) b = normalize(b + o); }
    }
    Maker solid{v.solid}, veil{v.veil};
    // ---- 駒を1つ立てる ---- 戻り値: 札を付ける高さと、画面での半径
    auto stand = [&](V3 d, float face, float size, int mode, uint32_t body, bool dull) {
        const Spot q(d, v); const float px = pixel(q.o), X = size * px, Y = X * 0.86f, H = X * 0.80f;
        const auto [hi, lo] = footing(*this, s, d, X);
        const float z0 = hi + px * 1.5f;
        // ---- 形 ---- (x, y) は、右と前
        const P2 f = heading(face), r{f.y, -f.x};
        auto world = [&](P2 p, float z) { return q.at(r * p.x + f * p.y, z); };
        auto normal = [&](P2 o, float z) { return normalize((q.e * (r.x * o.x + f.x * o.y)) + (q.n * (r.y * o.x + f.y * o.y)) + q.u * z); };
        auto shape = [&](float e, P2* o) { const float x0 = X + e, x1 = X * 0.43f + e, top = Y + e, mid = Y * 0.10f + e, low = -Y - e; const P2 t[8] = {{-x0, low}, {-x0, mid}, {-x1, mid}, {-x1, top}, {x1, top}, {x1, mid}, {x0, mid}, {x0, low}}; std::copy(t, t + 8, o); };
        auto wall = [&](const P2* a, float za, const P2* b, float zb, float inset, uint32_t c) { for (int n = 0; n < 8; n++) { const int j = (n + 1) % 8; const P2 t = a[j] + a[n] * -1; const float l = std::fmax(std::hypot(t.x, t.y), 1e-9f); solid.quad(world(a[n], za), world(a[j], za), world(b[j], zb), world(b[n], zb), normal(P2{-t.y / l, t.x / l} * (zb - za), inset), c); } };
        auto lid = [&](const P2* a, float z, uint32_t c) { const V3 n = q.u; solid.quad(world(a[0], z), world(a[1], z), world(a[6], z), world(a[7], z), n, c); solid.quad(world(a[2], z), world(a[3], z), world(a[4], z), world(a[5], z), n, c); };
        const float cut = X * 0.11f, top = z0 + H * 0.9f;
        P2 c[8], e[8]; shape(0, c); shape(-cut, e);
        wall(c, std::fmin(lo, hi) - X * 0.1f, c, top - cut, 0, body); wall(c, top - cut, e, top, cut, blend(body, 0xffffffff, dull ? 0.35f : 0.6f)); lid(e, top, body);
        if (mode == 6) {                                                    // 退却: 斜めの線
            const P2 u{-X * 0.72f, -Y * 0.80f}, w{X * 0.72f, 0}; const P2 t = w + u * -1; const float l = std::hypot(t.x, t.y) / (X * 0.085f); const P2 n{-t.y / l, t.x / l};
            solid.quad(world(u + n, top + X * 0.02f), world(w + n, top + X * 0.02f), world(w + n * -1, top + X * 0.02f), world(u + n * -1, top + X * 0.02f), q.u, 0xff1c1410);
        }
        // ---- 影 ---- 足もとの形と、光の反対へずらした上の面を、まとめて囲む
        const float lu = dot(v.sun, q.u);
        if (lu > 0.05f) {
            const P2 away = P2{dot(v.sun, q.e) * r.x + dot(v.sun, q.n) * r.y, dot(v.sun, q.e) * f.x + dot(v.sun, q.n) * f.y} * (-(H + X * 0.12f) / std::fmax(lu, 0.45f));
            std::vector<P2> pt(c, c + 8), hull; for (P2 p : c) pt.push_back(p + away);
            std::sort(pt.begin(), pt.end(), [](P2 x, P2 y) { return x.x < y.x || (x.x == y.x && x.y < y.y); });
            auto add = [&](P2 p, size_t keep) { while (hull.size() >= keep + 2) { const P2 o = hull[hull.size() - 2], m2 = hull.back(); if ((m2.x - o.x) * (p.y - o.y) - (m2.y - o.y) * (p.x - o.x) > 0) break; hull.pop_back(); } hull.push_back(p); };
            for (P2 p : pt) add(p, 0);
            const size_t half = hull.size() - 1; for (int n = (int)pt.size() - 2; n >= 0; n--) add(pt[n], half);
            hull.pop_back();
            P2 mid; for (P2 p : hull) mid = mid + p * (1.0f / hull.size());
            const uint32_t dark = (uint32_t)(150 * clampf(lu * 3, 0, 1)) << 24 | 0x0c0604, none = dark & 0xffffff; const float zs = hi + px;
            for (size_t n = 0; n < hull.size(); n++) {
                const P2 o = hull[n], t = hull[(n + 1) % hull.size()]; auto grow = [&](P2 p, float x) { const P2 g2 = p + mid * -1; return p + g2 * (x * X / std::fmax(std::hypot(g2.x, g2.y), 1e-9f)); };
                const V3 i0 = world(grow(o, -0.08f), zs), i1 = world(grow(t, -0.08f), zs), o0 = world(grow(o, 0.22f), zs), o1 = world(grow(t, 0.22f), zs);
                veil.tri(world(mid, zs), i0, i1, {0, 0, 0}, dark);
                for (auto [p, col] : {std::pair{i0, dark}, {o0, none}, {o1, none}, {i0, dark}, {o1, none}, {i1, dark}}) v.veil.push_back({p, {0, 0, 0}, col});
            }
        }
        return std::pair{z0 + H * 0.5f, std::hypot(X, Y) * 1.12f / (ray * std::fmax(length(v.eye - q.at({}, z0)), 1e-4f))};
    };
    for (const Unit& m : units) {
        const V3 d = m.d;
        const uint32_t flag = S.hs_side[m.i] == 1 ? 0xff3a46e0 : 0xffe08a30, grey = 0xff74706c; const bool dull = m.mode == 4 || m.mode == 5 || m.mode == 9;      // 冬営と休養と孤立は、くすんだ色
        const uint32_t body = dull ? blend(tint(S.hs_state[m.i]), grey, 0.55f) : blend(tint(S.hs_state[m.i]), 0xffffffff, 0.06f);

        // ---- 進む予定の矢印 ---- つぎに長くとどまる所（包囲、会戦、守り）までの道に、先の広がる帯を引く。まだ動きださない軍の矢印は、3か月前から薄く出す
        if (m.camp < 0 && (m.own || dist < 1.6f)) {
            auto when = [&](int e) { return S.ar_t[S.trackRow(e)]; }; auto kind = [&](int e) { return S.ar_mode[S.trackRow(e)]; };
            const bool flee = m.mode == 6; const int here = m.seg; int end = m.j, at_ = m.j, was_ = m.j, starts = -1; float span_ = 0;
            for (int e = m.j + 1; e < m.r.b; e++) {
                if (kind(e) == 8 || (kind(e) == 6) != flee) break;
                if (cell(e) == cell(at_)) { if (end != m.j && when(e) - when(at_) >= 4) break; continue; }
                if (end != m.j) { if (when(e) - when(at_) >= 4) break; const V3 a = S.spot[cell(at_)] - S.spot[cell(was_)], b = S.spot[cell(e)] - S.spot[cell(at_)]; if (dot(normalize(a), normalize(b)) < -0.6f) break; }
                else starts = when(e);
                span_ += length(S.spot[cell(e)] - S.spot[cell(at_)]); if (end != m.j && span_ > 0.16f) break;      // 約1000km先まで
                was_ = at_; end = at_ = e; if (kind(e) == 3) break;
            }
            const float al = starts < 0 ? 0 : clampf(1 - (starts - 1 - now) / 3, 0, 1) * (flee ? 0.55f : 1); const int to = m.road.at[end - m.r.a];
            if (al > 0.02f && to > here) {
                std::vector<V3> c; for (int e = here; e < to; e++) { const float x0 = e == here ? m.x : 0; const int n = std::max(2, (int)std::ceil(length(m.road.p[e + 1] - m.road.p[e]) * (1 - x0) / 0.004f)); for (int x = 0; x < n; x++) c.push_back(m.road.point(e, x0 + (1 - x0) * x / n)); }
                c.push_back(m.road.p[to]);
                std::vector<float> run(c.size(), 0); for (size_t e = 1; e < c.size(); e++) run[e] = run[e - 1] + length(c[e] - c[e - 1]);
                const float px = pixel(Spot(m.p, v).o), all = run.back(), skip = std::fmin(m.z * px * 0.7f, all * 0.4f);      // 駒の下は引かない
                const float half = std::fmin(m.z * px * (flee ? 0.24f : 0.44f), (all - skip) * 0.22f), head = half * 3.4f;
                auto spotAt = [&](float q) { size_t e = 1; while (e + 1 < c.size() && run[e] < q) e++; const float l = std::fmax(run[e] - run[e - 1], 1e-9f); return normalize(c[e - 1] + (c[e] - c[e - 1]) * clampf((q - run[e - 1]) / l, 0, 1)); };
                struct Rib { V3 o, w; float up; }; std::vector<Rib> rib; std::vector<float> wide;
                const int n = std::max(6, (int)std::ceil((all - skip - head) / 0.004f));
                auto add = [&](float q, float wd) { const Spot sp(spotAt(q), v); const V3 a = Spot(spotAt(std::fmax(q - half, 0)), v).o, b = Spot(spotAt(std::fmin(q + half, all)), v).o; rib.push_back({sp.o, normalize(cross(normalize(b - a), sp.u)), bedOf(*this, s, spotAt(q))}); wide.push_back(wd); };
                for (int e = 0; e <= n; e++) add(mixf(skip, all - head, (float)e / n), half * mixf(0.45f, 1, (float)e / n));
                add(all - head, half * 2.7f); for (int e = 1; e <= 4; e++) add(all - head * (1 - e / 4.0f), half * 2.7f * (1 - e / 4.0f));
                const uint32_t ink2 = flee ? 0x9a9690 : S.hs_side[m.i] == 1 ? 0x2430ff : 0xff8c1c;
                if (all > half * 2) for (int lay = 0; lay < 2; lay++) for (size_t e = 0; e + 1 < rib.size(); e++) {
                    if (e == (size_t)n) continue;                             // 帯と先の三角の継ぎ目
                    const V3 a = rib[e].o, b = rib[e + 1].o; if ((v.map && std::fabs(a.x - b.x) > PI) || (!v.map && (dot(a, v.eye - a) < 0 || dot(b, v.eye - b) < 0))) continue;
                    auto lift = [&](size_t i, float sg) { const V3 o = rib[i].o; const float q1 = ray * length(v.eye - o), edge = lay ? 0 : 2.2f * k * q1; const V3 p = o + (v.map ? V3{0, 0, 1} : o) * (rib[i].up + q1 * 2) + rib[i].w * (sg * (wide[i] + edge)); return p + normalize(v.eye - p) * (q1 * (5.0f + lay)); };
                    veil.quad(lift(e, -1), lift(e, 1), lift(e + 1, 1), lift(e + 1, -1), {0, 0, 0}, (lay ? ink2 : 0x120a08) | (uint32_t)((lay ? 235 : 190) * al) << 24);
                }
            }
        }

        // ---- 進んだ道 ----
        if (war >= 0) {
            int from = m.r.a; while (from < m.j && S.ar_t[S.trackRow(from)] < T - 12) from++;
            const int here = m.seg;
            std::vector<V3> fine; std::vector<float> ink;                      // ink: 道の濃さ。1年かけて消える
            std::vector<int> when(m.road.p.size(), T); for (int e = m.r.b - 1; e >= m.r.a; e--) when[m.road.at[e - m.r.a]] = S.ar_t[S.trackRow(e)];
            auto inkAt = [&](float t) { return 0.55f * (1 - clampf((now - t - 2) / 10, 0, 1)); };
            for (int e = m.road.at[from - m.r.a]; e < here + (m.x > 0); e++) { const float end = e < here ? 1 : m.x; const int n = std::max(1, (int)std::ceil(length(m.road.p[e + 1] - m.road.p[e]) * end / 0.005f)); for (int x = 0; x < n; x++) { fine.push_back(m.road.point(e, end * x / n)); ink.push_back(inkAt(mixf(when[e], when[e + 1], end * x / n))); } }
            fine.push_back(m.p); ink.push_back(ink.empty() ? 1 : inkAt(now));
            const V3 off = d - m.p; const float soft = std::fmax(length(off) * 3, 0.01f); float gone = 0;      // 重ならないようにずらした駒へ、道の終わりのほうを少しずつ寄せる
            for (size_t e = fine.size(); e-- > 0;) { const V3 was = fine[e]; fine[e] = normalize(was + off * ease(1 - gone / soft)); if (e) gone += length(was - fine[e - 1]); }
            std::vector<Spot> sp; std::vector<float> up; for (V3 p : fine) { sp.emplace_back(p, v); up.push_back(bedOf(*this, s, p)); }
            for (int lay = 0; lay < 2; lay++) for (size_t e = 0; e + 1 < fine.size(); e++) {
                const V3 a = sp[e].o, b = sp[e + 1].o;
                if (length(b - a) < 1e-7f || (v.map && std::fabs(a.x - b.x) > PI) || (!v.map && (dot(a, v.eye - a) < 0 || dot(b, v.eye - b) < 0))) continue;
                const V3 w = normalize(cross(normalize(b - a), sp[e].u)), t = normalize(b - a); const float r = (lay ? 1.3f : 2.6f) * k, ext_ = ink[e] > 0.95f ? 1.0f : 0.0f;      // 薄い道は、継ぎ目を重ねない。重なりが点に見えるため
                auto lift = [&](size_t i, float sg, float ext) { const V3 o = sp[i].o; const float q1 = ray * length(v.eye - o); const V3 p = o + sp[i].u * (up[i] + q1 * 2) + w * (sg * r * q1) + t * (ext * r * q1 * 0.6f); return p + normalize(v.eye - p) * (q1 * (3.0f + lay)); };
                veil.quad(lift(e, -1, -ext_), lift(e, 1, -ext_), lift(e + 1, 1, ext_), lift(e + 1, -1, ext_), {0, 0, 0}, (lay ? flag & 0xffffff : 0x140c08) | (uint32_t)((lay ? 240 : 140) * ink[e]) << 24);
            }
        }

        if (m.camp < 0) { const auto [up, r] = stand(d, m.face, m.z, m.mode, body, dull); pieces.push_back({m.i, m.a, m.mode, m.own, d, up, r, m.men}); continue; }
        // ---- 包囲 ---- 4個を、町を向けて並べる。真ん中に城壁を置く
        const Camp& c = camps[m.camp];
        if (&m != &units[c.lead]) continue;
        const Spot q(d, v); const float px = pixel(q.o); const int n = 4;
        const float ring = c.z * px * std::fmax(2.5f, 0.38f * n + 0.3f) * mixf(0.45f, 1, c.open); float up = 0, sum = 0; size_t who = 0;
        for (int e = 0; e < n; e++) {
            while (who + 1 < c.out.size() && (e + 0.5f) / n * c.men > sum + units[c.out[who]].men) sum += units[c.out[who++]].men;      // 兵の数に合わせて、国ごとに受け持つ
            const float a = (e + 0.5f) * 2 * PI / n; const Unit& h2 = units[c.out[who]];
            up = std::fmax(up, stand(q.dir(heading(a) * ring), a + PI, c.z, 3, h2.mode == 4 ? blend(tint(S.hs_state[h2.i]), grey, 0.55f) : blend(tint(S.hs_state[h2.i]), 0xffffffff, 0.06f), h2.mode == 4).first);
        }
        const float w = c.z * px * 1.05f; const auto [hi, lo] = footing(*this, s, d, w * 1.2f);
        auto box = [&](float x, float y, float h2, float top, uint32_t col) {
            const P2 b4[4] = {{x - h2, y - h2}, {x - h2, y + h2}, {x + h2, y + h2}, {x + h2, y - h2}}; const float zb = lo - w * 0.1f, zt = hi + px + top;
            for (int e = 0; e < 4; e++) { const P2 a = b4[e], b = b4[(e + 1) % 4], t = b + a * -1; const float l = std::hypot(t.x, t.y); solid.quad(q.at(a, zb), q.at(b, zb), q.at(b, zt), q.at(a, zt), normalize(q.e * (-t.y / l) + q.n * (t.x / l)), col); }
            solid.quad(q.at(b4[0], zt), q.at(b4[1], zt), q.at(b4[2], zt), q.at(b4[3], zt), q.u, col);
        };
        const uint32_t stone = blend(c.lord, 0xffc4ccd2, 0.62f), roof = blend(c.lord, 0xffffffff, 0.06f);
        box(0, 0, w, w * 0.45f, stone); for (float x : {-1.0f, 1.0f}) for (float y : {-1.0f, 1.0f}) box(x * w, y * w, w * 0.30f, w * 0.85f, stone);
        box(0, 0, w * 0.48f, w * 1.5f, roof);
        const float rs = (ring + c.z * px * 1.1f) / (ray * std::fmax(length(v.eye - q.at({}, hi)), 1e-4f)); const int months = T - c.since + 1;
        bool own = false; for (int o : c.out) own |= units[o].own; for (int o : c.in) own |= units[o].own;
        pieces.push_back({m.i, m.a, 3, own, d, up, rs, c.men, months});
        if (!c.in.empty()) { const Unit& h3 = units[c.in[0]]; pieces.push_back({h3.i, h3.a, h3.mode, own, d, up, rs, c.shut, months, true}); }
    }
}
}  // namespace atlas
