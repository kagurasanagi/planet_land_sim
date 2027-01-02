// 都市と、いまの国のまとめ（planet/people.py の cities, countries_now, run）
#include <chrono>

#include "chronicle.h"
#include "people.h"

void People::cities() {
    sites();
    const State& t = *st;
    const Mesh& m = w.m;
    const double* town = t.eco_town;
    Ints no(t.S, -1), count(seats.size());
    for (size_t i = 0; i < seats.size(); i++) no[seats[i]] = i;
    int64_t free = 0;                                               // どの国のものでもない町の数
    auto owner = [&](int64_t i) { return t.own[i] >= 0 && t.own[i] < t.S ? no[t.own[i]] : -1; };
    auto put = [&](int64_t i, bool cap) {
        const int64_t p = site[i], co = owner(i);
        (co >= 0 ? count[co] : free)++;
        const names::Name& n = C->town_at(i, C->end);
        const char* kind = coast_[p] ? "港町" : w.q[p] > 200 ? "川の町" : shore_[p] ? "湖の町" : w.z[p] > 900 ? "山の町" : "平野の町";
        city.push_back({p, t.cell[i], co, t.folk_tongue[t.folk_dom[i]], cap, std::max(town[i], 800 + 0.01 * t.eco_N[i]), kind, n.roman, n.text, n.yomi, n.mean});
    };
    std::vector<char> is_cap(t.K);
    for (int64_t s : seats) {
        is_cap[t.cap[s]] = 1;
        if (site[t.cap[s]] >= 0) put(t.cap[s], true);
    }
    const Ints order = np_argsort(t.K, [&](int64_t i) { return -town[i]; });
    for (int64_t r = 0; r < std::min<int64_t>(t.K, 4000); r++) {
        const int64_t i = order[r], co = owner(i);
        if (is_cap[i] || site[i] < 0 || t.own[i] < 0) continue;
        const int64_t most = co < 0 ? 160 : (int64_t)clip(std::nearbyint(1.3 * std::pow(t.pop_[seats[co]] / 1e6, 0.62)) + 1, 1, 26);
        if ((co < 0 ? free : count[co]) >= most) continue;
        double near = 1e300;
        for (const City& o : city) {
            double d[3];
            for (int k = 0; k < 3; k++) d[k] = m.pos[o.cell * 3 + k] - m.pos[site[i] * 3 + k];
            near = std::min(near, std::sqrt(dot3(d, d)));
        }
        if (near * R_KM >= 130) put(i, false);
    }
    std::stable_sort(city.begin(), city.end(), [](const City& a, const City& b) { return a.pop > b.pop; });
    if (city.empty()) return say_("都市 0");
    char x[300];
    snprintf(x, sizeof x, "都市 %zu。最大 %s %.0f 万人", city.size(), city[0].kana.c_str(), city[0].pop / 1e4);
    say_(x);
}

void People::countries_now() {
    const State& t = *st;
    countries.assign(seats.size(), {});
    for (int64_t i = 0; i < w.m.n; i++) if (country[i] >= 0) countries[country[i]].area += w.m.area[i] * (float)(R_KM * R_KM);
    std::vector<const City*> cap(seats.size());
    for (const City& o : city) if (o.capital && o.country >= 0) cap[o.country] = &o;
    for (size_t i = 0; i < seats.size(); i++) {
        Country& c = countries[i];
        if (!cap[i] || c.area <= 0) continue;
        const int64_t s = seats[i], r = C->ruler_at(t.uid[s], C->end);
        std::map<int64_t, double> by;                               // 言語 → 話す人
        double all = 0;
        for (int64_t k = 0; k < t.K; k++)
            if (t.own[k] == s)
                for (int j = 0; j < 4; j++) {
                    const double v = t.folk_X[k * 4 + j] * t.eco_N[k];
                    by[t.folk_tongue[std::max<int64_t>(t.folk_E[k * 4 + j], 0)]] += v, all += v;
                }
        std::vector<std::pair<int64_t, double>> top(by.begin(), by.end());
        std::stable_sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.second > b.second; });
        for (size_t k = 0; k < std::min<size_t>(top.size(), 3); k++) if (top[k].second > 0.02 * all) c.langs.push_back(C->tongues.find(top[k].first)->name);
        const names::Name& n = *C->name_at(t.uid[s], C->end);
        c.ok = true, c.uid = t.uid[s], c.roman = n.roman, c.kana = n.text, c.yomi = n.yomi, c.mean = n.mean, c.kind = SUFFIX[t.form[s]], c.pop = t.pop_[s], c.capital = cap[i]->kana, c.cap_cell = cap[i]->cell;
        c.founded = (double)(t.start - t.states.find(c.uid)->from);
        if (t.rul[s] >= 0) c.folk = C->fname[t.rul[s]].text;
        if (r >= 0) c.ruler = C->title(r) + " " + C->rname[r].name;
    }
}

void People::run() {
    auto step = [&](const char* what, auto f) {
        const auto t = std::chrono::steady_clock::now();
        f();
        char x[100];
        snprintf(x, sizeof x, "  （%s %.1f秒）", what, std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count());
        say_(x);
    };
    step("人類の拡散", [&] { disperse(); });
    step("農耕", [&] { farming(); });
    step("言語", [&] { languages(); });
    step("国の歴史", [&] { states(); });
    step("名づけ", [&] {
        ground_ = std::make_shared<Ground>(Ground{S.m.pos, S.relief, S.elev, S.land});
        C = std::make_shared<Chronicle>(*st, *ground_, seed, say_);
    });
    step("国境", [&] { borders(); });
    step("都市", [&] { cities(); });
    step("国のまとめ", [&] { countries_now(); });
}
