// 名前の決まり（tests/test_people.py の、名前の試験）。小さな世界の1500年を C++ だけで計算して調べるので、見本はいらない
#include <format>
#include <set>

#include "chronicle.h"
#include "forms.h"
#include "gold.h"
#include "mesh.h"
#include "nouns.h"
#include "npz.h"
#include "samurai.h"
#include "setting.h"

namespace {
constexpr int64_t EVER = 1 << 30;

// 平らな丸い大陸に、語族8つ・言語40の人々が住んでいる世界
struct Toy {
    std::vector<double> relief, elev;
    std::vector<uint8_t> land;
    std::unique_ptr<State> w;
    Ground ground;

    Toy() {
        const Mesh& m = get_mesh(32);
        const int64_t n = m.n;
        constexpr int TONGUES = 40;
        Rng g{1};
        Ints cells, biome(n), E(n * 4, -1), par(TONGUES, -1), tongue(TONGUES);
        std::vector<double> zero(n), walk(n, 1), crop(n), farm(n, -1), X(n * 4), dens(n), area(n), T(n * 12), P(n * 12), age(TONGUES, 7000);
        std::vector<uint8_t> sea_near(n);
        relief = elev = zero, land.resize(n);
        for (int64_t i = 0; i < n; i++)
            if ((land[i] = m.pos[i * 3] > 0.45)) cells.push_back(i), crop[i] = 0.6, farm[i] = 9000, dens[i] = 5, biome[i] = 5;
        std::vector<const double*> home;                          // 言語ごとの、はじめの土地
        for (int64_t i : g.pick(cells.size(), TONGUES)) home.push_back(&m.pos[cells[i] * 3]);
        for (int64_t i = 0; i < n; i++) {
            const double* x = &m.pos[i * 3];
            area[i] = m.area[i] * R_KM * R_KM;
            const double lat = std::asin(clip(x[2], -1, 1)), south = lat < 0 ? -1 : 1;      // 気候は、緯度だけで決める（planet/season.py の guess）
            for (int k = 0; k < 12; k++) {
                const double c = std::cos((k - 0.7) / 12 * 2 * M_PI);
                T[k * n + i] = 28 - 42 * std::pow(std::abs(std::sin(lat)), 1.6) - 16 * std::sin(lat) * c, P[k * n + i] = 2.5 * (1 - 0.5 * south * std::min(std::abs(lat) / 0.3, 1.) * c);
            }
            if (!land[i]) continue;
            for (int k = 0; k < 6; k++) sea_near[i] |= m.nb[i * 6 + k] >= 0 && m.pos[m.nb[i * 6 + k] * 3] <= 0.45;
            E[i * 4] = std::max_element(home.begin(), home.end(), [&](auto a, auto b) { return dot3(a, x) < dot3(b, x); }) - home.begin(), X[i * 4] = 1;
        }
        for (int i = 0; i < TONGUES; i++) {
            tongue[i] = i;
            if (i >= 8) par[i] = (i - 8) % 8, age[i] = 5200 + 1600. * (i - 8) / (TONGUES - 9);
        }
        Store in;
        for (auto [k, v] : {std::pair("relief", &relief), {"elev", &elev}, {"wet", &zero}, {"q", &zero}, {"aet", &zero}, {"heat", &zero}, {"walk", &walk}, {"crop", &crop}, {"farm", &farm}, {"dens", &dens}, {"area", &area}, {"age", &age}})
            in[k] = make_array(*v);
        in["pos"] = make_array(m.pos, {n, 3}), in["nb"] = make_array(m.nb, {n, 6}), in["land"] = in["landf"] = make_array(land), in["sea_near"] = make_array(sea_near), in["biome"] = make_array(biome);
        in["T"] = make_array(T, {12, n}), in["P"] = make_array(P, {12, n}), in["E"] = make_array(E, {n, 4}), in["X"] = make_array(X, {n, 4}), in["par"] = make_array(par), in["tongue"] = make_array(tongue);
        in["seed"] = make_scalar<int64_t>(1), in["start"] = make_scalar<int64_t>(1500), in["seats"] = make_scalar<int64_t>(256);
        w = nations::begin(in);
        for (int y = 0; y <= 1500; y++) nations::step(*w, y);
        nations::close(*w, 1500);
        ground = {m.pos, relief, elev, land};
    }
};
const Toy& toy() {
    static const Toy t;
    return t;
}
struct Naming {                                                   // 名の付け方を変える。終わったら元に戻す
    Setting was = HERE;
    Naming(int naming, int people) { HERE.naming = naming, HERE.people = people; }
    ~Naming() { HERE = was; }
};
struct Ask {
    Check& c;
    void operator()(bool ok, const std::string& what) {
        c.seen++;
        if (!ok && c.bad++ < 10) printf("    %s\n", what.c_str());
    }
};
bool kanji(const std::string& q) { return q >= "一" && q <= "鿿" || q == "々"; }
template <class F> bool each(const std::string& s, F f) {         // どの文字も f に合うか。空なら false
    for (size_t i = 0; i < s.size(); i += step(s[i]))
        if (!f(s.substr(i, step(s[i])))) return false;
    return !s.empty();
}
bool legal(const std::string& s) {                                // 名に使ってよい文字
    return each(s, [](const std::string& q) { return q >= "ァ" && q <= "ヴ" || q >= "ぁ" && q <= "ん" || kanji(q) || any("ー〇・（） ", q); });
}
bool hira(const std::string& s) {
    return each(s, [](const std::string& q) { return q >= "ぁ" && q <= "ん" || q == "ー"; });
}
Ints order(const Chronicle& C) {
    Ints r;
    for (auto& x : C.sname) r.push_back(x.first);
    return r;
}
Set texts(const Chronicle& C) {                                   // 国の名の全部
    Set r;
    for (auto& [u, h] : C.sname)
        for (auto& x : h) r.insert(x.second.text);
    return r;
}
void no_twins(Ask& ok, const Chronicle& C, const State& w, int64_t least) {      // 同じ時代に、同じ名の国はない。least: 調べる国の、最大の広さ（マス）
    for (int64_t y = 0; y <= 1500; y += 100) {
        std::set<std::string> seen;
        for (auto& [u, r] : w.states.items)
            if (r.top >= least && r.from <= y && (r.to < 0 || r.to > y)) ok(seen.insert(C.name_at(u, y)->text).second, std::to_string(y) + "年に同じ名の国: " + C.name_at(u, y)->text);
    }
}

// 国・君主・町に名が付き、話す言葉が替わった土地では名も移る
Test follow("names", [](Check& c) {
    Ask ok{c};
    Naming n(0, 0);
    auto& w = *toy().w;
    Chronicle C(w, toy().ground, 1);
    ok(w.states.size() > 200 && w.rulers_reign.size() > 2000, "歴史が短すぎる");
    no_twins(ok, C, w, 3);                                        // この方式では、3マスに届かなかった小さな国の名と重なることがある（Python も同じ）
    for (auto& x : texts(C)) ok(legal(x) && !names::AVOID.count(x), "国の名 " + x);
    for (auto& r : C.rname) ok(legal(r.name) && !names::FAMOUS.count(r.name), "君主の名 " + r.name);
    int moved = 0;
    for (int64_t k = 0; k < w.K; k++) {
        auto& h = C.town(k);
        moved += h.size() > 1;
        for (size_t i = 0; i < h.size(); i++) ok(legal(h[i].n.text) && (i ? h[i - 1].y <= h[i].y : h[i].how == 0), "町の名 " + h[i].n.text);
    }
    ok(moved > 0, "名の移った町がない");
    const Ints o = order(C);
    auto [meta, A] = C.pack(o);
    const Array& text = A.at("text");
    const int64_t strings = meta["strings"].i;
    ok(std::count(text.bytes.begin(), text.bytes.end(), '\n') + 1 == strings, "文字列の数");
    for (const char* t : {"st_", "nm_", "fm_", "cp_", "tw_", "rg_", "sr_", "ev_", "wr_", "pc_", "fk_"}) {
        std::set<int64_t> len;
        for (auto i = A.lower_bound(t); i != A.end() && i->first.starts_with(t); ++i)
            if (!i->first.ends_with("_rgb")) len.insert(i->second.size());
        ok(len.size() == 1 && *len.begin() > 0, std::string("列の長さが違う: ") + t);
    }
    for (const char* t : {"nm_state", "fm_state", "cp_state", "rg_state", "sr_state"}) {
        const auto v = A.at(t).list<int32_t>();
        ok(std::is_sorted(v.begin(), v.end()) && v.front() >= 1 && v.back() <= (int64_t)o.size(), std::string("国の番号 ") + t);
    }
    const auto y = A.at("ev_y").list<int32_t>(), kind = A.at("ev_kind").list<int32_t>(), name = A.at("nm_text").list<int32_t>();
    ok(std::is_sorted(y.begin(), y.end()) && *std::max_element(kind.begin(), kind.end()) < (int64_t)meta["says"].arr.size() && *std::max_element(name.begin(), name.end()) < strings, "出来事の並び");
    std::set<std::string> fams;
    for (auto& f : meta["families"].arr) fams.insert(f.s);
    for (const char* f : {"日本語族", "シナ・チベット語族", "朝鮮語族", "ドラヴィダ語族"}) ok(fams.count(f) > 0, std::string("話されていない: ") + f);      // 地球の言語も、この惑星で話される
});

// 一般名詞の表: 重なりがなく、漢字の語にはよみがあり、使わない名が入っていない
Test table("nouns.table", [](Check& c) {
    Ask ok{c};
    ok(names::AVOID.count("日本") && names::SECTS.count("イエス") && names::FAMOUS.count("ナポレオン") && samurai::CLANS.count("織田") && samurai::GIVEN.count("信長"), "使わない名の一覧");
    auto& T = nouns::table();
    Set J, all;
    for (auto& [k, v] : T.find(nouns::PLACE)->items)
        for (auto& x : v) J.insert(x.text);
    ok(J.count("薩摩") && J.count("長野") && J.count("横浜") && !J.count("琉球") && !J.count("日本") && !J.count("中央") && !J.count("北") && J.size() > 1500, "日本の地名");
    ok(T.size() >= 12, "大分類の数");
    for (auto& [big, kinds] : T.items)
        for (auto& [small, v] : kinds.items) {
            ok(v.size() >= 12, small + " の語が少ない");
            for (auto& [a, y] : v) {
                bool has = false;
                each(a, [&](const std::string& q) { return has |= kanji(q), true; });
                ok(all.insert(a).second && legal(swap_all(a, "ヶ", "ケ")) && has == !y.empty() && (y.empty() || hira(y)), a + " " + y);
                ok(J.count(a) || !names::AVOID.count(a) && !names::FAMOUS.count(a) && !names::SECTS.count(a) && !names::AVOID.count(y) && !names::FAMOUS.count(y) && !names::SECTS.count(y), "使わない名 " + a);
            }
        }
});

// 一般名詞から名を付けても歴史は変わらず、同じ時代に同じ名の国はない。君主の名は、国の名とは別の分類から選ぶ
Test noun("nouns", [](Check& c) {
    Ask ok{c};
    auto& w = *toy().w;
    std::pair<Json, Store> before;
    {
        Naming n(0, 0);
        Chronicle a(w, toy().ground, 1);
        before = a.pack(order(a));
    }
    Naming n(1, 0);
    Chronicle C(w, toy().ground, 1), again(w, toy().ground, 1);
    auto [meta, B] = C.pack(order(C));
    for (auto& [k, a] : before.second) {                          // 名前のほかは、同じ記録になる
        const std::string t = k.substr(0, 3);
        if (any("st_ fm_ cp_ sr_ wr_ pc_ sf_ fc_ fh_", t) || k == "rg_from" || k == "rg_to" || k == "rg_age" || k == "fk_born" || k == "fk_pop" || k == "ft_y") ok(a.bytes == B.at(k).bytes, "歴史が変わった: " + k);
    }
    for (size_t i = 0; i < C.rname.size(); i++) ok(C.rname[i].name == again.rname[i].name, "作るたびに名が違う");
    no_twins(ok, C, w, 0);
    Set J, folk;
    for (auto& [k, v] : nouns::table().find(nouns::PLACE)->items)
        for (auto& x : v) J.insert(x.text);
    bool second = false, local = false;
    for (auto& x : texts(C)) {
        ok(J.count(x) || !names::AVOID.count(x) && !names::FAMOUS.count(x), "使わない名 " + x);
        ok(x.find("第3") == x.npos, x), second |= x.ends_with("第2"), local |= J.count(x) > 0;
    }
    ok(second, "「第2」の付く国がない");
    for (auto& f : C.fname) ok(folk.insert(f.text).second, "同じ名の民族 " + f.text);
    // 昔の国の名は、同じ民族か同じ都の国だけが受けつぐ。ほかの民族の名は使わない
    struct Old { int64_t to, top; std::set<int64_t> folk, cap; std::string all; };
    std::map<int64_t, Old> old;
    int heirs = 0;
    for (auto& [u, h] : C.sname) {
        const Realm& r = *w.states.find(u);
        const int64_t k = C.caps.at(u)[0].second, y = h[0].first, e = r.folk >= 0 ? r.folk : C.folk_at(k, y);
        const names::Name& m = h[0].second;
        ok(m.text == C.fname[e].text || !folk.count(m.text), "ほかの民族の名 " + m.text);
        if (m.mean.starts_with("昔の")) {
            heirs++;
            const std::string base = m.mean.substr(6, m.mean.size() - 6 - std::string("を継ぐ国").size());
            ok(std::any_of(old.begin(), old.end(), [&](auto& q) { auto& o = q.second; return o.to >= 0 && y - 1000 < o.to && o.to <= y && o.top >= 12 && (o.folk.count(e) || o.cap.count(k)) && any(o.all, base); }), "継げないはずの名 " + m.text);
        } else
            ok(!m.text.ends_with("第2"), m.text);
        Old& o = old[u] = {r.to, r.top, {e}, {k}, ""};
        for (auto& d : w.rulers_dynasty)
            if (d[0] == u) o.folk.insert(d[2]), o.cap.insert(d[3]);      // 途中で支配する民族が替わって、名を変えることがある
        for (auto& x : h) o.all += x.second.text + " ";
    }
    ok(heirs > 0, "昔の国の名を継いだ国がない");
    for (size_t i = 0; i < C.rname.size(); i++) {                 // 君主は「名・家名」。王朝の名は家名
        auto& [nm, house] = C.rname[i];
        ok(nm.find("・") != nm.npos && nm.find("・") == nm.rfind("・"), nm);
        if (!house.empty() && w.rulers_reign[i].how != 6) ok(any(nm, house.substr(0, house.size() - 3)), nm + " " + house);
    }
    ok(names::label({"化粧水", "けしょうすい"}, "川") == "化粧水川" && names::label({"白川", "しらかわ"}, "川") == "白川", "地形の名の表示");
    Set lang;
    bool place = false;
    for (auto& [id, t] : C.tongues.items) {
        ok(lang.insert(t.name).second, "同じ名の言語 " + t.name);
        ok(nouns::table().has(t.family), "大分類 " + t.family);
        place |= t.family == nouns::PLACE;
        Set wide;
        for (auto& x : *t.wide) wide.insert(x.text);
        for (auto& x : *t.near) ok(wide.count(x.text) > 0, "小分類の語が大分類にない " + x.text);
        for (auto& x : *t.more) ok(!wide.count(x.text) && !J.count(x.text), "人名と国の名の分類が同じ " + x.text);
    }
    ok(place && local, "日本の地名を使う語族がない");             // どれか1つの語族で使う
    ok(before.first["people"].s == "人" && meta["people"].s == "民族" && before.first["says"].arr.size() == meta["says"].arr.size(), "言い方");
});

// 人名だけを戦国武将風にしても、歴史も国の名も変わらない。通字を受けつぎ、実在の武将の名は使わず、同じ名の人はいない
Test warlord("samurai", [](Check& c) {
    Ask ok{c};
    auto& w = *toy().w;
    std::vector<std::string> plain;
    {
        Naming n(0, 0);
        Chronicle a(w, toy().ground, 1);
        for (auto& [u, h] : a.sname)
            for (auto& x : h) plain.push_back(x.second.text);
    }
    Naming n(0, 1);
    Chronicle C(w, toy().ground, 1);
    size_t at = 0;
    for (auto& [u, h] : C.sname)
        for (auto& x : h) ok(x.second.text == plain.at(at++), "国の名が変わった " + x.second.text);
    auto& R = w.rulers_reign;
    Texts men, own;
    for (size_t i = 0; i < C.oname.size(); i++) {
        if (w.court_people[i].same < 0) men.push_back(C.officer(i));
        ok(!samurai::GIVEN.count(C.oname[i].name) && !samurai::CLANS.count(C.oname[i].house) && hira(C.read(i, true)), "家臣 " + C.officer(i));
    }
    for (size_t i = 0; i < R.size(); i++) {
        if (R[i].who < 0 && R[i].how != 6) own.push_back(C.rname[i].name);
        ok(hira(C.read(i)), "読み " + C.rname[i].name);
    }
    const Set a(men.begin(), men.end()), b(own.begin(), own.end());
    ok(men.size() > 1000 && a.size() > 0.995 * men.size() && b.size() > 0.995 * own.size(), "同じ名の人が多い");
    ok(std::count_if(a.begin(), a.end(), [&](auto& x) { return b.count(x) > 0; }) < 5, "家臣と君主の名が重なる");
    for (auto* v : {&a, &b})
        for (auto& x : *v) ok(!samurai::REAL.count(x), "実在の武将 " + x);
    int share = 0, pairs = 0;                                     // 同じ王朝の続く2人が、同じ字を持つ割合
    std::map<int64_t, size_t> last;
    for (size_t i = 0; i < R.size(); i++) {
        auto [p, fresh] = last.try_emplace(R[i].uid, i);
        if (fresh) continue;
        const size_t j = std::exchange(p->second, i);
        if (R[i].dyn != R[j].dyn || R[i].sex || R[j].sex || elected(R[i].form) || elected(R[j].form) || R[i].who >= 0 || C.rname[i].house != C.rname[j].house) continue;
        const std::string x = C.rname[i].name.substr(C.rname[i].name.size() - 6), y = C.rname[j].name.substr(C.rname[j].name.size() - 6);
        pairs++, share += any(y, x.substr(0, 3)) || any(y, x.substr(3));
    }
    ok(pairs > 200 && share > 0.5 * pairs, std::format("通字 {} / {}", share, pairs));
});

// 昔の国の名を継ぐとき、同じ名の国が同時にあれば方角を、なければ番号などを付ける
Test direction("nouns.compass", [](Check& c) {
    Ask ok{c};
    Naming n(1, 0);
    auto& w = *toy().w;
    Chronicle C(w, toy().ground, 1);
    struct Use { int64_t u, from, to; std::string base; const names::Name* n; };
    std::vector<Use> use;
    for (auto& [u, h] : C.sname)
        for (size_t i = 0; i < h.size(); i++) {
            auto& x = h[i].second;
            const int64_t end = w.states.find(u)->to;
            use.push_back({u, h[i].first, i + 1 < h.size() ? h[i + 1].first : end >= 0 ? end : EVER, x.mean.starts_with("昔の") ? x.mean.substr(6, x.mean.size() - 18) : x.text, &x});
        }
    int seen = 0;
    for (auto& a : use) {
        if (!a.n->mean.starts_with("昔の")) continue;
        const bool with = std::any_of(use.begin(), use.end(), [&](auto& b) { return b.u != a.u && b.base == a.base && (b.from < a.from && a.from < b.to || b.from == a.from); });
        const bool way = std::any_of(nouns::COMPASS.begin(), nouns::COMPASS.end(), [&](auto& q) { return a.n->text == q.substr(0, q.find(':')) + a.base; });
        ok(with == way, a.n->text), seen += with;
    }
    ok(seen > 0, "方角の付いた名がない");
    auto& P = toy().ground.pos;
    auto at = [&](double lon, double lat) {                       // 経度と緯度から、一番近いマス
        lon *= M_PI / 180, lat *= M_PI / 180;
        const double q[3] = {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
        int64_t best = 0;
        for (size_t i = 1; i < P.size() / 3; i++)
            if (dot3(&P[i * 3], q) > dot3(&P[best * 3], q)) best = i;
        return best;
    };
    const int64_t o = at(105, 6);
    ok(C.compass(at(125, 6), {o})[0] == "東:ひがし" && C.compass(at(85, 6), {o})[0] == "西:にし" && C.compass(at(105, -14), {o})[0] == "南:みなみ" && C.compass(at(105, 26), {o})[0] == "北:きた", "東西南北");
    const Ints three = {at(90, 0), at(105, 1), at(120, 0)};
    ok(C.compass(three[0], three)[0] == "西:にし" && C.compass(three[1], three)[0] == "中央:ちゅうおう" && C.compass(three[2], three)[0] == "東:ひがし", "3つの国");
});

// 町が国の都になると、名から「村」「町」などが取れる。それより前の名は変わらない
Test capital("nouns.capital", [](Check& c) {
    Ask ok{c};
    Naming n(1, 0);
    auto& w = *toy().w;
    Chronicle C(w, toy().ground, 1);
    std::set<int64_t> seat;
    for (auto& [u, v] : C.caps)
        for (auto& [y, k] : v) seat.insert(k);
    int grown = 0, villages = 0;
    for (int64_t k : seat)
        if (auto& h = C.town(k); h.size() > 1 && h[1].how == 4) {
            const std::string &a = h[0].n.text, &b = h[1].n.text;
            grown++, ok(a.starts_with(b) || any("京城府", tail(b)), a + " → " + b);
        }
    auto& stem = static_cast<nouns::NounNamer&>(*C.N).stem;
    for (auto& [u, v] : C.caps)
        for (auto& [y, k] : v) ok(!stem.count(C.town_at(k, y).text), "都の名 " + C.town_at(k, y).text);
    for (int64_t k = 0; k < w.K; k++) villages += !seat.count(k) && stem.count(C.town(k).back().n.text);
    ok(grown > 20 && villages > 50, std::format("都になって変わった名 {}、村など {}", grown, villages));
});
}
