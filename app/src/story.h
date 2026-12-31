// 国・君主・民族・言語の歴史（.planet の STOR のかたまり）を読み、年と国から引けるようにする
#pragma once
#include <array>
#include <memory>
#include "planet.h"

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

    // 列。行の意味は planet/chronicle.py の pack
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
    std::vector<uint8_t> level;                                           // 出来事の大きさ。2: とくに大きい（50年に6件）、1: 大きい（20年に24件）、0: そのほか

    const char* text(int i) const { return i >= 0 && i < (int)str.size() ? str[i] : ""; }
    Span names(int u) const { return of(nmAt, u); }
    Span formsOf(int u) const { return of(fmAt, u); }
    Span capitals(int u) const { return of(cpAt, u); }
    Span rulers(int u) const { return of(rgAt, u); }
    Span series(int u) const { return of(srAt, u); }
    const std::vector<int>& eventsOf(int u) const { return list(evOf, u); }
    const std::vector<int>& warsOf(int u) const { return list(wrOf, u); }
    const std::vector<int>& pactsOf(int u) const { return list(pcOf, u); }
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
    std::string title(int rg, int form = -1) const;                                      // 国王・女王・皇帝…
    std::string say(int ev) const;                                        // 出来事の文
    std::string ago(int y) const;                                         // 〇年前
    const Kind& kind(int ev) const { return style[ev_kind[ev]]; }

private:
    std::shared_ptr<Arrays> a;
    std::vector<const char*> str;
    std::vector<int> nmAt, fmAt, cpAt, rgAt, srAt, twAt, sfAt;
    std::vector<std::vector<int>> evOf, wrOf, pcOf;
    std::vector<Kind> style;
    static Span of(const std::vector<int>& at, int u) { return u > 0 && u + 1 < (int)at.size() ? Span{at[u], at[u + 1]} : Span{}; }
    static const std::vector<int>& list(const std::vector<std::vector<int>>& v, int u) { static const std::vector<int> none; return u > 0 && u < (int)v.size() ? v[u] : none; }
    static int last(Span s, const int32_t* y, int at);                    // at 年までの、最後の行。なければ最初の行
};
