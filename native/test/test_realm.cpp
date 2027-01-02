// 国そのもの（nations.py）の確かめ。引数は Python の順に読む
#include "gold.h"

using namespace nations;
#define YEAR(f) static Part f##_("nations." #f, [](State& w, Told& a) { return f(w, a.i()), Told(); });
YEAR(activate) YEAR(tally) YEAR(govern) YEAR(traits) YEAR(skirmish) YEAR(breakup) YEAR(tidy) YEAR(record)
static Part moved_("nations.moved", [](State& w, Told&) { return moved(w), Told(); });

// 国の席と年だけを渡すもの
#define ONE(f) static Part f##_("nations." #f, [](State& w, Told& a) { int64_t s = a.i(); return f(w, s, a.i()), Told(); });
ONE(parliament) ONE(revolt) ONE(collapse) ONE(renew)

static Part event_("nations.event", [](State& w, Told& a) {
    int64_t y = a.i();
    std::string name = a.s();
    int k = 0;
    while (KINDS[k] != name) k++;
    Note n;
    n.a = a.i(), n.b = a.i(), n.cell = a.i(), n.val = a.f(), n.size = a.i(), n.hint = a.s(), n.mon = (int)a.i();
    return event(w, y, Kind(k), n), Told();
});
static Part create_("nations.create", [](State& w, Told& a) {
    Ints c = a.list();
    int64_t y = a.i();
    Birth b;
    b.parent = a.i(), b.form = a.i(), b.how = a.i(), b.rul = a.i(), b.cap = a.i(), b.leg = a.f();
    Ruler r;
    if (a.num.back() == a.num.back()) r = a.ruler(), b.who = &r;
    return Told(create(w, c, y, b));
});
static Part kill_("nations.kill", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return kill(w, s, y, a.i()), Told();
});
static Part transfer_("nations.transfer", [](State& w, Told& a) {
    Ints c = a.list();
    int64_t to = a.i(), y = a.i();
    return transfer(w, c, to, y, a.i()), Told();
});
static Part move_("nations.move_capital", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return move_capital(w, s, y, a.f()), Told();
});
static Part union__("nations.union", [](State& w, Told& a) {
    int64_t s = a.i();
    Join r = union_(w, s, a.i());
    return r == PERSONAL ? Told("合同") : r == MERGED ? Told("併合") : Told();
});
static Part turn_("nations.turn", [](State& w, Told& a) {
    int64_t s = a.i(), what = a.i();
    return turn(w, s, what, a.i()), Told();
});
static Part split_("nations.split_off", [](State& w, Told& a) {
    int64_t s = a.i();
    Ints c = a.list();
    int64_t y = a.i();
    std::string cause = a.s();
    Split o;
    o.how = a.i(), o.war = a.f(), o.leg = a.f(), o.form = a.i(), o.rul = a.i();
    return Told(split_off(w, s, c, y, cause, o));
});
static Part quarrels_("nations.quarrels", [](State& w, Told& a) {
    std::vector<Two> f(a.i());
    for (auto& x : f) a.i(), x[0] = a.i(), x[1] = a.i();
    return quarrels(w, f, a.i()), Told();
});
static Part seize_("nations.seize", [](State& w, Told& a) {
    int64_t i = a.i(), j = a.i(), p = a.i();
    return seize(w, i, j, p, a.i()), Told();
});
static Part finish_("nations.finish", [](State& w, Told& a) { return nations::close(w, a.i()), Told(); });
