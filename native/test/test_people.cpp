// 人の計算。見本は tools/golden_e.py。計算ずみの世界（PLANET_WORLD のフォルダー）と、見本の npz（PLANET_PEOPLE）があるときだけ、全体を比べる
#include <chrono>
#include <cstdlib>
#include <numeric>
#include <set>

#include "geology.h"
#include "gold.h"
#include "npz.h"
#include "people.h"
#include "roadmap.h"
#include "territory.h"
#include "toy.h"

struct Peek {
    static void run(People& p, int k) {
        void (People::*f[])() = {&People::disperse, &People::farming, &People::languages, &People::states, &People::borders, &People::sites};
        (p.*f[k])();
    }
    static void inputs(People& p) { p.inputs(); }
    static const Ints& farm_src(People& p) { return p.farm_src_; }
    static const Store& given(People& p) { return p.given_; }
};

static Test people("people", [](Check& c) {
    const char *dir = getenv("PLANET_WORLD"), *gold = getenv("PLANET_PEOPLE");
    if (!dir || !gold) return (void)printf("    PLANET_WORLD と PLANET_PEOPLE がないので、飛ばす\n");
    
    const auto d = std::filesystem::path(_wgetenv(L"PLANET_WORLD"));

    Store g = load_npz(_wgetenv(L"PLANET_PEOPLE"));
    auto t = std::chrono::steady_clock::now();
    auto lap = [&](const char* what) {
        auto n = std::chrono::steady_clock::now();
        printf("    %-10s %.1f 秒\n", what, std::chrono::duration<double>(n - t).count()), fflush(stdout), t = n;
    };
    // 同じ答えになるはずの項目。違うものの割合が part を超えたら失敗。step: 許す差（整数に丸めた値）
    auto same = [&](const std::string& k, const auto& got, double tol, double part = 0, double step = 0) {
        const Array& w = g.at(k);
        if ((int64_t)got.size() != w.size()) return c.number(k + " の個数", (double)got.size(), (double)w.size(), 0);
        int64_t bad = 0;
        double worst = 0;
        for (size_t i = 0; i < got.size(); i++) {
            const double a = (double)got[i], b = w.at(i), e = a == b ? 0 : std::abs(a - b) / std::max(1.0, std::abs(b));
            bad += !(e <= tol || std::abs(a - b) <= step), worst = std::max(worst, e);
        }
        c.seen += got.size();
        if (bad > part * got.size()) c.bad++, printf("    %s: %lld/%zu 個が違い、最大 %.1e\n", k.c_str(), (long long)bad, got.size(), worst);
        else if (bad) printf("    %s: 許した違い %lld/%zu 個、最大 %.1e\n", k.c_str(), (long long)bad, got.size(), worst);
    };
    Store world = load_npz(d / "world.npz");
    lap("読みこみ");
    Fine w(world);
    lap("向き");
    same("crop", w.crop, 1e-6), same("dens0", w.dens, 1e-6);
    People P(w, (uint32_t)g.at("seed").at(0), load_npz(d / "tect.npz"), load_npz(d / "climate.npz"), [](const std::string& s) { printf("    %s\n", s.c_str()); }, {});
    lap("土地");
    for (auto [n, L] : {std::pair{"L_", &P.L}, std::pair{"S_", &P.S}}) {
        auto k = [&](const char* s) { return std::string(n) + s; };
        same(k("par"), L->par, 0), same(k("landf"), L->landf, 1e-9), same(k("elev"), L->elev, 1e-9), same(k("relief"), L->relief, 1e-6), same(k("wet"), L->wet, 1e-9), same(k("lake"), L->lake, 1e-9), same(k("ice"), L->ice, 1e-9);
        same(k("crop"), L->crop, 1e-6), same(k("dens"), L->dens, 1e-6), same(k("bridge"), L->bridge, 1e-9), same(k("q"), L->q, 0), same(k("biome"), L->biome, 0), same(k("land"), L->land, 0), same(k("sea_near"), L->sea_near, 0), same(k("area"), L->area, 1e-7), same(k("walk"), L->walk, 1e-6);
        Reals b;
        for (auto& x : L->bio) b.insert(b.end(), x.begin(), x.end());
        same(k("bio"), b, 1e-6);
    }
    const Store& in = Peek::given(P);
    same("rate", as_list<double>(in.at("risk")), 1e-6, 1e-3);          // 4番目に近い陸が2つあると、どちらを選ぶかが違う
    for (auto [a, b] : {std::pair{"res", "res"}, std::pair{"kind", "shake"}, std::pair{"T", "T"}, std::pair{"P", "P"}}) same(a, as_list<double>(in.at(b)), 1e-6);
    Peek::run(P, 0), lap("拡散");
    same("arrive", P.arrive, 1e-9), same("origin", Ints{P.origin}, 0);
    Peek::run(P, 1), lap("農耕");
    same("farm", P.farm, 1e-5), same("farm_src", Peek::farm_src(P), 0);
    Peek::run(P, 2), lap("言語");
    same("lang", P.lang, 0), same("node_parent", P.node_parent, 0), same("node_age", P.node_age, 1e-9);
    if (!g.count("cell")) return;
    // 国の歴史は、入力のごくわずかな差で別のものになる。入力だけを比べ、国境からは、見本の最後の状態から求める
    Peek::inputs(P), lap("国の入力");
    same("in_farm", as_list<double>(in.at("farm")), 1e-5), same("in_E", as_list<double>(in.at("E")), 0), same("in_X", as_list<double>(in.at("X")), 0);
    Store last;
    for (auto& [k, v] : g) if (k.starts_with("w:")) last[k.substr(2)] = std::move(v);
    P.st = std::make_unique<State>(last);
    const State& s = *P.st;
    lap("状態の読みこみ");
    Peek::run(P, 4), lap("国境");
    same("cell", P.cell, 0, 1e-3), same("host", P.host, 0, 1e-3), same("seats", P.seats, 0), same("keep", P.keep, 0), same("country", P.country, 0, 1e-3), same("lang_fine", P.lang_fine, 0, 1e-3), same("dens", w.dens, 1e-3, 1e-3);
    Peek::run(P, 5), lap("町の場所");
    same("site", P.site, 0, 2e-3);
    const Territory r = territory(s, P.S.m, P.keep, P.host, as_list<int64_t>(g.at("uids")));
    lap("領土");
    same("t_order", r.order, 0), same("t_at", r.at, 0), same("t_cell", r.cell, 0), same("t_own", r.own, 0), same("t_mon", r.mon, 0), same("t_rgb", r.rgb, 0), same("t_states", r.states, 0), same("t_cities", r.cities, 0), same("t_top", r.top, 0);
    const Store road = roadmap(P);
    lap("街道");
    for (auto& [k, v] : road) same("t_" + k, as_list<double>(v), 0, k == "rl_pos" ? 1e-3 : 0, k == "rl_pos");      // 同じ楽さの道が2つあると、選び方が違う
});

// ---- 作りものの土地で、性質を確かめる（見本は要らない） ----
namespace {
template <class F> Store flat(int f, F land) {                              // 平らな草原。land(x) が陸か
    const Mesh& m = get_mesh(f);
    std::vector<float> zero(m.n), z(m.n), bio(m.n * 10);
    std::vector<uint8_t> no(m.n), sea(m.n), biome(m.n);
    std::vector<int32_t> rec(m.n);
    const float mean[10] = {18, 0, 0, 0, 4000, 0, 0.55f, 500, 0, 0};
    for (int64_t i = 0; i < m.n; i++) {
        const bool on = land(&m.pos[i * 3]);
        sea[i] = !on, biome[i] = on ? 3 : 0, z[i] = on ? 100 : -3000, rec[i] = (int32_t)i;
        for (int k = 0; k < 10; k++) bio[k * m.n + i] = mean[k];
    }
    Store s{{"f", make_array(Ints{f})}, {"z", make_array(z)}, {"rec", make_array(rec)}, {"sea", make_array(sea)}, {"biome", make_array(biome)}, {"bio", make_array(bio, {10, m.n})}};
    for (const char* k : {"ice", "q", "lake", "acc"}) s[k] = make_array(zero);
    for (const char* k : {"wet", "salt"}) s[k] = make_array(no);
    return s;
}
Store plates(int f, int type, double mm) {                                 // 東西の2枚のプレートが x=0 の面で接する。北半球の境目は mm mm/年で押しあう
    const Mesh& m = get_mesh(f);
    std::vector<int32_t> p(m.n), one(m.n, 1), t(m.n, type);
    for (int64_t i = 0; i < m.n; i++) p[i] = m.pos[i * 3] > 0;
    const std::vector<float> zero(m.n);
    Store s{{"f", make_array(Ints{f})}, {"c_plate", make_array(p)}, {"c_kind", make_array(one)}, {"c_btype", make_array(t)}, {"w", make_array(Reals{0, 0, mm / R_KM, 0, 0, 0}, {2, 3})}};
    for (const char* k : {"c_orog", "orogt", "c_hc", "c_age"}) s[k] = make_array(zero);
    return s;
}
Store weather(int f) {
    const std::vector<float> t(get_mesh(f).n * 12, 18), p(get_mesh(f).n * 12, 2);
    return {{"f", make_array(Ints{f})}, {"T_sl", make_array(t)}, {"P", make_array(p)}};
}
const Say quiet = [](const std::string&) {};
}  // namespace

static Test sea("people.sea", [](Check& c) {                                // 2400km ほどの海の向こうにも、船で人が住み、作物が届く。船で運ぶ年数より早くは着かない
    auto far = [](const double* x) { return x[0] < 0.2 && x[0] > -0.2 && x[1] > 0; };
    const Store s = flat(128, [&](const double* x) { return x[0] > 0.55 || far(x); });
    const Fine w(s);
    People P(w, 1, plates(64, 1, 50), weather(64), quiet, {});
    for (int k = 0; k < 3; k++) Peek::run(P, k);
    const double least = 5000 - 0.8 * (std::acos(0.2) - std::acos(0.55)) * R_KM / 3.0;      // 3.0: people.cpp の SAIL
    int64_t n = 0, here = 0, grown = 0;
    bool first = true, late = true, after = true, source = true, all = true, none = true;
    for (int64_t i = 0; i < P.L.m.n; i++) {
        if (!P.L.land[i]) { none &= P.lang[i] < 0; continue; }
        const double a = P.arrive[i], f = P.farm[i];
        all &= (P.lang[i] >= 0) == (a > 0);
        if (!far(&P.L.m.pos[i * 3])) { first &= a > 5000; continue; }
        n++, here += a > 0, grown += f > 0;
        late &= a < least && f < least;
        if (f > 0) after &= f <= a + 1, source &= Peek::farm_src(P)[i] >= 0;
    }
    yes(c, "出発点の大陸には、5000年前より先に着く", first), yes(c, "海の向こうにも人が住む", here > 0.9 * n), yes(c, "海の向こうにも作物が届く", grown > 0.5 * n);
    yes(c, "船より早くは着かない", late), yes(c, "作物は人より先に着かない", after), yes(c, "作物の起源が決まっている", source);
    // 言語の区域: 人のいる陸の全部に、言語が1つずつある。言語の親は、前の番号で、先に生まれている
    yes(c, "人のいる陸には言語がある", all), yes(c, "海には言語がない", none);
    bool tree = true;
    for (size_t i = 0; i < P.node_parent.size(); i++)
        if (const int64_t p = P.node_parent[i]; p >= 0) tree &= p < (int64_t)i && P.node_age[i] <= P.node_age[p];
    yes(c, "言語の系統樹", tree && P.node_parent[0] == -1);
    std::map<int64_t, Mask> of;
    for (int64_t i = 0; i < P.L.m.n; i++) if (P.lang[i] >= 0) of.try_emplace(P.lang[i], P.L.m.n).first->second[i] = 1;
    int64_t whole = 0, cells = 0;
    for (auto& [l, mask] : of) {                                            // 後から農耕民の言葉が広がって切れた所のほかは、つながっている
        std::vector<int32_t> no;
        Ints size(parts(P.L.m, mask, no));
        for (int64_t i = 0; i < P.L.m.n; i++) if (mask[i]) size[no[i]]++, cells++;
        whole += *std::max_element(size.begin(), size.end());
    }
    yes(c, "言語がたくさんある", of.size() > 20), yes(c, "言語の土地はつながっている", whole > 0.9 * cells);
});

static Test river("people.river", [](Check& c) {                            // 2つの国の間に大河があれば、国境は川の線にそろう
    const Mesh& m = get_mesh(64);
    std::vector<float> z(m.n, 100), cost(m.n), d(m.n, 1e9f);
    std::vector<int32_t> l(m.n, -1);
    const double seat[2][2] = {{std::cos(.30), std::sin(.30)}, {std::cos(-.20), std::sin(-.20)}};
    int64_t at[2] = {};
    double best[2] = {-9, -9};
    for (int64_t i = 0; i < m.n; i++) {
        const double* x = &m.pos[i * 3];
        cost[i] = std::abs(x[1] - 0.10) < m.dx * 0.6 ? 60 : 1;              // 2つの都の真ん中（0.05）からずれた所に川
        for (int k = 0; k < 2; k++) if (const double v = x[0] * seat[k][0] + x[1] * seat[k][1]; v > best[k]) best[k] = v, at[k] = i;
    }
    for (int k = 0; k < 2; k++) d[at[k]] = 0, l[at[k]] = k;
    Gpu& g = gpu();
    auto bc = g.array(cost), bz = g.array(z), d0 = g.array(d), l0 = g.array(l), d1 = m.zeros(), l1 = m.zeros();
    for (int i = 0; i < 80; i++) g.run("k_people_spread", (uint32_t)m.n, {bc, bz, m.g_pos, m.g_nb, d0, l0, d1, l1}), std::swap(d0, d1), std::swap(l0, l1);
    l = g.list<int32_t>(l0);
    int64_t n = 0, ok = 0;
    for (int64_t i = 0; i < m.n; i++) {
        const double* x = &m.pos[i * 3];
        if (x[0] > 0.9 && std::abs(x[2]) < 0.1 && std::abs(x[1]) < 0.3 && cost[i] == 1) n++, ok += l[i] == (x[1] > 0.10 ? 0 : 1);
    }
    yes(c, "国境が川にそろう", n > 100 && ok > 0.97 * n);
});

static Test quakes("people.hazard", [](Check& c) {                          // 地震は、プレートの境目の近くで起きる。回数は、決めた式のとおり
    const Store s = flat(64, [](const double*) { return true; });
    const Fine w(s);
    const Land L(w, 32);
    const Hazard h = hazard(plates(32, 1, 50), L);
    double all = 0, near = 0, far = 0;
    bool kind = true;
    for (int64_t i = 0; i < L.m.n; i++) {
        const double km = std::abs(std::asin(L.m.pos[i * 3])) * R_KM;
        all += h.rate[i], near += km < 250 ? h.rate[i] : 0, far += km > 700 ? h.rate[i] : 0;
        kind &= h.rate[i] <= 0 || h.kind[i] == 1;
    }
    // 境目の長さ4万km、速さの平均は 50×2/π mm/年。M7以上は1kmと1mm/年あたり年3.3e-6回、M6.5以上はその3.2倍
    const double want = 2 * M_PI * R_KM * 50 * 2 / M_PI * 3.3e-6 * std::pow(10, 0.5);
    yes(c, "境目から250km以内に7割", near > 0.7 * all), c.number("700kmより遠く", far, 0), yes(c, "境目の種類", kind), c.number("回数", all / want, 1.15, 0.35);
    auto total = [&](int type, double mm) { const Hazard r = hazard(plates(32, type, mm), L); return std::accumulate(r.rate.begin(), r.rate.end(), 0.0); };
    yes(c, "裂けて広がる境目には少ない", total(4, 50) < all), yes(c, "動きの遅い境目には少ない", total(1, 5) < 0.2 * all);
});

static Test app("people.app", [](Check& c) {                                // 国境・町・領土・街道が、アプリに渡す形で食い違わない
    Toy o;
    o.f = 64;
    const Store s = flat(128, [&](const double* x) { return x[0] > o.edge; });
    const Fine w(s);
    People P(w, 1, plates(64, 1, 50), weather(64), quiet, {});
    P.st = toy_world(1, 501, o);
    const State& t = *P.st;
    nations::close(*P.st, 500);
    Peek::run(P, 4), Peek::run(P, 5);
    const Mesh& m = P.S.m;
    bool sea = true, name = true, spot = true;
    std::vector<int32_t> lab(m.n, -1);
    for (size_t i = 0; i < P.seats.size(); i++)
        for (int64_t k = 0; k < t.K; k++) if (t.own[k] == P.seats[i]) lab[t.cell[k]] = (int32_t)i;
    for (int64_t i = 0; i < w.m.n; i++) {
        sea &= !w.sea[i] || (P.cell[i] < 0 && P.country[i] < 0);
        const int64_t h = P.cell[i] >= 0 ? P.host[P.cell[i]] : -1;
        name &= P.country[i] == (h >= 0 ? lab[h] : -1);
    }
    for (int64_t k = 0; k < t.K; k++) spot &= P.site[k] >= 0 && P.cell[P.site[k]] == t.cell[k] && !w.sea[P.site[k]];
    yes(c, "国は陸だけにある", sea), yes(c, "細かい格子の国は、マスの持ち主と同じ", name), yes(c, "町は、そのマスの陸にある", spot), yes(c, "国がある", P.seats.size() > 5);

    Ints uids;
    for (auto& [u, r] : t.states.items) uids.push_back(u);
    std::sort(uids.begin(), uids.end());
    const Territory r = territory(t, m, P.keep, P.host, uids);
    std::map<int64_t, int64_t> no;
    for (size_t i = 0; i < r.order.size(); i++) no[r.order[i]] = i + 1;
    std::vector<uint16_t> now(m.n);
    std::set<int> months(r.mon.begin(), r.mon.end());
    c.number("変わった月の種類", months.size(), 12, 0), c.number("月の数", r.mon.size(), r.cell.size(), 0), c.number("年の数", r.at.size(), 502, 0);
    int64_t ghost = 0, seen = 0, alike = 0, pairs = 0;
    for (size_t y = 0; y + 1 < r.at.size(); y++) {
        for (uint32_t i = r.at[y]; i < r.at[y + 1]; i++) now[r.cell[i]] = r.own[i];
        for (int64_t i = 0; i < m.n; i++) {
            if (!now[i]) continue;
            const Realm& q = *t.states.find(r.order[now[i] - 1]);
            seen++, ghost += q.to >= 0 && q.to < (int64_t)y;                // 滅びた国の色が、地図に残っていないか
            if (y % 20 == 0)
                for (int k = 0; k < 6; k++)
                    if (const int b = m.nb[i * 6 + k] >= 0 ? now[m.nb[i * 6 + k]] : 0; b && b != now[i])
                        pairs++, alike += std::equal(&r.rgb[b * 3], &r.rgb[b * 3] + 3, &r.rgb[now[i] * 3]);
        }
    }
    yes(c, "滅びた国は、すぐに地図から消える", seen > 10000 && ghost == 0), yes(c, "接した国は、色が違う", pairs > 1000 && alike == 0);
    if (ghost || alike) printf("    滅びた国 %lld/%lld、同じ色 %lld/%lld\n", (long long)ghost, (long long)seen, (long long)alike, (long long)pairs);
    int64_t mine = 0, same = 0;
    for (int64_t k = 0; k < t.K; k++)
        if (t.is_state(t.own[k]) && std::count(P.seats.begin(), P.seats.end(), t.own[k])) mine++, same += now[t.cell[k]] == no[t.uid[t.own[k]]];
    yes(c, "記録をたどると、最後の領土になる", mine > 100 && same > 0.95 * mine);

    const Store road = roadmap(P);
    const auto at = as_list<int64_t>(road.at("rd_at")), edge = as_list<int64_t>(road.at("rd_edge")), level = as_list<int64_t>(road.at("rd_level")), a = as_list<int64_t>(road.at("re_a")), b = as_list<int64_t>(road.at("re_b")), line = as_list<int64_t>(road.at("rl_at"));
    c.number("道の年の数", at.size(), t.y + 3, 0), c.number("道の変化の数", at.back(), edge.size(), 0), c.number("道の線の点の数", line.back() * 3, road.at("rl_pos").size(), 0);
    Ints last(a.size());
    for (size_t i = 0; i < edge.size(); i++) last[edge[i]] = level[i];
    for (size_t i = 1; i < line.size(); i++) yes(c, "道の線は2点より多い", line[i] - line[i - 1] >= 2);
    std::map<std::pair<int64_t, int64_t>, int64_t> built;
    for (size_t i = 0; i < a.size(); i++) built[{a[i], b[i]}] = last[i];
    for (int64_t e = 0; e < t.E; e++) {
        auto x = built.find({t.cell[t.EI[e]], t.cell[t.EJ[e]]});
        c.number("最後の道の段階", x == built.end() ? 0 : x->second, t.roads_level[e], 0);
    }
    yes(c, "道がある", a.size() > 20);
});
