// 外交と戦争（wars.py）の関数。parts.h にない内側の関数は、wars.h の宣言を使う
#include "../src/wars.h"
#include "gold.h"

using namespace wars;
#define PART(name, ...) static Part name##_("wars." #name, [](State& w, Told& a) { __VA_ARGS__; return Told(); })

PART(year, year(w, a.i()));
PART(month, int64_t y = a.i(); month(w, y, a.i()));
PART(close, close(w, a.i()));
PART(start, int64_t s = a.i(), up = a.i(); start(w, s, up, a.i()));
PART(end_state, int64_t s = a.i(); end_state(w, s, a.i()));
PART(rename, int64_t old = a.i(), now = a.i(); rename(w, old, now, a.i()));
PART(leave, int64_t k = a.i(); leave(w, k, a.i()));
PART(bind, int64_t s = a.i(), l = a.i(), k = a.i(); bind(w, s, l, k, a.i()));
PART(unbind, int64_t s = a.i(); unbind(w, s, a.i()));
PART(part_ways, int64_t s = a.i(), t = a.i(); part_ways(w, s, t, a.i()));
PART(submit, int64_t s = a.i(), l = a.i(); submit(w, s, l, a.i()));
PART(coalition, int64_t h = a.i(); coalition(w, h, a.i()));
PART(finish, int64_t k = a.i(), y = a.i(); double v = a.f(); finish(w, k, y, v, a.i()));
PART(aim, int64_t s = a.i(), d = a.i(), y = a.i(); aim(w, s, d, y, a.f()));
PART(tie, int64_t s = a.i(), l = a.i(), k = a.i(); double x = a.f(); int64_t what = a.i(); tie(w, s, l, k, x, what, a.i()));
PART(befriend, int64_t s = a.i(), t = a.i(), y = a.i(); std::string hint = a.s(); befriend(w, s, t, y, hint, a.i()));
static Part begin_("wars.begin", [](State& w, Told& a) {
    int64_t s = a.i(), d = a.i(), y = a.i();
    std::string cb = a.s(), why = a.s();
    Ints goal = a.list(), more = a.list();
    return Told(begin(w, s, d, y, cb, goal, why, more));
});
// 内側の関数
PART(outlook, int64_t y = a.i(); outlook(w, y, a.list()));
PART(bonds, int64_t y = a.i(); bonds(w, y, a.list()));
PART(leagues, int64_t y = a.i(); leagues(w, y, a.list()));
PART(declare, declare(w, a.i()));
PART(scheme, scheme(w, a.i()));
PART(fight, int64_t y = a.i(); fight(w, y, a.i()));
PART(capture, capture(w, a.i()));
PART(peace, int64_t y = a.i(); peace(w, y, a.i()));
static Part choose_("wars.choose", [](State& w, Told& a) {
    int64_t s = a.i(), d = a.i(), y = a.i();
    auto [cb, goal] = choose(w, s, d, y, a.f());
    return Told(cb, goal);
});
