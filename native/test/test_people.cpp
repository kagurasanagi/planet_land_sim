// 人の計算。見本は tools/golden_e.py。計算ずみの世界（PLANET_WORLD のフォルダー）と、見本の npz（PLANET_PEOPLE）があるときだけ、全体を比べる
#include <chrono>
#include <cstdlib>

#include "geology.h"
#include "gold.h"
#include "npz.h"
#include "people.h"
#include "roadmap.h"
#include "territory.h"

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
