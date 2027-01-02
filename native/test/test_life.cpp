// 組C: 経済、民族、宗教の確かめ。見本は tools/golden.py に同じ名前を渡して取る
#include "gold.h"
#include "life.h"

// 年だけを受けとり、何も返さない関数
static Part::Run yearly(void (*f)(State&, int64_t)) {
    return [f](State& w, Told& a) { return f(w, a.i()), Told(); };
}

static Part economy_year("economy.year", yearly(economy::year));
static Part economy_tech("economy.tech", yearly(economy::tech));
static Part economy_epidemic("economy.epidemic", yearly(economy::epidemic));
static Part economy_supply("economy.supply", yearly(economy::supply));
static Part economy_start("economy.start", [](State& w, Told& a) {
    int64_t s = a.i(), parent = a.i();
    return economy::start(w, s, parent, a.list()), Told();
});
static Part economy_arms("economy.arms", [](State& w, Told&) { return Told(economy::arms(w)); });

static Part folk_year("folk.year", yearly(folk::year));
static Part folk_majority("folk.majority", yearly(folk::majority));
static Part folk_feel("folk.feel", yearly(folk::feel));
static Part folk_branch("folk.branch", yearly(folk::branch));
static Part folk_court("folk.court", yearly(folk::court));
static Part folk_riders("folk.riders", yearly(folk::riders));
static Part folk_blend("folk.blend", [](State& w, Told& a) {
    Ints c = a.list(), j = a.list();
    return folk::blend(w, c, j, a.list<double>()), Told();
});
static Part folk_conquered("folk.conquered", [](State& w, Told& a) {
    Ints c = a.list();
    int64_t to = a.i();
    Ints old = a.list();
    int64_t y = a.i();
    return folk::conquered(w, c, to, old, y, a.i()), Told();
});

static Part faith_year("faith.year", yearly(faith::year));
static Part faith_rise("faith.rise", yearly(faith::rise));
static Part faith_split("faith.split", yearly(faith::split));
static Part faith_spread("faith.spread", yearly(faith::spread));
static Part faith_states("faith.states", yearly(faith::states));
static Part faith_start("faith.start", [](State& w, Told& a) {
    int64_t s = a.i();
    return faith::start(w, s, a.i()), Told();
});
static Part faith_set("faith.set", [](State& w, Told& a) {
    int64_t s = a.i(), k = a.i();
    return faith::set(w, s, k, a.i()), Told();
});
