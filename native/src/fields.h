// 国の歴史の状態のうち、配列と数の一覧。Python（planet/state.py の pack）と、名前、型、大きさをそろえる
//
// 配列を足すときは、ここに1行足す。見本の保存と読みこみ、答え合わせは、この表から自動で行われる。
// 大きさ: K = マス、S = 国の席、E = となり合うマスの組、N = 海ごしの組、FOLKS = 民族、CREEDS = 宗教、WARS = 戦争
#pragma once

// 大きさの決まった配列:  型、C++ の名前、Python の名前、形
#define FIELDS(F)                                    \
    /* 国（nations.py） */                              \
    F(int64_t, cell, "cell", K)                      \
    F(int64_t, nb, "nb", K, 6)                       \
    F(double, pos, "pos", K, 3)                      \
    F(double, farm, "farm", K)                       \
    F(float, crop, "crop", K)                        \
    F(bool, ok, "ok", K)                             \
    F(bool, steppe, "steppe", K)                     \
    F(double, walk, "walk", K)                       \
    F(double, rough, "rough", K)                     \
    F(float, def_, "def_", K)                        \
    F(double, wet, "wet", K)                         \
    F(bool, coast, "coast", K)                       \
    F(bool, river, "river", K)                       \
    F(bool, bigriver, "bigriver", K)                 \
    F(bool, port_, "port_", K)                       \
    F(double, cap0, "cap0", K)                       \
    F(float, area, "area", K)                        \
    F(int32_t, own, "own", K)                        \
    F(int32_t, occ, "occ", K)                        \
    F(int32_t, occw, "occw", K)                      \
    F(int32_t, since, "since", K)                    \
    F(int32_t, host, "host", K)                      \
    F(uint16_t, U, "U", K)                           \
    F(uint16_t, M, "M", K)                           \
    F(int32_t, EI, "EI", E)                          \
    F(int32_t, EJ, "EJ", E)                          \
    F(int32_t, SI, "SI", N)                          \
    F(int32_t, SJ, "SJ", N)                          \
    F(double, SD, "SD", N)                           \
    F(float, ease, "ease", 12, K)                    \
    F(bool, alive, "alive", S)                       \
    F(int64_t, uid, "uid", S)                        \
    F(int64_t, n, "n", S)                            \
    F(int64_t, cap, "cap", S)                        \
    F(int64_t, form, "form", S)                      \
    F(int64_t, rul, "rul", S)                        \
    F(int64_t, born, "born", S)                      \
    F(int64_t, hold, "hold", S)                      \
    F(int64_t, last_n, "last_n", S)                  \
    F(int64_t, top_n, "top_n", S)                    \
    F(double, leg, "leg", S)                         \
    F(double, unrest, "unrest", S)                   \
    F(bool, con, "con", S)                           \
    F(bool, atwar, "atwar", S)                       \
    F(bool, port, "port", S)                         \
    F(int64_t, civ, "civ", S)                        \
    F(double, hand, "hand", S)                       \
    F(int64_t, gain, "gain", S)                      \
    F(int64_t, loss, "loss", S)                      \
    F(double, Ub, "Ub", S)                           \
    F(double, wri, "wri", S)                         \
    F(double, bur, "bur", S)                         \
    F(double, rel, "rel", S)                         \
    F(double, law, "law", S)                         \
    F(double, pop_, "pop_", S)                       \
    F(double, reach, "reach", S)                     \
    F(int64_t, parent, "parent", S)                  \
    F(double, dist, "dist", K)                       \
    F(double, way, "way", K)                         \
    F(int64_t, made, "made", S)                      \
    F(uint8_t, chg, "chg", K)                        \
    F(int32_t, prev, "prev", K)                      \
    F(int64_t, held, "held", K)                      \
    F(int64_t, was, "was", K)                        \
    F(double, foreign, "foreign", S)                 \
    /* 経済 */                                         \
    F(float, eco_res, "eco.res", K, 7)               \
    F(bool, eco_T, "eco.T", K, 12)                   \
    F(double, eco_gain, "eco.gain", 12)              \
    F(int64_t, eco_found, "eco.found", 12, 2)        \
    F(double, eco_when, "eco.when", 12)              \
    F(float, eco_mil, "eco.mil", K)                  \
    F(double, eco_mult, "eco.mult", K)               \
    F(double, eco_capa, "eco.capa", K)               \
    F(float, eco_dmg, "eco.dmg", K)                  \
    F(double, eco_N, "eco.N", K)                     \
    F(double, eco_town, "eco.town", K)               \
    F(double, eco_gold, "eco.gold", S)               \
    F(double, eco_tau, "eco.tau", S)                 \
    F(double, eco_paid, "eco.paid", S)               \
    F(double, eco_fd, "eco.fd", S)                   \
    F(double, eco_elite, "eco.elite", S)             \
    F(double, eco_rev, "eco.rev", S)                 \
    F(double, eco_out, "eco.out", S)                 \
    F(double, eco_coin, "eco.coin", S)               \
    F(int64_t, eco_broke, "eco.broke", S)            \
    F(double, eco_land, "eco.land", S)               \
    F(double, eco_trade, "eco.trade", S)             \
    F(double, eco_mine, "eco.mine", S)               \
    F(double, eco_army, "eco.army", S)               \
    F(double, eco_pay, "eco.pay", S)                 \
    F(double, eco_has, "eco.has", S, 3)              \
    F(double, eco_B, "eco.B", K, 24)                 \
    F(double, eco_long, "eco.long", 24)              \
    F(float, eco_vary, "eco.vary", K)                \
    F(double, quake_rate, "quake.rate", K)           \
    F(double, quake_sum, "quake.sum", K)             \
    F(int8_t, quake_kind, "quake.kind", K)           \
    F(bool, eco_sick, "eco.sick", K)                 \
    F(float, eco_sus, "eco.sus", K)                  \
    F(double, eco_harvest, "eco.harvest", K)         \
    F(double, eco_x, "eco.x", K)                     \
    F(double, eco_ratio, "eco.ratio", K)             \
    F(double, eco_load, "eco.load", S)               \
    F(bool, eco_fresh, "eco.fresh", K)               \
    /* 民族 */                                         \
    F(int32_t, folk_E, "folk.E", K, 4)               \
    F(float, folk_X, "folk.X", K, 4)                 \
    F(int32_t, folk_tongue, "folk.tongue", FOLKS)    \
    F(int32_t, folk_up, "folk.up", FOLKS)            \
    F(int32_t, folk_born, "folk.born", FOLKS)        \
    F(float, folk_ident, "folk.ident", FOLKS)        \
    F(float, folk_prest, "folk.prest", FOLKS)        \
    F(int32_t, folk_dead, "folk.dead", FOLKS)        \
    F(bool, folk_rider, "folk.rider", FOLKS)         \
    F(int32_t, folk_root, "folk.root", FOLKS)        \
    F(int32_t, folk_dom, "folk.dom", K)              \
    F(int32_t, folk_was, "folk.was", K)              \
    F(int32_t, folk_wast, "folk.wast", K)            \
    F(float, folk_rep, "folk.rep", K)                \
    F(int64_t, folk_group, "folk.group", K)          \
    /* 家臣 */                                         \
    F(int64_t, court_id, "court.id", S, 9)           \
    F(float, court_ab, "court.ab", S, 9, 7)          \
    F(float, court_age, "court.age", S, 9)           \
    F(float, court_loy, "court.loy", S, 9)           \
    F(float, court_fame, "court.fame", S, 9)         \
    F(int64_t, court_house, "court.house", S, 9)     \
    F(int64_t, court_folk, "court.folk", S, 9)       \
    F(int64_t, court_seat, "court.seat", S, 9)       \
    F(bool, court_kin, "court.kin", S, 9)            \
    F(double, court_risk, "court.risk", S)           \
    F(int64_t, court_danger, "court.danger", S)      \
    F(double, court_arm, "court.arm", S)             \
    /* 君主 */                                         \
    F(float, rulers_age, "rulers.age", S)            \
    F(int64_t, rulers_acc, "rulers.acc", S)          \
    F(float, rulers_ab, "rulers.ab", S, 6)           \
    F(float, rulers_eff, "rulers.eff", S, 6)         \
    F(bool, rulers_sex, "rulers.sex", S)             \
    F(bool, rulers_son, "rulers.son", S)             \
    F(bool, rulers_regent, "rulers.regent", S)       \
    F(bool, rulers_fell, "rulers.fell", S)           \
    F(int64_t, rulers_succ, "rulers.succ", S)        \
    F(int64_t, rulers_dyn, "rulers.dyn", S)          \
    F(int64_t, rulers_gen, "rulers.gen", S)          \
    F(int64_t, rulers_from_, "rulers.from_", S)      \
    F(bool, rulers_fem, "rulers.fem", S)             \
    F(bool, rulers_poly, "rulers.poly", S)           \
    F(int64_t, rulers_row, "rulers.row", S)          \
    F(int64_t, rulers_how, "rulers.how", S)          \
    F(int64_t, rulers_who, "rulers.who", S)          \
    /* 外交と戦争 */                                      \
    F(int16_t, wars_war, "wars.war", S, S)           \
    F(float, wars_truce, "wars.truce", S, S)         \
    F(float, wars_fr, "wars.fr", S, S)               \
    F(float, wars_gr, "wars.gr", S, S)               \
    F(float, wars_kin, "wars.kin", S, S)             \
    F(float, wars_trd, "wars.trd", S, S)             \
    F(bool, wars_ally, "wars.ally", S, S)            \
    F(int64_t, wars_lord, "wars.lord", S)            \
    F(int64_t, wars_lordk, "wars.lordk", S)          \
    F(double, wars_lsince, "wars.lsince", S)         \
    F(double, wars_men, "wars.men", S)               \
    F(double, wars_P, "wars.P", S)                   \
    F(double, wars_F, "wars.F", S)                   \
    F(double, wars_q, "wars.q", S)                   \
    F(double, wars_flow, "wars.flow", S)             \
    F(double, wars_tradesum, "wars.tradesum", S)     \
    F(int64_t, wars_stance, "wars.stance", S)        \
    F(double, wars_mom, "wars.mom", S)               \
    F(int64_t, wars_foe, "wars.foe", S)              \
    F(double, wars_thr, "wars.thr", S)               \
    F(double, wars_old_n, "wars.old_n", S)           \
    F(int8_t, wars_side, "wars.side", WARS, S)       \
    F(int64_t, wars_lost, "wars.lost", K)            \
    F(int64_t, wars_lost_y, "wars.lost_y", K)        \
    F(double, wars_tr, "wars.tr", S)                 \
    F(double, wars_mil, "wars.mil", S)               \
    F(double, wars_D, "wars.D", S)                   \
    /* 宗教 */                                         \
    F(int16_t, faith_f, "faith.f", K)                \
    F(int16_t, faith_sf, "faith.sf", S)              \
    F(double, faith_zeal, "faith.zeal", CREEDS)      \
    F(double, faith_excl, "faith.excl", CREEDS)      \
    F(int64_t, faith_up, "faith.up", CREEDS)         \
    F(int64_t, faith_root, "faith.root", CREEDS)     \
    F(int64_t, faith_kind, "faith.kind", CREEDS)     \
    F(int64_t, faith_born, "faith.born", CREEDS)     \
    F(int64_t, faith_dead, "faith.dead", CREEDS)     \
    F(int64_t, faith_home, "faith.home", CREEDS)     \
    F(int64_t, faith_folk, "faith.folk", CREEDS)     \
    F(int16_t, faith_was, "faith.was", K)            \
    F(float, faith_odd, "faith.odd", K)              \
    F(double, faith_rift, "faith.rift", S)           \
    /* 街道 */                                         \
    F(double, roads_len, "roads.len", E)             \
    F(double, roads_time, "roads.time", E)           \
    F(double, roads_cost, "roads.cost", E)           \
    F(double, roads_q, "roads.q", E)                 \
    F(int8_t, roads_level, "roads.level", E)         \
    F(bool, roads_keep, "roads.keep", E)             \
    F(int64_t, roads_eid, "roads.eid", K, 6)         \
    F(double, roads_ease, "roads.ease", K)           \
    F(int64_t, roads_of, "roads.of", K)              \
    F(int64_t, roads_made, "roads.made", K)          \
    F(double, roads_hub, "roads.hub", K)             \
    F(double, roads_km, "roads.km", S)               \
    /* 軍 */                                          \
    F(double, armies_field, "armies.field", S)       \
    F(double, armies_home, "armies.home", S)         \
    /* 国どうしの結びつき */                                  \
    F(int32_t, unions_unit, "unions.unit", K)        \
    F(int32_t, unions_was, "unions.was", K)          \
    F(double, unions_force, "unions.force", S)       \
    F(double, unions_since, "unions.since", S)       \
    /* 教皇 */                                         \
    F(int64_t, church_seat, "church.seat", CREEDS)   \
    F(int64_t, church_land, "church.land", CREEDS)   \
    F(bool, church_asked, "church.asked", CREEDS)    \
    F(int64_t, church_rival, "church.rival", CREEDS) \
    F(double, church_until, "church.until", CREEDS)  \
    /* 季節 */                                         \
    F(float, season_T, "season.T", 12, K)            \
    F(float, season_P, "season.P", 12, K)            \
    F(float, season_speed, "season.speed", 12, K)    \
    F(float, season_ease, "season.ease", 12, K)      \
    F(int8_t, season_reap, "season.reap", K)         \
    F(bool, season_twice, "season.twice", K)         \
    F(float, season_food, "season.food", K)          \
    /* 年の初めの値。出来事の理由を書くため（cause.py の snap） */        \
    F(double, cause_leg, "cause.b.leg", S)           \
    F(double, cause_unrest, "cause.b.unrest", S)     \
    F(int64_t, cause_civ, "cause.b.civ", S)          \
    F(int64_t, cause_n, "cause.b.n", S)              \
    F(double, cause_foreign, "cause.b.foreign", S)   \
    F(bool, cause_atwar, "cause.b.atwar", S)         \
    F(int64_t, cause_form, "cause.b.form", S)        \
    F(double, cause_reach, "cause.b.reach", S)       \
    F(int64_t, cause_cap, "cause.b.cap", S)          \
    F(int64_t, cause_gain, "cause.b.gain", S)        \
    F(double, cause_elite, "cause.b.elite", S)       \
    F(double, cause_coin, "cause.b.coin", S)         \
    F(double, cause_tau, "cause.b.tau", S)           \
    F(double, cause_gold, "cause.b.gold", S)         \
    F(double, cause_rev, "cause.b.rev", S)           \
    F(double, cause_out, "cause.b.out", S)           \
    F(double, cause_army, "cause.b.army", S)         \
    F(bool, cause_son, "cause.b.son", S)             \
    F(bool, cause_fell, "cause.b.fell", S)           \
    F(int64_t, cause_succ, "cause.b.succ", S)        \
    F(float, cause_age, "cause.b.age", S)            \
    F(int64_t, cause_how, "cause.b.how", S)          \
    F(double, cause_rift, "cause.b.rift", S)         \
    F(double, cause_x, "cause.b.x", K)

// 長さの変わる配列:  型、C++ の名前、Python の名前。真偽は uint8_t で持つ（vector<bool> は1ビットずつになるため）
#define LISTS(F)                                 \
    F(int64_t, back, "back")                     \
    F(int64_t, queue, "queue")                   \
    F(double, strain, "strain")                  \
    F(int64_t, cs, "cs")                         \
    F(int32_t, os, "os")                         \
    F(double, far, "far")                        \
    F(uint8_t, alien, "alien")                   \
    F(double, eco_eff, "eco.eff")                \
    F(int64_t, folk_node_root, "folk.node_root") \
    F(int64_t, folk_rim, "folk.rim")             \
    F(double, folk_size, "folk.size")            \
    F(double, wars_grow, "wars.grow")            \
    F(int64_t, wars_pairs, "wars.pairs")         \
    F(int64_t, wars_pa, "wars.pa")               \
    F(int64_t, wars_pb, "wars.pb")               \
    F(int64_t, wars_sea, "wars.sea")             \
    F(int64_t, wars_A, "wars.A")                 \
    F(int64_t, wars_B, "wars.B")

// 1つの数:  型、C++ の名前、Python の名前
#define NUMBERS(F)                              \
    F(int64_t, seed, "seed")                    \
    F(int64_t, start, "start")                  \
    F(int64_t, next, "next")                    \
    F(int64_t, full, "full")                    \
    F(int64_t, ev_at, "ev_at")                  \
    F(int64_t, quiet, "quiet")                  \
    F(int64_t, mon, "mon")                      \
    F(int64_t, y, "y")                          \
    F(int64_t, qat, "qat")                      \
    F(double, eco_cold, "eco.cold")             \
    F(int64_t, folk_count, "folk.count")        \
    F(double, court_base, "court.base")         \
    F(double, court_even, "court.even")         \
    F(double, wars_gr0, "wars.gr0")             \
    F(double, wars_fr0, "wars.fr0")             \
    F(int64_t, wars_count, "wars.count")        \
    F(int64_t, faith_count, "faith.count")      \
    F(double, roads_gain, "roads.gain")         \
    F(double, roads_share, "roads.share")       \
    F(double, armies_fall_in, "armies.fall_in") \
    F(double, armies_pace, "armies.pace")       \
    F(double, armies_store, "armies.store")     \
    F(int64_t, cause_at, "cause.at")            \
    /* 調整できる率 */                                \
    F(double, par_attack, "par.attack")         \
    F(double, par_secede, "par.secede")         \
    F(double, par_collapse, "par.collapse")     \
    F(double, par_renew, "par.renew")           \
    F(double, par_spread, "par.spread")         \
    F(double, par_war, "par.war")               \
    F(bool, on_nomads, "on.nomads")

// 乱数。部品ごとに別の列を引く:  C++ の名前、Python の名前
#define RNGS(F)                 \
    F(rng, "rng")               \
    F(eco_rng, "eco.rng")       \
    F(folk_rng, "folk.rng")     \
    F(court_rng, "court.rng")   \
    F(rulers_rng, "rulers.rng") \
    F(wars_rng, "wars.rng")     \
    F(faith_rng, "faith.rng")   \
    F(roads_rng, "roads.rng")   \
    F(armies_rng, "armies.rng") \
    F(unions_rng, "unions.rng") \
    F(church_rng, "church.rng") \
    F(quake_rng, "quake.rng")
