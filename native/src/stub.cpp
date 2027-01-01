// まだ C++ に移していない関数。移したら、その行を消す。全部なくなれば、このファイルもいらない
//
// outside の引数は、Python の関数の引数と同じ順。tools/golden.py は、ここにある名前の関数のうち、ほかの組から呼ばれたものを見本に記録する。
#include <stdexcept>

#include "outside.h"

static Say none(State&, const std::string& name, const Say&) { throw std::runtime_error(name + " は、まだ C++ にない"); }
Say (*on_outside)(State&, const std::string&, const Say&) = none;

namespace nations {
void event(State& w, int64_t y, Kind k, const Note& n) { outside(w, "nations.event", y, std::string(KINDS[k.no]), n.a, n.b, n.cell, n.val, opt(n.size), n.hint, opt(n.mon)); }
int64_t create(State& w, const Ints& c, int64_t y, const Birth& b) { return outside(w, "nations.create", c, y, b.parent, opt(b.form), b.how, opt(b.rul), opt(b.cap), b.leg, b.who).i(); }
void kill(State& w, int64_t s, int64_t y, int64_t by) { outside(w, "nations.kill", s, y, by); }
void move_capital(State& w, int64_t s, int64_t y, double bias) { outside(w, "nations.move_capital", s, y, bias); }
void quarrels(State& w, const std::vector<Two>& f, int64_t y) { outside(w, "nations.quarrels", f, y); }
void renew(State& w, int64_t s, int64_t y) { outside(w, "nations.renew", s, y); }
void set_form(State& w, int64_t s, int64_t f, int64_t y) { outside(w, "nations.set_form", s, f, y); }
int64_t split_off(State& w, int64_t s, const Ints& c, int64_t y, const std::string& cause, const Split& o) { return outside(w, "nations.split_off", s, c, y, cause, o.how, o.war, o.leg, opt(o.form), opt(o.rul)).i(); }
void transfer(State& w, const Ints& c, int64_t to, int64_t y, bool war) { outside(w, "nations.transfer", c, to, y, war); }
Join union_(State& w, int64_t s, int64_t y) {
    Say r = outside(w, "nations.union", s, y);
    return r.text.empty() ? NO_JOIN : r.text[0] == "合同" ? PERSONAL : MERGED;
}
void parliament(State& w, int64_t s, int64_t y) { outside(w, "nations.parliament", s, y); }
void turn(State& w, int64_t s, int64_t what, int64_t y) { outside(w, "nations.turn", s, what, y); }
void revolt(State& w, int64_t s, int64_t y) { outside(w, "nations.revolt", s, y); }
void collapse(State& w, int64_t s, int64_t y) { outside(w, "nations.collapse", s, y); }
void seize(State& w, int64_t i, int64_t j, int64_t a, int64_t b) { outside(w, "nations.seize", i, j, a, b); }
}

// ---- 組A ----
namespace armies {
void start_year(State& w, int64_t y) { outside(w, "armies.start_year", y); }
void raise_(State& w, int64_t war) { outside(w, "armies.raise_", war); }
void month(State& w, int64_t y, int64_t m) { outside(w, "armies.month", y, m); }
void drop(State& w, int64_t war, int64_t k) { outside(w, "armies.drop", war, k); }
void leave(State& w, int64_t war, int64_t s) { outside(w, "armies.leave", war, s); }
std::string tell(const State& w, int64_t k) { return outside(const_cast<State&>(w), "armies.tell", k).s(); }
void turned(State& w, int64_t s, int64_t lead, int64_t war, int64_t k) { outside(w, "armies.turned", s, lead, war, k); }
void slain(State& w, int64_t s, int64_t u, int64_t row, int64_t k) { outside(w, "armies.slain", s, u, row, k); }
void desert(State& w, int64_t t, int64_t l, int64_t k) { outside(w, "armies.desert", t, l, k); }
}

// ---- 組B ----
namespace wars {
void start(State& w, int64_t s, int64_t parent, int64_t y) { outside(w, "wars.start", s, parent, y); }
void end_state(State& w, int64_t s, int64_t y) { outside(w, "wars.end_state", s, y); }
void rename(State& w, int64_t old, int64_t now, int64_t y) { outside(w, "wars.rename", old, now, y); }
void year(State& w, int64_t y) { outside(w, "wars.year", y); }
void month(State& w, int64_t y, int64_t m) { outside(w, "wars.month", y, m); }
void close(State& w, int64_t y) { outside(w, "wars.close", y); }
int64_t begin(State& w, int64_t a, int64_t d, int64_t y, const std::string& cb, const Ints& goal, const std::string& why, const Ints& more) { return outside(w, "wars.begin", a, d, y, cb, goal, why, more).i(); }
void finish(State& w, int64_t war, int64_t y, double score, int64_t gone) { outside(w, "wars.finish", war, y, score, opt(gone)); }
void leave(State& w, int64_t war, int64_t s) { outside(w, "wars.leave", war, s); }
void bind(State& w, int64_t s, int64_t lord, int64_t kind, int64_t y) { outside(w, "wars.bind", s, lord, kind, y); }
void unbind(State& w, int64_t s, int64_t y) { outside(w, "wars.unbind", s, y); }
void part_ways(State& w, int64_t a, int64_t b, int64_t y) { outside(w, "wars.part_ways", a, b, y); }
void tie(State& w, int64_t s, int64_t l, int64_t k, double x, int64_t what, int64_t y) { outside(w, "wars.tie", s, l, k, x, what, y); }
void submit(State& w, int64_t s, int64_t l, int64_t y) { outside(w, "wars.submit", s, l, y); }
void befriend(State& w, int64_t a, int64_t b, int64_t y, const std::string& hint, int64_t least) { outside(w, "wars.befriend", a, b, y, hint, least); }
void coalition(State& w, int64_t h, int64_t y) { outside(w, "wars.coalition", h, y); }
void aim(State& w, int64_t a, int64_t d, int64_t y, double r) { outside(w, "wars.aim", a, d, y, r); }
}

// ---- 組C ----
namespace economy {
void start(State& w, int64_t s, int64_t parent, const Ints& c) { outside(w, "economy.start", s, parent, c); }
void year(State& w, int64_t y) { outside(w, "economy.year", y); }
std::vector<double> arms(const State& w) { return outside(const_cast<State&>(w), "economy.arms").list<double>(); }
}
namespace folk {
void year(State& w, int64_t y) { outside(w, "folk.year", y); }
void blend(State& w, const Ints& c, const Ints& j, const std::vector<double>& m) { outside(w, "folk.blend", c, j, m); }
void conquered(State& w, const Ints& c, int64_t to, const Ints& old, int64_t y, bool war) { outside(w, "folk.conquered", c, to, old, y, war); }
}
namespace faith {
void start(State& w, int64_t s, int64_t parent) { outside(w, "faith.start", s, parent); }
void set(State& w, int64_t s, int64_t k, int64_t y) { outside(w, "faith.set", s, k, y); }
void year(State& w, int64_t y) { outside(w, "faith.year", y); }
}

// ---- 組D ----
namespace rulers {
std::array<double, 6> fresh(State& w, bool founder) { return outside(w, "rulers.fresh", founder).ab(); }
std::array<double, 6> best(State& w, int64_t k, int64_t like) { return outside(w, "rulers.best", k, opt(like)).ab(); }
void new_dynasty(State& w, int64_t s, int64_t y, int64_t house) { outside(w, "rulers.new_dynasty", s, y, house); }
void crown(State& w, int64_t s, int64_t y, const std::array<double, 6>& ab, double age, int64_t how, const Crown& o) { outside(w, "rulers.crown", s, y, ab, age, how, o.sex, o.son, o.who); }
void found(State& w, int64_t s, int64_t y, int64_t how, int64_t like, const Ruler* who) { outside(w, "rulers.found", s, y, how, opt(like), who); }
void close(State& w, int64_t s, int64_t y, int64_t why) { outside(w, "rulers.close", s, y, why); }
void end(State& w, int64_t s, int64_t y, int64_t why) { outside(w, "rulers.end", s, y, why); }
void enroll(State& w, int64_t y) { outside(w, "rulers.enroll", y); }
void share(State& w, int64_t s, int64_t y) { outside(w, "rulers.share", s, y); }
void year(State& w, int64_t y) { outside(w, "rulers.year", y); }
}
namespace court {
void year(State& w, int64_t y) { outside(w, "court.year", y); }
Ruler as_ruler(State& w, int64_t s, int64_t q) { return outside(w, "court.as_ruler", s, q).ruler(); }
int64_t best(const State& w, int64_t s, const Ints& what, int64_t role, const Ints& but) { return outside(const_cast<State&>(w), "court.best", s, what, role, but).i(); }
void leave(State& w, int64_t s, int64_t q, int64_t why, int64_t row) { outside(w, "court.leave", s, q, why, row); }
void praise(State& w, int64_t s, double v, int64_t q) { outside(w, "court.praise", s, v, opt(q)); }
void purge(State& w, int64_t s) { outside(w, "court.purge", s); }
int64_t rebel(State& w, int64_t s, const Ints& c) { return outside(w, "court.rebel", s, c).i(); }
int64_t usurper(State& w, int64_t s) { return outside(w, "court.usurper", s).i(); }
void close(State& w, int64_t s, int64_t why) { outside(w, "court.close", s, why); }
void rename(State& w, int64_t s) { outside(w, "court.rename", s); }
}
namespace unions {
void year(State& w, int64_t y) { outside(w, "unions.year", y); }
bool inherit(State& w, int64_t s, int64_t y, int64_t how) { return outside(w, "unions.inherit", s, y, how).i(); }
void devolve(State& w, int64_t s, int64_t y, const Dict<int64_t, Ints>& lab) { outside(w, "unions.devolve", s, y, lab); }
void rename(State& w, int64_t old, int64_t now) { outside(w, "unions.rename", old, now); }
void rise(State& w, int64_t s, int64_t form, int64_t y, int64_t why) { outside(w, "unions.rise", s, form, y, why); }
void grant(State& w, int64_t s, int64_t y) { outside(w, "unions.grant", s, y); }
void unite(State& w, int64_t s, int64_t l, int64_t y) { outside(w, "unions.unite", s, l, y); }
void part(State& w, int64_t s, int64_t l, int64_t y) { outside(w, "unions.part", s, l, y); }
void secede(State& w, int64_t s, int64_t i, int64_t y) { outside(w, "unions.secede", s, i, y); }
void one(State& w, int64_t s, int64_t y, const std::string& hint) { outside(w, "unions.one", s, y, hint); }
void join(State& w, int64_t s, int64_t t, int64_t y) { outside(w, "unions.join", s, t, y); }
void league(State& w, const Ints& m, int64_t why, int64_t y) { outside(w, "unions.league", m, why, y); }
}
namespace church {
void year(State& w, int64_t y) { outside(w, "church.year", y); }
void rename(State& w, int64_t old, int64_t now) { outside(w, "church.rename", old, now); }
void give(State& w, int64_t k, int64_t o, int64_t y) { outside(w, "church.give", k, o, y); }
void widen(State& w, int64_t k, int64_t p, int64_t t, int64_t y) { outside(w, "church.widen", k, p, t, y); }
void bless(State& w, int64_t k, int64_t s, int64_t p, int64_t good, double like, int64_t y) { outside(w, "church.bless", k, s, p, good, like, y); }
void expel(State& w, int64_t k, int64_t s, int64_t row, int64_t p, int64_t hit, int64_t y) { outside(w, "church.expel", k, s, row, p, hit, y); }
void settle_war(State& w, int64_t i, int64_t no, int64_t a, int64_t d, int64_t p, int64_t y) { outside(w, "church.settle_war", i, no, a, d, p, y); }
void march(State& w, int64_t k, const Ints& m, int64_t t, int64_t y) { outside(w, "church.march", k, m, t, y); }
}
namespace cause {
void snap(State& w) { outside(w, "cause.snap"); }
Why why(State& w, int kind, int64_t y, int64_t a, int64_t b, int64_t cell, double val, const std::string& hint) {
    Say r = outside(w, "cause.why", std::string(KINDS[kind]), y, a, b, cell, val, hint);
    return {r.s(), (int64_t)r.num.back()};
}
}
