#include "story.h"
#include <algorithm>

std::string fmt(const char* f, ...);
std::string manText(double v);

int Story::last(Span s, const int32_t* y, int at) {
    if (s.a >= s.b) return -1;
    int k = (int)(std::upper_bound(y + s.a, y + s.b, at) - y) - 1;
    return std::max(k, s.a);
}

bool Story::load(Planet& p) {
    if (ready) return true;
    if (!p.story) return false;
    const Json& js = p.story->js;
    a = std::make_shared<Arrays>(p.load(*p.story));
    static const int32_t zero[4] = {};
    std::map<std::string, int> rows;                                      // 表ごとの行の数。1つでも欠けた列があれば、その表は空とみなす
    auto prefix = [](const std::string& s) { return s.substr(0, 3); };
    for (auto& [k, v] : *a) if (v.type == "i4" || v.type == "u4") { auto i = rows.find(prefix(k)); if (i == rows.end()) rows[prefix(k)] = (int)v.n; else i->second = std::min(i->second, (int)v.n); }
    bool good = true;
    auto col = [&](const char* k) { auto i = a->find(k); if (i == a->end()) { good = false; return zero; } return i->second.as<int32_t>(); };
#define COL(x) x = col(#x)
    COL(st_born); COL(st_died); COL(st_parent); COL(st_killer); COL(st_folk); COL(st_top);
    COL(nm_y); COL(nm_text); COL(nm_yomi); COL(nm_mean); COL(fm_y); COL(fm_form); COL(cp_y); COL(cp_cell);
    COL(tw_y); COL(tw_text); COL(tw_yomi); COL(tw_mean); COL(tw_how);
    COL(rg_state); COL(rg_from); COL(rg_to); COL(rg_name); COL(rg_house); COL(rg_age); COL(rg_sex); COL(rg_adm); COL(rg_mil); COL(rg_dip); COL(rg_amb); COL(rg_tol); COL(rg_lux); COL(rg_how); COL(rg_exit); COL(rg_gen); COL(rg_form); COL(rg_folk);
    COL(sr_y); COL(sr_n); COL(sr_pop); COL(sr_gold); COL(sr_rev); COL(sr_men); COL(sr_leg); COL(sr_unrest); COL(sr_stance); COL(sr_rul); COL(sr_foreign); COL(sr_out); COL(sr_land); COL(sr_trade); COL(sr_mine); COL(sr_pay); COL(sr_army);
    COL(ev_y); COL(ev_kind); COL(ev_a); COL(ev_b); COL(ev_cell); COL(ev_c); COL(ev_n); COL(ev_size);
    COL(wr_a); COL(wr_d); COL(wr_from); COL(wr_to); COL(wr_goal); COL(wr_score); COL(wr_parts); COL(pc_kind); COL(pc_a); COL(pc_b); COL(pc_from); COL(pc_to);
    COL(fk_name); COL(fk_mean); COL(fk_tongue); COL(fk_born); COL(fk_dead); COL(fk_pop);
#undef COL
    if (!good) { p.story.reset(); return false; }
    ev_why = ev_luck = nullptr;
    if (a->count("ev_why") && a->count("ev_luck")) { ev_why = col("ev_why"); ev_luck = col("ev_luck"); }
    start = (int)js["start"].n(5000); end = (int)js["end"].n(5000);
    count = rows["st_"]; events = rows["ev_"]; wars = rows["wr_"]; folks = rows["fk_"];
    // 文字列の表（改行で区切ってある）
    auto& t = (*a)["text"].bytes;
    t.push_back('\n');
    str.push_back((char*)t.data());
    for (size_t i = 0; i < t.size(); i++) if (t[i] == '\n') { t[i] = 0; if (i + 1 < t.size()) str.push_back((char*)t.data() + i + 1); }
    // 国ごとの行の範囲。どの表も国の番号の順に並んでいる
    auto index = [&](std::vector<int>& at, const char* key, const char* tab, int n) {
        const int32_t* s = col(key); int m = rows[tab];
        at.assign(n + 2, 0);
        for (int i = 0; i < m; i++) if (s[i] >= 0 && s[i] <= n) at[s[i] + 1]++;
        for (int i = 1; i < n + 2; i++) at[i] += at[i - 1];
    };
    index(nmAt, "nm_state", "nm_", count); index(fmAt, "fm_state", "fm_", count); index(cpAt, "cp_state", "cp_", count); index(rgAt, "rg_state", "rg_", count); index(srAt, "sr_state", "sr_", count);
    auto& w = (*a)["spot"];
    if (w.n == 0) { w = (*a)["where"]; }
    auto q = w.as<int16_t>();
    for (size_t i = 0; i + 2 < w.n; i += 3) spot.push_back(normalize({q[i] / 32767.0f, q[i + 1] / 32767.0f, q[i + 2] / 32767.0f}));
    index(twAt, "tw_cell", "tw_", (int)spot.size());
    evOf.resize(count + 1); wrOf.resize(count + 1); pcOf.resize(count + 1);
    auto both = [&](std::vector<std::vector<int>>& v, const int32_t* x, const int32_t* y, int n) {
        for (int i = 0; i < n; i++) { if (x[i] > 0 && x[i] <= count) v[x[i]].push_back(i); if (y[i] > 0 && y[i] <= count && y[i] != x[i]) v[y[i]].push_back(i); }
    };
    both(evOf, ev_a, ev_b, events); both(wrOf, wr_a, wr_d, wars); both(pcOf, pc_a, pc_b, rows["pc_"]);
    // 民族の移り変わり
    fc_at = (*a)["fc_at"].as<uint32_t>(); fc_cell = (*a)["fc_cell"].as<uint16_t>(); fc_folk = (*a)["fc_folk"].as<uint16_t>();
    folkSteps = (int)(*a)["fc_at"].n - 1;
    if (folkSteps > 0 && fc_at[folkSteps] > std::min((*a)["fc_cell"].n, (*a)["fc_folk"].n)) folkSteps = 0;
    auto rgb = [&](const char* k, std::vector<uint32_t>& o) { auto& c = (*a)[k]; auto b = c.as<uint8_t>(); for (size_t i = 0; i + 2 < c.n; i += 3) o.push_back(b[i] | b[i + 1] << 8 | b[i + 2] << 16); };
    rgb("fk_rgb", folkRgb); rgb("fm_rgb", familyRgb);
    folks = std::min(folks, (int)folkRgb.size());
    // 宗教（ない版のファイルもある）
    if (a->count("ft_name") && a->count("fh_at")) {
#define COL(x) x = col(#x)
        COL(ft_name); COL(ft_by); COL(ft_up); COL(ft_kind); COL(ft_y); COL(ft_dead); COL(ft_cell); COL(ft_folk); COL(ft_pop); COL(sf_y); COL(sf_faith);
#undef COL
        rgb("ft_rgb", faithRgb);
        faiths = std::min(rows["ft_"], (int)faithRgb.size());
        fh_at = (*a)["fh_at"].as<uint32_t>(); fh_cell = (*a)["fh_cell"].as<uint16_t>(); fh_faith = (*a)["fh_faith"].as<uint16_t>();
        faithSteps = (int)(*a)["fh_at"].n - 1;
        if (!good || (faithSteps > 0 && fh_at[faithSteps] > std::min((*a)["fh_cell"].n, (*a)["fh_faith"].n))) faiths = faithSteps = 0;
        else index(sfAt, "sf_state", "sf_", count);
        for (int i = 0; i < rows["sf_"]; i++) if (sf_faith[i] < 0 || sf_faith[i] >= faiths) { sfAt.clear(); break; }
    }
    auto words = [&](const char* k, std::vector<std::string>& o) { for (auto& x : js[k].arr) o.push_back(x.s()); };
    words("families", family); words("forms", forms); words("titles", titles); words("queens", queens); words("stance", stance); words("goals", goals); words("pacts", pacts); words("hows", hows); words("exits", exits); words("says", says); words("kinds", kinds); words("creeds", creeds);
    if (js["people"].type == Json::Str) people = js["people"].s();
    for (auto& x : js["tongues"].arr) tongue.push_back({x["name"].s(), x["words"].s(), x["seat"].s(), (int)x["family"].n(), (int)x["up"].n(-1), x["age"].f(), x["speakers"].n()});
    for (auto& r : js["world"].arr) { std::array<float, 6> v{}; for (int i = 0; i < 6; i++) v[i] = r[i].f(); world.push_back(v); }
    static const std::map<std::string, Kind> look = {
        {"建国", {"★", 0xff6ed8ff, 0}}, {"滅亡", {"✕", 0xff8f9bb0, 0}}, {"滅ぼす", {"✕", 0xff5e7ff0, 0}}, {"崩壊", {"✹", 0xff5e7ff0, 0}}, {"分割相続", {"✹", 0xff6ed8ff, 0}}, {"独立", {"★", 0xff9be08c, 0}}, {"独立戦", {"★", 0xff9be08c, 0}}, {"離反", {"✹", 0xff5e9cf0, 0}}, {"離脱", {"✹", 0xff9be08c, 0}}, {"遷都", {"▲", 0xffe0d0a0, 0}}, {"併合", {"●", 0xff6ed8ff, 0}},
        {"統一", {"★", 0xff6ed8ff, 0}}, {"内乱終結", {"●", 0xffc8d2e0, 0}}, {"鎮圧", {"●", 0xff5e9cf0, 0}}, {"称帝", {"♛", 0xff6ed8ff, 0}}, {"政体", {"♜", 0xffe0d0a0, 0}}, {"共和制", {"♜", 0xffe8c890, 0}}, {"改名", {"✎", 0xffe0d0a0, 0}}, {"議会", {"♜", 0xffe8c890, 0}},
        {"即位", {"♔", 0xffc8d2e0, 1}}, {"幼君", {"♔", 0xffc8d2e0, 1}}, {"女王", {"♕", 0xffe6b8f0, 1}}, {"王朝交代", {"♛", 0xff5e9cf0, 1}}, {"断絶", {"♔", 0xff8f9bb0, 1}}, {"暗殺", {"♔", 0xff5e7ff0, 1}}, {"戦死", {"♔", 0xff5e7ff0, 1}}, {"継承法", {"♔", 0xffe0d0a0, 1}}, {"継承戦争", {"⚔", 0xff5e9cf0, 1}}, {"合同", {"♛", 0xffe6b8f0, 1}},
        {"宣戦", {"⚔", 0xff5e7ff0, 2}}, {"参戦", {"⚔", 0xff8f9bb0, 2}}, {"正当化", {"✎", 0xff5e9cf0, 2}}, {"断念", {"●", 0xff8f9bb0, 2}}, {"講和", {"⚐", 0xff9be08c, 2}}, {"白紙", {"⚐", 0xffc8d2e0, 2}}, {"首都陥落", {"✹", 0xff5e7ff0, 2}}, {"同盟", {"●", 0xff9be08c, 2}}, {"朝貢", {"●", 0xff6ed8ff, 2}}, {"属国", {"●", 0xff6ed8ff, 2}}, {"連合", {"⚔", 0xffe6b8f0, 2}},
        {"大移動", {"➤", 0xfff0b464, 3}}, {"侵入", {"➤", 0xfff0b464, 3}}, {"民族分岐", {"↔", 0xfff0b464, 3}}, {"言語消滅", {"✕", 0xfff0b464, 3}}, {"宮廷語", {"✎", 0xfff0b464, 3}}, {"地名", {"✎", 0xfff0b464, 3}},
        {"破綻", {"▼", 0xff5e9cf0, 4}}, {"飢饉", {"▼", 0xff5e9cf0, 4}}, {"疫病", {"☠", 0xff9be08c, 4}}, {"冷害", {"❄", 0xffffc18f, 4}}, {"技術", {"✦", 0xff6ed8ff, 4}}, {"磁気嵐", {"✺", 0xffa090ff, 4}}, {"客星", {"★", 0xffffe8c8, 4}},
        {"開教", {"◎", 0xffe6b8f0, 5}}, {"国教", {"◎", 0xffc8d2e0, 5}}, {"分派", {"◎", 0xfff0b464, 5}}};
    for (auto& k : kinds) { auto i = look.find(k); style.push_back(i == look.end() ? Kind{"●", 0xffc8d2e0, 0} : i->second); }
    for (int i = 0; i < events; i++) if (ev_kind[i] < 0 || ev_kind[i] >= (int)std::min(kinds.size(), says.size())) events = i;
    level.assign(events, 0);                                              // 時代ごとに、大きいものから選ぶ（人口の多い時代に偏らないように）
    static const char* small[] = {"離脱", "離反", "白紙", "参戦", "同盟", "朝貢", "属国", "宣戦", "正当化", "断念", "独立戦", "即位", "幼君", "鎮圧", "継承法", "内乱終結", "宮廷語", "議会", "断絶", "磁気嵐", "客星"};       // 左下の一覧にはのせない
    std::vector<char> minor;
    for (auto& k : kinds) minor.push_back(std::any_of(std::begin(small), std::end(small), [&](const char* s) { return k == s; }));
    auto pick = [&](int span, int most, int each, uint8_t v) {
        for (int i = 0; i < events;) {
            std::vector<int> o; int t = ev_y[i] / span;
            for (; i < events && ev_y[i] / span == t; i++) o.push_back(i);
            std::stable_sort(o.begin(), o.end(), [&](int x, int y) { return ev_size[x] > ev_size[y]; });
            std::map<int, int> n; int k = 0;                              // 同じ国の出来事ばかりにしない
            for (int e : o) { if (k >= most) break; if (v > 1 && minor[ev_kind[e]]) continue; if ((ev_a[e] && n[ev_a[e]] >= each) || (ev_b[e] && n[ev_b[e]] >= each)) continue; n[ev_a[e]]++; n[ev_b[e]]++; level[e] = std::max(level[e], v); k++; }
        }
    };
    pick(20, 24, 4, 1); pick(50, 6, 1, 2);
    for (int i = 0; i < events; i++) if (auto& k = kinds[ev_kind[i]]; k == "磁気嵐" || k == "客星") level[i] = 1;      // 数百年に1度の空の記録は、年表にいつも出す
    return ready = true;
}

int Story::rulerAt(int u, int y) const {
    Span s = rulers(u);
    int r = -1;
    for (int i = s.a; i < s.b; i++) if (rg_from[i] <= y && (rg_to[i] < 0 || y <= rg_to[i])) r = i;
    return r;
}
std::string Story::full(int u, int y) const {
    int k = nameRow(u, y), f = formAt(u, y);
    return k < 0 ? "" : std::string(text(nm_text[k])) + (f < (int)forms.size() ? forms[f] : "");
}
std::string Story::title(int r, int form) const {
    if (r < 0) return "";
    int f = form < 0 ? rg_form[r] : form;
    auto& t = rg_sex[r] ? queens : titles;
    return f >= 0 && f < (int)t.size() ? t[f] : "君主";
}
std::string Story::say(int e) const {
    std::string s = says[ev_kind[e]], o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '{' && i + 2 < s.size() && s[i + 2] == '}') {
            char c = s[i + 1];
            o += c == 'A' ? full(ev_a[e], ev_y[e]) : c == 'B' ? full(ev_b[e], ev_y[e]) : c == 'C' ? std::string(text(ev_c[e])) : manText(ev_n[e]);
            i += 2;
        } else o += s[i];
    }
    return o;
}
std::string Story::ago(int y) const { int n = start - y; return n <= 0 ? "現在" : fmt("%d年前", n); }
