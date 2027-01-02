#include "story.h"
#include <algorithm>
#include <cstring>
#include <set>

namespace atlas {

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
    count = rows["st_"]; events = rows["ev_"]; wars = rows["wr_"]; folks = rows["fk_"]; reigns = rows["rg_"];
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
    // 月と、家臣・軍・会戦・州（ない版のファイルもある）
    auto opt = [&](std::initializer_list<std::pair<const int32_t**, const char*>> q) { bool all = true; for (auto& x : q) all = all && a->count(x.second); for (auto& x : q) *x.first = all ? col(x.second) : nullptr; return all; };
    auto small = [&](const char* k) { return a->count(k) ? (*a)[k].as<uint16_t>() : nullptr; };
#define O(x) {&x, #x}
    months = opt({O(ev_mon), O(rg_fm), O(rg_tm), O(wr_fm), O(wr_tm), O(wr_na), O(wr_nd), O(pc_fm), O(pc_tm)});
    pn_cell = nullptr; pn_rate = nullptr; pastSteps = pastCells = 0;
    if (a->count("pn_rate") && a->count("pn_cell") && (*a)["pn_cell"].n && (*a)["pn_rate"].n % (*a)["pn_cell"].n == 0) { pn_cell = (*a)["pn_cell"].as<uint16_t>(); pn_rate = (*a)["pn_rate"].as<uint8_t>(); pastCells = (int)(*a)["pn_cell"].n; pastSteps = (int)((*a)["pn_rate"].n / pastCells); }
    opt({O(sr_area)}); opt({O(sr_road)}); opt({O(ft_pope)}); opt({O(rg_yomi)}); opt({O(rt_yomi)});
    if (opt({O(rt_state), O(rt_role), O(rt_from), O(rt_to), O(rt_birth), O(rt_name), O(rt_house), O(rt_gen), O(rt_folk), O(rt_lead), O(rt_att), O(rt_def), O(rt_cun), O(rt_adm), O(rt_dip), O(rt_amb), O(rt_loy), O(rt_exit), O(rt_king), O(rt_prev)})) { men = rows["rt_"]; index(rtAt, "rt_state", "rt_", count); }
    if (opt({O(hs_war), O(hs_state), O(hs_side), O(hs_from), O(hs_to)}) && opt({O(ar_t), O(ar_host), O(ar_cell), O(ar_men), O(ar_mode), O(ar_gen), O(ar_king)})) {
        hosts = rows["hs_"]; tracks = rows["ar_"];
        hsIn.resize(wars + 1);
        for (int i = 0; i < hosts; i++) if (hs_war[i] >= 0 && hs_war[i] < wars) hsIn[hs_war[i] + 1].push_back(i);
        arAt.assign(hosts + 2, 0); arRow.resize(tracks);                    // 軍ごとに、時刻の順
        for (int i = 0; i < tracks; i++) if (ar_host[i] >= 0 && ar_host[i] < hosts) arAt[ar_host[i] + 1]++;
        int sum = 0;
        for (int& v : arAt) { int n = v; v = sum; sum += n; }
        std::vector<int> put(arAt.begin(), arAt.end());
        for (int i = 0; i < tracks; i++) if (ar_host[i] >= 0 && ar_host[i] < hosts) arRow[put[ar_host[i] + 1]++] = i;
    }
    if (opt({O(bt_war), O(bt_t), O(bt_cell), O(bt_name), O(bt_kind), O(bt_sky), O(bt_land), O(bt_a), O(bt_b), O(bt_na), O(bt_nb), O(bt_la), O(bt_lb), O(bt_ga), O(bt_gb), O(bt_ka), O(bt_kb), O(bt_win), O(bt_da), O(bt_db), O(bt_turn), O(bt_ca), O(bt_cb), O(bt_oa), O(bt_ob), O(bt_calm),
             {&bt_step[0], "bt_p0"}, {&bt_step[1], "bt_q0"}, {&bt_step[2], "bt_p1"}, {&bt_step[3], "bt_q1"}, {&bt_step[4], "bt_p2"}, {&bt_step[5], "bt_q2"}, {&bt_step[6], "bt_p3"}, {&bt_step[7], "bt_q3"}, {&bt_step[8], "bt_p4"}, {&bt_step[9], "bt_q4"}, {&bt_step[10], "bt_p5"}, {&bt_step[11], "bt_q5"}, {&bt_step[12], "bt_p6"}, {&bt_step[13], "bt_q6"}, {&bt_step[14], "bt_p7"}, {&bt_step[15], "bt_q7"}})) {
        battles = rows["bt_"];
        btOf.resize(count + 1); both(btOf, bt_a, bt_b, battles);
        btIn.resize(wars + 1);
        for (int i = 0; i < battles; i++) if (bt_war[i] >= 0 && bt_war[i] < wars) btIn[bt_war[i] + 1].push_back(i);
    }
    if (a->count("gd_at") && a->count("gd_cell") && a->count("gd_men")) {
        gd_at = (*a)["gd_at"].as<uint32_t>(); gd_cell = small("gd_cell"); gd_men = small("gd_men"); guardSteps = (int)(*a)["gd_at"].n - 1;
        if (guardSteps > 0 && gd_at[guardSteps] > std::min((*a)["gd_cell"].n, (*a)["gd_men"].n)) guardSteps = 0;
    }
    if (a->count("oc_at") && a->count("oc_cell") && a->count("oc_state") && opt({O(oc_t)})) {
        oc_at = (*a)["oc_at"].as<uint32_t>(); oc_cell = small("oc_cell"); oc_state = small("oc_state");
        heldRows = (int)std::min({(*a)["oc_t"].n, (*a)["oc_cell"].n, (*a)["oc_state"].n});
    }
    if (a->count("ul_at") && a->count("ul_cell") && a->count("ul_unit") && opt({O(un_state), O(un_was), O(un_from), O(un_to), O(un_cell), O(un_law), O(un_parl), O(un_army), O(un_name)})) {
        ul_at = (*a)["ul_at"].as<uint32_t>(); ul_cell = small("ul_cell"); ul_unit = small("ul_unit"); unitSteps = (int)(*a)["ul_at"].n - 1; units = rows["un_"];
        if (unitSteps > 0 && ul_at[unitSteps] > std::min((*a)["ul_cell"].n, (*a)["ul_unit"].n)) unitSteps = 0;
        unOf.resize(count + 1);
        for (int i = 0; i < units; i++) if (un_state[i] > 0 && un_state[i] <= count) unOf[un_state[i]].push_back(i);
    }
    if (a->count("pl_temp") && a->count("pl_rain") && a->count("pl_sea") && a->count("pl_res") && a->count("pl_reap") && (*a)["pl_temp"].n >= spot.size() * 12 && (*a)["pl_rain"].n >= spot.size() * 12 && std::min({(*a)["pl_sea"].n, (*a)["pl_res"].n, (*a)["pl_reap"].n}) >= spot.size()) {
        pl_temp = (*a)["pl_temp"].as<int16_t>(); pl_rain = small("pl_rain"); pl_sea = small("pl_sea"); pl_res = (*a)["pl_res"].as<uint8_t>(); pl_reap = (*a)["pl_reap"].as<uint8_t>();
    }
    if (a->count("rd_at") && a->count("rd_edge") && a->count("rd_level") && a->count("rl_at") && a->count("rl_pos") && a->count("re_a") && a->count("re_b") && (*a)["rd_at"].n > 1 && (*a)["rl_at"].n > 1) {
        rd_at = (*a)["rd_at"].as<uint32_t>(); rl_at = (*a)["rl_at"].as<uint32_t>(); rd_edge = small("rd_edge"); re_a = small("re_a"); re_b = small("re_b"); rd_level = (*a)["rd_level"].as<uint8_t>(); rl_pos = (*a)["rl_pos"].as<int16_t>();
        roads = (int)(*a)["rl_at"].n - 1; roadYears = (int)(*a)["rd_at"].n - 1;
        if (rd_at[roadYears] > std::min((*a)["rd_edge"].n, (*a)["rd_level"].n) || (size_t)rl_at[roads] * 3 > (*a)["rl_pos"].n || (size_t)roads > std::min((*a)["re_a"].n, (*a)["re_b"].n)) roads = roadYears = 0;
    }
    if (opt({O(ps_faith), O(ps_from), O(ps_to), O(ps_cell), O(ps_kind)})) seats = rows["ps_"];
#undef O
    for (int u = 1; u <= count; u++) { Span s = names(u); for (int i = s.a; i < s.b; i++) { auto& v = sameName[nm_text[i]]; if (v.empty() || v.back() != u) v.push_back(u); } }
    for (auto& x : sameName) std::stable_sort(x.second.begin(), x.second.end(), [&](int p, int q) { return st_born[p - 1] < st_born[q - 1]; });
    auto words = [&](const char* k, std::vector<std::string>& o) { for (auto& x : js[k].arr) o.push_back(x.s()); };
    words("families", family); words("forms", forms); words("titles", titles); words("queens", queens); words("stance", stance); words("goals", goals); words("pacts", pacts); words("hows", hows); words("exits", exits); words("says", says); words("kinds", kinds); words("creeds", creeds);
    words("roles", roles); words("leaves", leaves); words("modes", modes); words("battles", battleKinds); words("skies", skies); words("lands", lands); words("goods", goods);
    crowned = js["seats"].n() > 0;
    if (js["people"].type == Json::Str) people = js["people"].s();
    for (auto& x : js["tongues"].arr) tongue.push_back({x["name"].s(), x["words"].s(), x["seat"].s(), (int)x["family"].n(), (int)x["up"].n(-1), x["age"].f(), x["speakers"].n()});
    for (auto& r : js["world"].arr) { std::array<float, 6> v{}; for (int i = 0; i < 6; i++) v[i] = r[i].f(); world.push_back(v); }
    static const std::map<std::string, Kind> look = {
        {"建国", {"★", 0xff6ed8ff, 0}}, {"滅亡", {"✕", 0xff8f9bb0, 0}}, {"滅ぼす", {"✕", 0xff5e7ff0, 0}}, {"崩壊", {"✹", 0xff5e7ff0, 0}}, {"分割相続", {"✹", 0xff6ed8ff, 0}}, {"独立", {"★", 0xff9be08c, 0}}, {"独立戦", {"★", 0xff9be08c, 0}}, {"離反", {"✹", 0xff5e9cf0, 0}}, {"離脱", {"✹", 0xff9be08c, 0}}, {"遷都", {"▲", 0xffe0d0a0, 0}}, {"併合", {"●", 0xff6ed8ff, 0}},
        {"統一", {"★", 0xff6ed8ff, 0}}, {"内乱終結", {"●", 0xffc8d2e0, 0}}, {"鎮圧", {"●", 0xff5e9cf0, 0}}, {"称帝", {"♛", 0xff6ed8ff, 0}}, {"政体", {"♜", 0xffe0d0a0, 0}}, {"共和制", {"♜", 0xffe8c890, 0}}, {"改名", {"✎", 0xffe0d0a0, 0}}, {"議会", {"♜", 0xffe8c890, 0}},
        {"即位", {"♔", 0xffc8d2e0, 1}}, {"幼君", {"♔", 0xffc8d2e0, 1}}, {"女王", {"♕", 0xffe6b8f0, 1}}, {"王朝交代", {"♛", 0xff5e9cf0, 1}}, {"断絶", {"♔", 0xff8f9bb0, 1}}, {"暗殺", {"♔", 0xff5e7ff0, 1}}, {"戦死", {"♔", 0xff5e7ff0, 1}}, {"継承法", {"♔", 0xffe0d0a0, 1}}, {"継承戦争", {"⚔", 0xff5e9cf0, 1}}, {"合同", {"♛", 0xffe6b8f0, 1}},
        {"宣戦", {"⚔", 0xff5e7ff0, 2}}, {"参戦", {"⚔", 0xff8f9bb0, 2}}, {"正当化", {"✎", 0xff5e9cf0, 2}}, {"断念", {"●", 0xff8f9bb0, 2}}, {"講和", {"⚐", 0xff9be08c, 2}}, {"白紙", {"⚐", 0xffc8d2e0, 2}}, {"首都陥落", {"✹", 0xff5e7ff0, 2}}, {"同盟", {"●", 0xff9be08c, 2}}, {"朝貢", {"●", 0xff6ed8ff, 2}}, {"属国", {"●", 0xff6ed8ff, 2}}, {"連合", {"⚔", 0xffe6b8f0, 2}},
        {"会戦", {"⚔", 0xff6ed8ff, 2}}, {"引き分け", {"⚔", 0xffc8d2e0, 2}}, {"寝返り", {"↔", 0xff5e7ff0, 2}}, {"占領", {"✹", 0xff5e9cf0, 2}}, {"降伏", {"⚐", 0xff5e7ff0, 2}}, {"捕虜の帰国", {"⚐", 0xff9be08c, 2}}, {"捕虜の奴隷化", {"▼", 0xff5e7ff0, 2}}, {"仲裁", {"⚐", 0xffe6b8f0, 5}},
        {"封土", {"♜", 0xff6ed8ff, 0}}, {"街道", {"≡", 0xffe0d0a0, 0}}, {"連合王国", {"♛", 0xffe6b8f0, 0}}, {"連邦", {"★", 0xffe8c890, 0}}, {"加盟", {"●", 0xffe8c890, 0}}, {"脱退", {"✹", 0xff5e9cf0, 0}},
        {"教皇", {"◎", 0xffffffff, 5}}, {"寄進", {"◎", 0xff6ed8ff, 5}}, {"戴冠", {"♛", 0xffffffff, 5}}, {"不承認", {"♔", 0xff5e9cf0, 5}}, {"破門", {"✕", 0xff5e7ff0, 5}}, {"聖戦の呼びかけ", {"⚔", 0xffffffff, 5}}, {"対立教皇", {"◎", 0xff5e7ff0, 5}}, {"教皇の合一", {"◎", 0xff9be08c, 5}},
        {"大移動", {"➤", 0xfff0b464, 3}}, {"侵入", {"➤", 0xfff0b464, 3}}, {"民族分岐", {"↔", 0xfff0b464, 3}}, {"言語消滅", {"✕", 0xfff0b464, 3}}, {"宮廷語", {"✎", 0xfff0b464, 3}}, {"地名", {"✎", 0xfff0b464, 3}},
        {"破綻", {"▼", 0xff5e9cf0, 4}}, {"飢饉", {"▼", 0xff5e9cf0, 4}}, {"疫病", {"☠", 0xff9be08c, 4}}, {"冷害", {"❄", 0xffffc18f, 4}}, {"技術", {"✦", 0xff6ed8ff, 4}}, {"地震", {"✹", 0xff6ec0ff, 4}}, {"磁気嵐", {"✺", 0xffa090ff, 4}}, {"客星", {"★", 0xffffe8c8, 4}},
        {"開教", {"◎", 0xffe6b8f0, 5}}, {"国教", {"◎", 0xffc8d2e0, 5}}, {"分派", {"◎", 0xfff0b464, 5}}};
    for (auto& k : kinds) { auto i = look.find(k); style.push_back(i == look.end() ? Kind{"●", 0xffc8d2e0, 0} : i->second); }
    for (int i = 0; i < events; i++) if (ev_kind[i] < 0 || ev_kind[i] >= (int)std::min(kinds.size(), says.size())) events = i;
    level.assign(events, 0);                                              // 時代ごとに、大きいものから選ぶ（人口の多い時代に偏らないように）
    static const char* quiet[] = {"離脱", "離反", "白紙", "参戦", "同盟", "朝貢", "属国", "宣戦", "正当化", "断念", "独立戦", "即位", "幼君", "鎮圧", "継承法", "内乱終結", "宮廷語", "議会", "断絶", "磁気嵐", "客星", "引き分け", "寝返り", "占領", "加盟", "封土", "不承認", "街道", "降伏", "捕虜の帰国", "捕虜の奴隷化"};       // 左下の一覧にはのせない
    std::vector<char> minor;
    for (auto& k : kinds) minor.push_back(std::any_of(std::begin(quiet), std::end(quiet), [&](const char* s) { return k == s; }));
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
std::string Story::seatName(const std::string& kind, const std::string& town) {
    static const std::map<std::string, std::string> word = {{"帝国", "帝都"}, {"王国", "王都"}, {"連合王国", "王都"}, {"公国", "公都"}, {"教国", "聖都"}, {"教皇領", "聖都"}};
    const auto i = word.find(kind);
    return town.empty() ? town : (i == word.end() ? "首都" : i->second) + town;
}
std::string Story::seat(int u, int y) const {
    const int c = capitalAt(u, y), f = formAt(u, y); std::string t = c < 0 ? "" : town(c, y);
    if (!crowned) for (const char* e : {"村", "町"}) if (const size_t n = strlen(e); t.size() >= 3 * n && !t.compare(t.size() - n, n, e)) { t.resize(t.size() - n); break; }      // 前の版のファイルは、都の名が「〇〇村」のこともある
    return seatName(f < (int)forms.size() ? forms[f] : "", t);
}
// 負けた側の損害の割合と、勝った側との比で分ける
const char* Story::battleGrade(int b, int side) const {
    if (bt_win[b] < 0) return "引き分け";
    const float la = bt_la[b] / std::fmax((float)bt_na[b], 1), lb = bt_lb[b] / std::fmax((float)bt_nb[b], 1), lost = bt_win[b] ? la : lb, paid = std::fmax(bt_win[b] ? lb : la, 0.001f);
    const int g = lost >= 0.30f && lost >= 6 * paid ? 3 : lost >= 0.20f && lost >= 3 * paid ? 2 : bt_calm[b] || lost < 1.8f * paid ? 0 : 1;
    static const char *W[] = {"辛勝", "勝利", "大勝", "圧勝"}, *L[] = {"惜敗", "敗北", "大敗", "壊滅"};
    return (bt_win[b] == side ? W : L)[g];
}
const char* Story::warGrade(int w, int side) const {
    const int s = wr_score[w], v = std::abs(s); if (v < 20) return "勝負なし";
    const int win = s > 0 ? 1 : 2, t = months ? wr_to[w] * 12 + wr_tm[w] - wr_from[w] * 12 - wr_fm[w] : (wr_to[w] - wr_from[w]) * 12;
    bool clean = v >= 100 && t <= 24;                                     // 圧勝は、勝った側が会戦に1度も負けず、2年以内に目的をはたしたとき
    if (clean) for (int b : battlesIn(w)) if (bt_win[b] >= 0 && sideIn(w, bt_win[b] ? bt_b[b] : bt_a[b]) == 3 - win) clean = false;
    const int g = clean ? 3 : v >= 70 ? 2 : v >= 40 ? 1 : 0;
    static const char *W[] = {"辛勝", "勝利", "大勝", "圧勝"}, *L[] = {"惜敗", "敗北", "大敗", "完敗"};
    return ((s > 0) == (side == 1) ? W : L)[g];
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
std::string Story::date(int t) const { int y = t >= 0 ? t / 12 : 0; return y >= start ? "現在" : months ? fmt("%d年前 %d月", start - y, t - y * 12 + 1) : ago(y); }
int Story::sideIn(int war, int u) const {
    if (war < 0 || war >= wars) return 0;
    if (wr_a[war] == u) return 1;
    if (wr_d[war] == u) return 2;
    for (int i : hostsIn(war)) if (hs_state[i] == u) return hs_side[i];
    return 0;
}
std::string Story::general(int g) const {
    if (g <= -2) { int r = -2 - g; return title(r) + " " + text(rg_name[r]); }
    return g >= 0 && g < men ? text(rt_name[g]) : "";
}
std::vector<int> Story::namesakes(int u) const {
    std::vector<int> o;
    Span s = names(u);
    for (int i = s.a; i < s.b; i++) if (auto q = sameName.find(nm_text[i]); q != sameName.end()) for (int v : q->second) if (std::find(o.begin(), o.end(), v) == o.end()) o.push_back(v);
    std::stable_sort(o.begin(), o.end(), [&](int p, int q) { return st_born[p - 1] < st_born[q - 1]; });
    return o;
}
int Story::warEvent(int w) const {
    if (w < 0 || w >= wars) return -1;
    for (int e : eventsOf(wr_a[w])) if (ev_y[e] == wr_from[w] && ev_a[e] == wr_a[w] && ev_b[e] == wr_d[w] && kinds[ev_kind[e]] == "宣戦") return e;
    return -1;
}
const std::vector<int>& Story::lords(int y) const {
    if (lordYear == y) return lordNow;
    lordYear = y; lordNow.assign(count + 1, 0);
    for (int u = 1; u <= count; u++) if (alive(u, y)) for (int p : pcOf[u]) if (pc_kind[p] && pc_a[p] == u && pc_from[p] <= y && (pc_to[p] < 0 || y < pc_to[p])) lordNow[u] = pc_b[p];
    return lordNow;
}
std::string Story::nature(int r) const {
    if (r < 0) return "";
    struct A { int v; const char *up, *low, *lowTe; } q[3] = {{rg_adm[r], "国を治める力に優れる", "国を治めるのは苦手", "国を治めるのは苦手だが、"}, {rg_mil[r], "戦いに強い", "戦いは苦手", "戦いは苦手だが、"}, {rg_dip[r], "外交が巧み", "外交は苦手", "外交は苦手だが、"}};
    int hi = 0, lo = 0;
    for (int i = 1; i < 3; i++) { if (q[i].v > q[hi].v) hi = i; if (q[i].v < q[lo].v) lo = i; }
    std::string o;
    if (q[hi].v >= 62) o = (q[lo].v <= 38 ? std::string(q[lo].lowTe) : "") + q[hi].up;
    else if (q[lo].v <= 38) o = q[lo].low;
    else o = "能力はどれも人並み";
    std::vector<std::string> t;
    if (rg_amb[r] >= 68) t.push_back("野心が強い"); else if (rg_amb[r] <= 32) t.push_back("争いを好まない");
    if (rg_tol[r] >= 68) t.push_back("異民族に寛容"); else if (rg_tol[r] <= 32) t.push_back("異民族に厳しい");
    if (rg_lux[r] >= 68) t.push_back("ぜいたくを好む"); else if (rg_lux[r] <= 32) t.push_back("質素な暮らしを好む");
    o += "。";
    for (size_t i = 0; i < t.size(); i++) o += t[i] + (i + 1 < t.size() ? "、" : "。");
    return o;
}
std::string Story::ago(int y) const { int n = start - y; return n <= 0 ? "現在" : fmt("%d年前", n); }

// 人名の語を、ほかの言語の語に置きかえて出す（台本の words）。「名・家名」の両方と、うしろの「二世」「朝」「氏」に対応する
// 文字の表は町の名と共用なので、書きかえずに新しい語を足し、君主、家臣、出来事の列だけを付けかえる
int Story::reword(const std::map<std::string, std::string>& words) {
    static const std::set<std::string> MAN = {"即位", "暗殺", "王朝交代", "革命", "称帝", "戦死", "幼君", "女王", "破門", "教皇", "不承認", "寄進", "戴冠", "仲裁"};      // {C} が人の名の出来事
    std::map<int, int> to;
    auto one = [&](const std::string& w) {
        if (auto i = words.find(w); i != words.end()) return i->second;
        static const char* END[] = {"朝", "氏", "家"}; static const char* NUM = "二三四五六七八九十";
        for (auto* e : END) if (size_t k = strlen(e); w.size() > k && w.compare(w.size() - k, k, e) == 0) if (auto i = words.find(w.substr(0, w.size() - k)); i != words.end()) return i->second + e;
        if (w.size() > 6 && w.compare(w.size() - 3, 3, "世") == 0) {
            size_t k = w.size() - 3; while (k >= 3 && strstr(NUM, w.substr(k - 3, 3).c_str())) k -= 3;
            if (auto i = words.find(w.substr(0, k)); k < w.size() - 3 && i != words.end()) return i->second + w.substr(k);
        }
        return w;
    };
    auto turn = [&](int id) {
        if (id < 0 || id >= (int)str.size()) return id;
        if (auto i = to.find(id); i != to.end()) return i->second;
        std::string s = str[id], o; size_t a = 0;
        if (size_t k = s.rfind(' '); k != std::string::npos) a = k + 1;                                     // 「太祖 名」
        if (size_t k = s.rfind("教の"); k != std::string::npos && k + 6 > a) a = k + 6;                     // 「〇〇教の名」
        o = s.substr(0, a);
        for (;;) { const size_t b = s.find("・", a); o += one(s.substr(a, b == std::string::npos ? b : b - a)); if (b == std::string::npos) break; o += "・"; a = b + strlen("・"); }
        int at = id;
        if (o != s) { other.push_back(o); at = (int)str.size(); str.push_back(other.back().c_str()); }
        return to[id] = at;
    };
    auto column = [&](const int32_t*& c, int n, auto&& on) { if (!c || !n) return; own.emplace_back(c, c + n); auto& v = own.back(); for (int i = 0; i < n; i++) if (on(i)) v[i] = turn(v[i]); c = v.data(); };
    auto all = [](int) { return true; };
    column(rg_name, reigns, all); column(rg_house, reigns, all); column(rt_name, men, all); column(rt_house, men, all);
    column(ev_c, events, [&](int i) { const int k = ev_kind[i]; return k >= 0 && k < (int)kinds.size() && MAN.count(kinds[k]) > 0; });
    return (int)other.size();
}
}  // namespace atlas
