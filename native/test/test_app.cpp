// アプリに渡す表（Chronicle の pack）の、中身のつながり（tests/test_people.py の reach_the_app などの試験）。見本はいらない
#include <set>

#include "nouns.h"
#include "territory.h"
#include "toy_story.h"

namespace {
struct Packed {                                                    // ふつうの名の付け方での、年表と表。1度だけ作る
    std::unique_ptr<Chronicle> C;
    Json meta;
    Store A;
    Texts text;
};
const Packed& plain() {
    static const Packed t = [] {
        Naming n(0, 0);
        Packed r;
        r.C = std::make_unique<Chronicle>(toy_history(), toy_ground(), 1);
        std::tie(r.meta, r.A) = r.C->pack(order(*r.C));
        r.text = strings(r.A);
        return r;
    }();
    return t;
}
int64_t most(const Ints& v) { return *std::max_element(v.begin(), v.end()); }
int64_t least(const Ints& v) { return *std::min_element(v.begin(), v.end()); }
bool rising(const Ints& v) { return std::is_sorted(v.begin(), v.end()); }
bool all_months(const Ints& v) { return std::set(v.begin(), v.end()).size() == 12 && least(v) == 0 && most(v) == 11; }

// 君主と戦争の月が、アプリに渡す表に残る。国の並びは、領土の図と同じもの
Test months("app.months", [](Check& c) {
    Naming n(0, 0);
    auto& w = toy_history();
    Ints keep, host(toy_ground().land.size(), -1);
    for (int64_t s = 0; s < w.S; s++)
        if (w.alive[s] && w.n[s] >= 5) keep.push_back(w.uid[s]);
    for (size_t i = 0; i < host.size(); i++)
        if (toy_ground().land[i]) host[i] = i;
    Chronicle C(w, toy_ground(), 1);
    const Store A = C.pack(territory(w, get_mesh(32), keep, host, order(C)).order).second;
    for (std::string t : {"rg_", "wr_"}) {
        const Ints y0 = column(A, t + "from"), m0 = column(A, t + "fm"), y1 = column(A, t + "to"), m1 = column(A, t + "tm");
        bool after = true;
        for (size_t i = 0; i < y0.size(); i++) after &= y1[i] < 0 || y1[i] * 12 + m1[i] >= y0[i] * 12 + m0[i];
        yes(c, t + " 終わりは、始まりより後", after), yes(c, t + " どの月にも始まる", all_months(m0));
    }
    Ints t = column(A, "ev_y");
    const Ints mon = column(A, "ev_mon");
    for (size_t i = 0; i < t.size(); i++) t[i] = t[i] * 12 + mon[i];
    yes(c, "出来事は月の順に並ぶ", rising(t));
});

// 君主になった家臣は、君主の記録でも同じ名になる。同じ家は、同じ家名を使う
Test courtiers("app.courtiers", [](Check& c) {
    auto& C = *plain().C;
    auto& w = toy_history();
    int64_t was = 0, other = 0, mixed = 0;
    for (size_t i = 0; i < w.rulers_reign.size(); i++)
        if (const int64_t p = w.rulers_reign[i].who; p >= 0) {
            was++;
            auto& name = C.rname[i].name;
            if (name.find("世") == name.npos) other += name.find(C.oname[p].name) == name.npos;
        }
    std::map<int64_t, std::string> house;
    for (size_t i = 0; i < w.court_people.size(); i++) mixed += house.try_emplace(w.court_people[i].house, C.oname[i].house).first->second != C.oname[i].house;
    yes(c, "君主になった家臣", was > 50), c.number("君主になって名の変わった家臣", other, 0, 0), c.number("家名が途中で変わった家", mixed, 0, 0);
});

// 会戦・軍・家臣の表が、たがいに正しい行を指す
Test battles("app.battles", [](Check& c) {
    auto& [C, meta, A, text] = plain();
    auto col = [&](const char* k) { return column(A, k); };
    const int64_t nw = col("wr_a").size(), nr = col("rt_state").size(), ng = col("rg_state").size();
    const Ints war = col("bt_war"), name = col("bt_name"), t = col("bt_t"), win = col("bt_win"), a = col("bt_a"), b = col("bt_b");
    yes(c, "会戦が100より多い", war.size() > 100), yes(c, "会戦の戦争", least(war) >= 0 && most(war) < nw);
    yes(c, "会戦の名", std::all_of(name.begin(), name.end(), [&](int64_t i) { return text[i].ends_with("の戦い"); }));
    yes(c, "軍の表", most(col("hs_war")) < nw && most(col("ar_host")) < (int64_t)col("hs_war").size() && most(col("ar_gen")) < nr && most(col("ar_king")) < ng);
    yes(c, "家臣の表", most(col("rt_king")) < ng && most(col("rt_prev")) < nr && rising(col("rt_state"))), yes(c, "軍の動きは、月の順", rising(col("ar_t")));
    yes(c, "守備の表", col("gd_at").back() == (int64_t)col("gd_cell").size() && col("gd_cell").size() == col("gd_men").size());
    const Ints kind = col("ev_kind"), y = col("ev_y"), mon = col("ev_mon"), no = col("ev_n"), word = col("ev_c"), won = col("ev_a");
    int64_t seen = 0, bad = 0;
    for (size_t e = 0; e < kind.size(); e++)
        if (const int64_t i = no[e]; kind[e] == kind_of(meta, "会戦")) seen++, bad += i < 0 || t[i] != y[e] * 12 + mon[e] || name[i] != word[e] || (win[i] == 0 ? a : b)[i] != won[e];
    yes(c, "年表の会戦が50より多い", seen > 50), c.number("会戦の表と合わない出来事", bad, 0, 0);
    yes(c, "会戦の番号が、文に残っていない", std::none_of(text.begin(), text.end(), [](auto& s) { return s.find("会戦#") != s.npos; }));
});

// 占領の移り変わりと、マスごとの広さを足した面積が、表に入る
Test occupied("app.occupation", [](Check& c) {
    auto& A = plain().A;
    auto& w = toy_history();
    const Ints at = column(A, "oc_at"), t = column(A, "oc_t"), cell = column(A, "oc_cell"), state = column(A, "oc_state");
    yes(c, "占領の表の長さ", at.back() <= (int64_t)t.size() && t.size() == cell.size() && t.size() == state.size() && t.size() > 1000);
    yes(c, "占領は月の順に並び、終わりもある", rising(t) && std::count(state.begin(), state.end(), 0) > 100);
    Ints now(toy_ground().land.size());
    for (size_t i = 0; i < cell.size(); i++) now[cell[i]] = state[i];
    int64_t bad = 0;
    for (int64_t k = 0; k < w.K; k++) bad += (now[w.cell[k]] > 0) != (w.occ[k] >= 0);
    c.number("たどった占領が、最後の状態と違うマス", bad, 0, 0);
    const Ints y = column(A, "sr_y"), area = column(A, "sr_area"), n = column(A, "sr_n");
    double mean = 0, all = 0, sum = 0;
    int64_t last = 0;
    for (int64_t k = 0; k < w.K; k++) mean += w.area[k] / (double)w.K, all += w.own[k] >= 0 ? w.area[k] : 0;
    bool near = true;
    for (size_t i = 0; i < y.size(); i++)
        if (y[i] == w.y) last++, sum += area[i], near &= std::abs((double)area[i] / n[i] - mean) <= 0.5 * mean;
    yes(c, "最後の年の国", last > 0), yes(c, "1マスの広さ", near), yes(c, "国の面積の合計", sum > 0.5 * all);
});

// マスごとの、月の気温と雨、海までの距離、近くで採れるものが、表に入る
Test places("app.places", [](Check& c) {
    auto& [C, meta, A, text] = plain();
    auto& w = toy_history();
    const size_t n = toy_ground().land.size();
    const Ints T = column(A, "pl_temp"), sea = column(A, "pl_sea"), res = column(A, "pl_res"), reap = column(A, "pl_reap");
    int64_t cold = 9999, hot = -9999, swing = 0;
    double far[2] = {}, count[2] = {};
    bool month = true;
    for (int64_t k = 0; k < w.K; k++) {
        const int64_t i = w.cell[k];
        const auto [a, b] = std::minmax_element(&T[i * 12], &T[i * 12] + 12);
        cold = std::min(cold, *a), hot = std::max(hot, *b), swing = std::max(swing, *b - *a);
        far[w.coast[k]] += sea[i], count[w.coast[k]]++;
        month &= reap[i] >= 1 && reap[i] <= 12;
    }
    yes(c, "気温", T.size() == n * 12 && cold > -900 && hot < 600 && swing > 50), c.number("雨の個数", A.at("pl_rain").size(), n * 12, 0);
    yes(c, "海沿いは、海に近い", far[1] / count[1] < far[0] / count[0]), yes(c, "収穫の月", month);
    Texts goods;
    for (auto& g : meta.find("goods")->arr) goods.push_back(g.s);
    yes(c, "採れるもの", goods == Texts{"銅", "錫", "鉄", "金銀", "塩", "馬", "香料"} && most(res) < 128 && most(res) > 0);
});

// 州と教皇の座が、表に入る。出来事の文に、埋まらないところがない
Test unions_("app.unions", [](Check& c) {
    auto& [C, meta, A, text] = plain();
    auto& w = toy_history();
    const int64_t n = column(A, "un_state").size(), cells = column(A, "ul_cell").size();
    yes(c, "州が10より多い", n > 10), yes(c, "州の表", most(column(A, "ul_unit")) <= n && cells == A.at("ul_unit").size() && cells == column(A, "ul_at").back());
    c.number("教皇の座", A.at("ps_faith").size(), w.church_log.size(), 0), c.number("教皇の呼び名", A.at("ft_pope").size(), w.faith_count, 0);
    for (const char* k : {"forms", "titles", "queens"}) c.number(k, meta.find(k)->arr.size(), 12, 0);
    auto& pacts = meta.find("pacts")->arr;
    yes(c, "約束の種類に封土がある", std::any_of(pacts.begin(), pacts.end(), [](auto& x) { return x.s == "封土"; }));
    const Ints kind = column(A, "ev_kind"), a = column(A, "ev_a"), b = column(A, "ev_b"), word = column(A, "ev_c");
    for (size_t e = 0; e < kind.size(); e++) {
        const std::string& say = meta.find("says")->arr[kind[e]].s;
        auto blank = [&](const char* k, int64_t v) { return say.find(k) != say.npos && v == 0; };      // 0 は、国でない、そえる語がない
        c.seen++;
        if (blank("{A}", a[e]) || blank("{B}", b[e]) || blank("{C}", word[e])) c.number("埋まらない文「" + say + "」", 1, 0);
    }
});

// 宗教の名は重ならず、実在の開祖や有名人の名を使わない。記録が表に入る
Test faiths("app.faiths", [](Check& c) {
    auto& [C, meta, A, text] = plain();
    auto& w = toy_history();
    Set seen;
    yes(c, "宗教が2より多い", w.faith_count > 2), c.number("宗教の名の数", C->creed.size(), w.faith_count, 0);
    for (size_t i = 1; i < C->creed.size(); i++) {
        const std::string& x = C->creed[i].first;
        const std::string founder = head(x, length(x) - 1);       // 「教」「派」を除く
        yes(c, x, seen.insert(x).second && !names::SECTS.count(founder) && !names::FAMOUS.count(founder));
    }
    c.number("色の数", A.at("ft_rgb").size(), w.faith_count * 3, 0), c.number("宗教の数", A.at("ft_y").size(), w.faith_count, 0);
    const int64_t n = A.at("fh_cell").size();
    yes(c, "広まりの表", column(A, "fh_at").back() == n && A.at("fh_faith").size() == n);
    const Ints s = column(A, "sf_state");
    yes(c, "国教の表", rising(s) && least(s) >= 1);
});
}
