// 予定していたことを起こす。planet/acts.py の表と同じ
#include <stdexcept>

#include "parts.h"

void run_act(State& w, int64_t y, const Act& act) {
    const auto& v = act.args;
    auto i = [&](int k) { return (int64_t)v.at(k); };
    auto rest = [&](int k) { return Ints(v.begin() + k, v.end()); };
    auto event = [&](Kind k, int64_t s, double val, int64_t size = -1, const char* hint = "") { nations::event(w, y, k, {.a = s, .cell = w.cap[s], .val = val, .size = size, .hint = hint}); };
    switch (act.act) {
    case ACT_parliament: return nations::parliament(w, i(0), y);
    case ACT_turn: return nations::turn(w, i(0), i(1), y);
    case ACT_move: return nations::move_capital(w, i(0), y, 0.7);
    case ACT_revolt: return nations::revolt(w, i(0), y);
    case ACT_collapse: return nations::collapse(w, i(0), y);
    case ACT_seize: return nations::seize(w, i(0), i(1), i(2), i(3));
    case ACT_famine: return event("飢饉", i(0), v.at(1));
    case ACT_bankrupt: return event("破綻", i(0), w.eco_coin[i(0)]);
    case ACT_road: return roads::opened(w, i(0), i(1), v.at(2), i(3), i(4), y);
    case ACT_end: return rulers::end(w, i(0), y, i(1));
    case ACT_law: return nations::event(w, y, "継承法", {.a = i(0), .val = (double)w.rulers_succ[i(0)]});
    case ACT_tie: return wars::tie(w, i(0), i(1), i(2), v.at(3), i(4), y);
    case ACT_submit: return wars::submit(w, i(0), i(1), y);
    case ACT_part_ways: return wars::part_ways(w, i(0), i(1), y);
    case ACT_befriend: return wars::befriend(w, i(0), i(1), y);
    case ACT_coalition: return wars::coalition(w, i(0), y);
    case ACT_aim: return wars::aim(w, i(0), i(1), y, v.at(2));
    case ACT_rise: return unions::rise(w, i(0), i(1), y, i(2));
    case ACT_grant: return unions::grant(w, i(0), y);
    case ACT_unite: return unions::unite(w, i(0), i(1), y);
    case ACT_part: return unions::part(w, i(0), i(1), y);
    case ACT_secede: return unions::secede(w, i(0), i(1), y);
    case ACT_one: return unions::one(w, i(0), y, "中央の力が強まり、州ごとの法と軍がなくなった");
    case ACT_join: return unions::join(w, i(0), i(1), y);
    case ACT_league: return unions::league(w, rest(1), i(0), y);
    case ACT_give: return church::give(w, i(0), i(1), y);
    case ACT_widen: return church::widen(w, i(0), i(1), i(2), y);
    case ACT_bless: return church::bless(w, i(0), i(1), i(2), i(3), v.at(4), y);
    case ACT_expel: return church::expel(w, i(0), i(1), i(2), i(3), i(4), y);
    case ACT_settle_war: return church::settle_war(w, i(0), i(1), i(2), i(3), i(4), y);
    case ACT_rival: return event("対立教皇", i(0), i(1), 90, "教皇の選挙で意見が割れ、強い国が別の教皇を立てた");
    case ACT_reunite:
        return nations::event(w, y, "教皇の合一", {.a = i(0) >= 0 && w.alive[i(0)] ? i(0) : -1, .cell = i(1), .val = (double)i(2), .size = 80, .hint = "各地の聖職者が集まり、教皇を1人に決め直した"});
    case ACT_crusade: return church::march(w, i(0), rest(2), i(1), y);
    case ACT_turned: return armies::turned(w, i(0), i(1), i(2), i(3));
    case ACT_slain: return armies::slain(w, i(0), i(1), i(2), i(3));
    case ACT_desert: return armies::desert(w, i(0), i(1), i(2));
    }
    throw std::runtime_error("知らない出来事の番号: " + std::to_string(act.act));
}
