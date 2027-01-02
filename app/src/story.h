// 国・君主・民族・言語の歴史（.planet の STOR のかたまり）を読み、年と国から引けるようにする
#pragma once
#include <deque>
#include <array>
#include <memory>
#include "planet.h"

namespace atlas {

class Story {
public:
    struct Tongue { std::string name, words, seat; int family = 0, up = -1; float age = 0; double speakers = 0; };
    struct Kind { const char* icon; uint32_t color; int group; };         // 出来事の印と種類（0 国家、1 君主、2 戦争・外交、3 民族・言語、4 社会、5 宗教）
    struct Span { int a = 0, b = 0; int size() const { return b - a; } };

    bool load(Planet& p);                                                 // 読めていれば true
    void clear() { *this = Story(); }
    bool ready = false;
    int start = 5000, end = 5000, count = 0;                              // 始まり（年前）、終わり（始まりからの年数）、国の数
    std::vector<Tongue> tongue;
    std::string people = "人";                                           // 民族の名の後ろに付ける語
    std::vector<std::string> family, forms, titles, queens, stance, goals, pacts, hows, exits, says, kinds, creeds;
    std::vector<uint32_t> folkRgb, familyRgb;
    std::vector<V3> spot;                                                 // マスごとの、町を置く場所
    std::vector<std::array<float, 6>> world;                              // 年、人口、最大都市、国、戦争、国家に属する人の割合

    // 列。行の意味は native/world/chronicle.cpp の pack
    const int32_t *st_born, *st_died, *st_parent, *st_killer, *st_folk, *st_top;
    const int32_t *nm_y, *nm_text, *nm_yomi, *nm_mean, *fm_y, *fm_form, *cp_y, *cp_cell;
    const int32_t *tw_y, *tw_text, *tw_yomi, *tw_mean, *tw_how;
    const int32_t *rg_state, *rg_from, *rg_to, *rg_name, *rg_house, *rg_age, *rg_sex, *rg_adm, *rg_mil, *rg_dip, *rg_amb, *rg_tol, *rg_lux, *rg_how, *rg_exit, *rg_gen, *rg_form, *rg_folk;
    const int32_t *sr_y, *sr_n, *sr_pop, *sr_gold, *sr_rev, *sr_men, *sr_leg, *sr_unrest, *sr_stance, *sr_rul, *sr_foreign, *sr_out, *sr_land, *sr_trade, *sr_mine, *sr_pay, *sr_army;
    const int32_t *ev_y, *ev_kind, *ev_a, *ev_b, *ev_cell, *ev_c, *ev_n, *ev_size, *ev_why = nullptr, *ev_luck = nullptr;       // 理由の列は、ない版のファイルもある
    const int32_t *wr_a, *wr_d, *wr_from, *wr_to, *wr_goal, *wr_score, *wr_parts, *pc_kind, *pc_a, *pc_b, *pc_from, *pc_to;
    const int32_t *fk_name, *fk_mean, *fk_tongue, *fk_born, *fk_dead, *fk_pop;
    const uint32_t* fc_at; const uint16_t *fc_cell, *fc_folk;
    const int32_t *ft_name, *ft_by, *ft_up, *ft_kind, *ft_y, *ft_dead, *ft_cell, *ft_folk, *ft_pop, *sf_y, *sf_faith;       // 宗教と国教
    const uint32_t* fh_at; const uint16_t *fh_cell, *fh_faith;
    int faiths = 0, faithSteps = 0;                                       // 0番は「土地の信仰」
    std::vector<uint32_t> faithRgb;
    int events = 0, wars = 0, folks = 0, folkSteps = 0;
    // ここから下は、ない版のファイルもある（ないときは nullptr と 0）。時刻 t は、始まりからの月数
    const int32_t *ev_mon = nullptr, *rg_fm = nullptr, *rg_tm = nullptr, *wr_fm = nullptr, *wr_tm = nullptr, *wr_na = nullptr, *wr_nd = nullptr, *pc_fm = nullptr, *pc_tm = nullptr, *sr_area = nullptr, *rg_yomi = nullptr, *rt_yomi = nullptr;
    const uint16_t* pn_cell = nullptr; const uint8_t* pn_rate = nullptr; int pastSteps = 0, pastCells = 0;      // 50年ごとの、マスの人口（最後の年との比）
    const int32_t *rt_state = nullptr, *rt_role, *rt_from, *rt_to, *rt_birth, *rt_name, *rt_house, *rt_gen, *rt_folk, *rt_lead, *rt_att, *rt_def, *rt_cun, *rt_adm, *rt_dip, *rt_amb, *rt_loy, *rt_exit, *rt_king, *rt_prev;      // 家臣
    const int32_t* sr_road = nullptr;                                     // 国の中の街道の長さ km
    const uint32_t *rd_at = nullptr, *rl_at = nullptr; const uint16_t *rd_edge = nullptr, *re_a = nullptr, *re_b = nullptr; const uint8_t* rd_level = nullptr; const int16_t* rl_pos = nullptr;      // 街道: 1年ごとの変化（区間、段階 0 なし 1 荒れた道 2 街道）と、区間の両端の領域、区間ごとの点の並び
    int roads = 0, roadYears = 0;                                         // 区間の数、変化の記録の年数
    const int32_t *hs_war = nullptr, *hs_state, *hs_side, *hs_from, *hs_to, *ar_t = nullptr, *ar_host, *ar_cell, *ar_men, *ar_mode, *ar_gen, *ar_king;      // 軍と、その動き
    const int32_t *bt_war = nullptr, *bt_t, *bt_cell, *bt_name, *bt_kind, *bt_sky, *bt_land, *bt_a, *bt_b, *bt_na, *bt_nb, *bt_la, *bt_lb, *bt_ga, *bt_gb, *bt_ka, *bt_kb, *bt_win, *bt_da, *bt_db, *bt_turn, *bt_ca, *bt_cb, *bt_oa, *bt_ob, *bt_calm;      // 会戦
    const int32_t* bt_step[16] = {};                                      // 段階ごとの、両軍の残りの兵（%）。攻めた側、受けた側の順に8段階。-1 = その前に終わった
    const uint32_t *gd_at = nullptr, *oc_at = nullptr, *ul_at = nullptr;
    const uint16_t *gd_cell = nullptr, *gd_men = nullptr, *oc_cell = nullptr, *oc_state = nullptr, *ul_cell = nullptr, *ul_unit = nullptr;
    const int32_t *oc_t = nullptr, *un_state = nullptr, *un_was, *un_from, *un_to, *un_cell, *un_law, *un_parl, *un_army, *un_name;      // 州
    const int32_t *ps_faith = nullptr, *ps_from, *ps_to, *ps_cell, *ps_kind, *ft_pope = nullptr;                                       // 教皇の座
    const int16_t* pl_temp = nullptr; const uint16_t *pl_rain = nullptr, *pl_sea = nullptr; const uint8_t *pl_res = nullptr, *pl_reap = nullptr;      // マスごとの、月の気温（0.1℃）と雨（mm）、海までの距離（km）、採れるもの、収穫の月
    int men = 0, reigns = 0, hosts = 0, tracks = 0, battles = 0, guardSteps = 0, heldRows = 0, units = 0, unitSteps = 0, seats = 0;
    bool crowned = false;                                                 // 都になった町の名から「村」などを取ってあるか
    bool months = false;                                                  // 月の記録があるか
    std::vector<std::string> roles, leaves, modes, battleKinds, skies, lands, goods;
    std::vector<uint8_t> level;                                           // 出来事の大きさ。2: とくに大きい（50年に6件）、1: 大きい（20年に24件）、0: そのほか

    int reword(const std::map<std::string, std::string>& words);      // 人名の語を置きかえる。戻り値: 置きかえた名の数
    const char* text(int i) const { return i >= 0 && i < (int)str.size() ? str[i] : ""; }
    Span names(int u) const { return of(nmAt, u); }
    Span formsOf(int u) const { return of(fmAt, u); }
    Span capitals(int u) const { return of(cpAt, u); }
    Span rulers(int u) const { return of(rgAt, u); }
    Span series(int u) const { return of(srAt, u); }
    const std::vector<int>& eventsOf(int u) const { return list(evOf, u); }
    const std::vector<int>& warsOf(int u) const { return list(wrOf, u); }
    const std::vector<int>& pactsOf(int u) const { return list(pcOf, u); }
    const std::vector<int>& battlesOf(int u) const { return list(btOf, u); }
    const std::vector<int>& battlesIn(int war) const { return list(btIn, war + 1); }
    const std::vector<int>& hostsIn(int war) const { return list(hsIn, war + 1); }
    const std::vector<int>& unitsOf(int u) const { return list(unOf, u); }
    Span courtiers(int u) const { return of(rtAt, u); }
    int sideIn(int war, int u) const;                                     // その戦争での国 u の側。1 攻めた側、2 守った側、0 分からない
    Span track(int host) const { return of(arAt, host + 1); }              // arRow の範囲
    int trackRow(int i) const { return arRow[i]; }
    std::vector<int> namesakes(int u) const;                              // 同じ名を使ったことのある国。古い順
    int warEvent(int war) const;                                          // その戦争の、宣戦の出来事。なければ -1
    const std::vector<int>& lords(int y) const;                           // 国ごとの、従っている相手（0=なし）
    std::string general(int g) const;                                     // 会戦と軍の記録の、率いた人。g: 家臣の行、-2-行 なら君主
    std::string nature(int rg) const;                                     // 君主の人柄を、短い文で
    double area(int k) const { return sr_area ? sr_area[k] : sr_n[k] * 12450.0; }      // 国の記録の行 k の面積 km2
    int nameRow(int u, int y) const { return last(names(u), nm_y, y); }
    int formAt(int u, int y) const { int k = last(formsOf(u), fm_y, y); return k < 0 ? 0 : fm_form[k]; }
    int capitalAt(int u, int y) const { int k = last(capitals(u), cp_y, y); return k < 0 ? -1 : cp_cell[k]; }
    int faithAt(int u, int y) const { Span s = of(sfAt, u); int k = last(s, sf_y, y); return k < 0 || sf_y[k] > y ? 0 : sf_faith[k]; }      // 国教。0 = なし
    int seriesAt(int u, int y) const { return last(series(u), sr_y, y); }
    int rulerAt(int u, int y) const;
    int townRow(int cell, int y) const { return cell < 0 || cell + 1 >= (int)twAt.size() ? -1 : last({twAt[cell], twAt[cell + 1]}, tw_y, y); }
    int townFirst(int cell) const { return cell < 0 || cell + 1 >= (int)twAt.size() ? 0 : twAt[cell]; }
    const char* town(int cell, int y) const { int k = townRow(cell, y); return k < 0 ? "" : text(tw_text[k]); }
    bool alive(int u, int y) const { return u > 0 && u <= count && st_born[u - 1] <= y && (st_died[u - 1] < 0 || y < st_died[u - 1]); }
    std::string full(int u, int y) const;                                 // 〇〇王国
    std::string seat(int u, int y) const;                                 // 都の呼び名。王都〇〇、帝都〇〇…
    static std::string seatName(const std::string& kind, const std::string& town);      // kind: 国の種類（王国、帝国…）
    const char* battleGrade(int b, int side) const;                       // 会戦の勝ち負けの大きさ。side: 0 bt_a の側、1 bt_b の側
    const char* warGrade(int w, int side) const;                          // 戦争の勝ち負けの大きさ。side: 1 攻めた側、2 守った側
    std::string title(int rg, int form = -1) const;                                      // 国王・女王・皇帝…
    std::string say(int ev) const;                                        // 出来事の文
    std::string ago(int y) const;                                         // 〇年前
    std::string date(int t) const;                                        // 〇年前 〇月
    std::string dateOf(int ev) const { return months ? date(ev_y[ev] * 12 + ev_mon[ev]) : ago(ev_y[ev]); }
    const Kind& kind(int ev) const { return style[ev_kind[ev]]; }

private:
    std::shared_ptr<Arrays> a;
    std::vector<const char*> str; std::deque<std::string> other; std::deque<std::vector<int32_t>> own;      // other, own: 訳した人名と、付けかえた列
    std::vector<int> nmAt, fmAt, cpAt, rgAt, srAt, twAt, sfAt, rtAt, arAt, arRow;
    std::vector<std::vector<int>> evOf, wrOf, pcOf, btOf, btIn, hsIn, unOf;
    std::map<int, std::vector<int>> sameName;                             // 名の番号 → 国
    mutable std::vector<int> lordNow; mutable int lordYear = -1;
    std::vector<Kind> style;
    static Span of(const std::vector<int>& at, int u) { return u > 0 && u + 1 < (int)at.size() ? Span{at[u], at[u + 1]} : Span{}; }
    static const std::vector<int>& list(const std::vector<std::vector<int>>& v, int u) { static const std::vector<int> none; return u > 0 && u < (int)v.size() ? v[u] : none; }
    static int last(Span s, const int32_t* y, int at);                    // at 年までの、最後の行。なければ最初の行
};
}  // namespace atlas
