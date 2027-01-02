// 君主・家臣・結びつき・教皇・理由の組の確かめ。引数は Python の順に読む
#include "crown.h"
#include "gold.h"

static std::array<float, 7> seven(Told& a) {
    std::array<float, 7> r{};
    auto v = a.list<double>();
    for (int i = 0; i < 7; i++) r[i] = (float)v.at(i);
    return r;
}

// ---- 家臣 ----
static Part court_year("court.year", [](State& w, Told& a) { return court::year(w, a.i()), Told(); });
static Part court_weigh("court.weigh", [](State& w, Told& a) { return court::weigh(w, a.list()), Told(); });
static Part court_put("court.put", [](State& w, Told& a) {
    int64_t s = a.i(), q = a.i(), folk = a.i(), cell = a.i();
    court::Old old;
    bool has = a.i() >= 0;
    if (has) old.ab = seven(a), old.house = a.i(), old.gen = a.i(), old.id = a.i();
    return Told(court::put(w, s, q, folk, cell, has ? &old : nullptr));
});
static Part court_as_ruler("court.as_ruler", [](State& w, Told& a) {
    int64_t s = a.i();
    return Told(court::as_ruler(w, s, a.i()));
});
static Part court_best("court.best", [](State& w, Told& a) {
    int64_t s = a.i();
    Ints what = a.list();
    int64_t role = a.i();
    return Told(court::best(w, s, what, role, a.list()));
});
static Part court_leave("court.leave", [](State& w, Told& a) {
    int64_t s = a.i(), q = a.i(), why = a.i();
    return court::leave(w, s, q, why, a.i()), Told();
});
static Part court_praise("court.praise", [](State& w, Told& a) {
    int64_t s = a.i();
    double v = a.f();
    return court::praise(w, s, v, a.i()), Told();
});
static Part court_purge("court.purge", [](State& w, Told& a) { return court::purge(w, a.i()), Told(); });
static Part court_rebel("court.rebel", [](State& w, Told& a) {
    int64_t s = a.i();
    return Told(court::rebel(w, s, a.list()));
});
static Part court_usurper("court.usurper", [](State& w, Told& a) { return Told(court::usurper(w, a.i())); });
static Part court_close("court.close", [](State& w, Told& a) {
    int64_t s = a.i();
    return court::close(w, s, a.i()), Told();
});
static Part court_rename("court.rename", [](State& w, Told& a) { return court::rename(w, a.i()), Told(); });

// ---- 君主 ----
static Part rulers_year("rulers.year", [](State& w, Told& a) { return rulers::year(w, a.i()), Told(); });
static Part rulers_fresh("rulers.fresh", [](State& w, Told& a) { return Told(rulers::fresh(w, a.i())); });
static Part rulers_child("rulers.child", [](State& w, Told& a) { return Told(rulers::child(w, a.i())); });
static Part rulers_best("rulers.best", [](State& w, Told& a) {
    int64_t k = a.i();
    return Told(rulers::best(w, k, a.i()));
});
static Part rulers_new_dynasty("rulers.new_dynasty", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return rulers::new_dynasty(w, s, y, a.i()), Told();
});
static Part rulers_crown("rulers.crown", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    auto ab = a.ab();
    double age = a.f();
    int64_t how = a.i();
    bool sex = a.i(), son = a.i();
    return rulers::crown(w, s, y, ab, age, how, {sex, son, a.i()}), Told();
});
static Part rulers_found("rulers.found", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i(), how = a.i(), like = a.i();
    if (std::isnan(a.num.back())) return rulers::found(w, s, y, how, like), Told();
    Ruler who = a.ruler();
    return rulers::found(w, s, y, how, like, &who), Told();
});
static Part rulers_refresh("rulers.refresh", [](State& w, Told& a) { return rulers::refresh(w, a.list()), Told(); });
static Part rulers_close("rulers.close", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return rulers::close(w, s, y, a.i()), Told();
});
static Part rulers_end("rulers.end", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return rulers::end(w, s, y, a.i()), Told();
});
static Part rulers_succeed("rulers.succeed", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return Told(rulers::succeed(w, s, y, a.i()));
});
static Part rulers_enroll("rulers.enroll", [](State& w, Told& a) { return rulers::enroll(w, a.i()), Told(); });
static Part rulers_share("rulers.share", [](State& w, Told& a) {
    int64_t s = a.i();
    return rulers::share(w, s, a.i()), Told();
});

// ---- 結びつき ----
static Part unions_year("unions.year", [](State& w, Told& a) { return unions::year(w, a.i()), Told(); });
static Part unions_unions("unions.unions", [](State& w, Told& a) { return unions::unions(w, a.i()), Told(); });
static Part unions_tidy("unions.tidy", [](State& w, Told& a) { return unions::tidy(w, a.i()), Told(); });
static Part unions_allies("unions.allies", [](State& w, Told& a) { return unions::allies(w, a.i()), Told(); });
static Part unions_independent("unions.independent", [](State& w, Told& a) { return unions::independent(w, a.i()), Told(); });
static Part unions_inherit("unions.inherit", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return Told(unions::inherit(w, s, y, a.i()));
});
static Part unions_devolve("unions.devolve", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    Dict<int64_t, Ints> lab;
    for (int64_t n = a.i(); n--;) {
        int64_t c = a.i();
        lab[c] = a.list();
    }
    return unions::devolve(w, s, y, lab), Told();
});
static Part unions_rename("unions.rename", [](State& w, Told& a) {
    int64_t old = a.i();
    return unions::rename(w, old, a.i()), Told();
});
static Part unions_rise("unions.rise", [](State& w, Told& a) {
    int64_t s = a.i(), form = a.i(), y = a.i();
    return unions::rise(w, s, form, y, a.i()), Told();
});
static Part unions_grant("unions.grant", [](State& w, Told& a) {
    int64_t s = a.i();
    return unions::grant(w, s, a.i()), Told();
});
static Part unions_unite("unions.unite", [](State& w, Told& a) {
    int64_t s = a.i(), l = a.i();
    return unions::unite(w, s, l, a.i()), Told();
});
static Part unions_part("unions.part", [](State& w, Told& a) {
    int64_t s = a.i(), l = a.i();
    return unions::part(w, s, l, a.i()), Told();
});
static Part unions_secede("unions.secede", [](State& w, Told& a) {
    int64_t s = a.i(), i = a.i();
    return unions::secede(w, s, i, a.i()), Told();
});
static Part unions_one("unions.one", [](State& w, Told& a) {
    int64_t s = a.i(), y = a.i();
    return unions::one(w, s, y, a.s()), Told();
});
static Part unions_join("unions.join", [](State& w, Told& a) {
    int64_t s = a.i(), t = a.i();
    return unions::join(w, s, t, a.i()), Told();
});
static Part unions_league("unions.league", [](State& w, Told& a) {
    Ints m = a.list();
    int64_t why = a.i();
    return unions::league(w, m, why, a.i()), Told();
});

// ---- 教皇 ----
static Part church_year("church.year", [](State& w, Told& a) { return church::year(w, a.i()), Told(); });
static Part church_work("church.work", [](State& w, Told& a) {
    int64_t k = a.i();
    return church::work(w, k, a.i()), Told();
});
static Part church_settle("church.settle", [](State& w, Told& a) {
    int64_t k = a.i();
    return church::settle(w, k, a.i()), Told();
});
static Part church_close("church.close", [](State& w, Told& a) {
    int64_t k = a.i();
    return church::close(w, k, a.i()), Told();
});
static Part church_call("church.call", [](State& w, Told& a) {
    int64_t k = a.i(), p = a.i();
    Ints flock = a.list();
    return church::call(w, k, p, flock, a.i()), Told();
});
static Part church_rename("church.rename", [](State& w, Told& a) {
    int64_t old = a.i();
    return church::rename(w, old, a.i()), Told();
});
static Part church_give("church.give", [](State& w, Told& a) {
    int64_t k = a.i(), o = a.i();
    return church::give(w, k, o, a.i()), Told();
});
static Part church_widen("church.widen", [](State& w, Told& a) {
    int64_t k = a.i(), p = a.i(), t = a.i();
    return church::widen(w, k, p, t, a.i()), Told();
});
static Part church_bless("church.bless", [](State& w, Told& a) {
    int64_t k = a.i(), s = a.i(), p = a.i(), good = a.i();
    double like = a.f();
    return church::bless(w, k, s, p, good, like, a.i()), Told();
});
static Part church_expel("church.expel", [](State& w, Told& a) {
    int64_t k = a.i(), s = a.i(), row = a.i(), p = a.i(), hit = a.i();
    return church::expel(w, k, s, row, p, hit, a.i()), Told();
});
static Part church_settle_war("church.settle_war", [](State& w, Told& a) {
    int64_t i = a.i(), no = a.i(), s = a.i(), d = a.i(), p = a.i();
    return church::settle_war(w, i, no, s, d, p, a.i()), Told();
});
static Part church_march("church.march", [](State& w, Told& a) {
    int64_t k = a.i();
    Ints m = a.list();
    int64_t t = a.i();
    return church::march(w, k, m, t, a.i()), Told();
});

// ---- 出来事の理由 ----
static Part cause_snap("cause.snap", [](State& w, Told&) { return cause::snap(w), Told(); });
static Part cause_why("cause.why", [](State& w, Told& a) {
    std::string name = a.s();
    int kind = std::find(std::begin(KINDS), std::end(KINDS), name) - std::begin(KINDS);
    int64_t y = a.i(), s = a.i(), b = a.i(), cell = a.i();
    double v = a.f();
    Why r = cause::why(w, kind, y, s, b, cell, v, a.s());
    return Told(r.text, r.luck);
});
