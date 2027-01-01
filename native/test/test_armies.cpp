// 軍（armies.cpp）の確かめ
//
// 大きな内側の関数（muster から下）の見本は、軍を引数に持つので、golden.py だけでは取れない。取るときは、Host を「番号1つの一覧」として書き出す（Host.__iter__）。
// 見本のフォルダーに wet_*.gold（マスごとの湿地の割合）があれば使う。なければ、湿地はないとみなす
#include <stdexcept>

#include "gold.h"

namespace armies {
extern std::vector<double> wet;
void muster(State& w, int64_t war, int64_t side, int64_t s, bool lead);
void take(State& w, Host& h, int64_t m);
void feed(State& w, Host& h, int64_t m);
void contact(State& w, int64_t war, int64_t y, int64_t m);
void battle(State& w, int64_t war, std::shared_ptr<Host> p, std::shared_ptr<Host> q, int64_t kind, int64_t sky, int64_t y, int64_t m);
void guard(State& w, int64_t y);
}

static std::shared_ptr<Host> host(State& w, double id) {
    for (auto& x : w.armies_at.items)
        for (auto& side : x.second)
            for (auto& h : side)
                if (h->id == (int64_t)id) return h;
    throw std::runtime_error("見本の軍が、状態の中にない");
}
// 後ろから数えた引数。軍と月のあいだに、戦争の記録や軍の一覧がはさまるため
static double last(const Say& a, size_t k) { return a.num.at(a.num.size() - k); }
static void damp() {
    extern std::filesystem::path gold_dir;
    armies::wet.clear();
    for (auto& e : std::filesystem::directory_iterator(gold_dir))
        if (name_of(e.path()).rfind("wet_", 0) == 0) armies::wet = load_store(e.path()).at("wet").list<double>();
}

static Part start_year("armies.start_year", [](State& w, Say& a) { return armies::start_year(w, a.i()), Say(); });
static Part raise_("armies.raise_", [](State& w, Say& a) { return armies::raise_(w, a.i()), Say(); });
static Part month("armies.month", [](State& w, Say& a) {
    damp();
    int64_t y = a.i();
    return armies::month(w, y, a.i()), Say();
});
static Part drop("armies.drop", [](State& w, Say& a) {
    int64_t war = a.i();
    return armies::drop(w, war, a.i()), Say();
});
static Part leave("armies.leave", [](State& w, Say& a) {
    int64_t war = a.i();
    return armies::leave(w, war, a.i()), Say();
});
static Part tell("armies.tell", [](State& w, Say& a) { return Say(armies::tell(w, a.i())); });
static Part turned("armies.turned", [](State& w, Say& a) {
    int64_t s = a.i(), lead = a.i(), war = a.i();
    return armies::turned(w, s, lead, war, a.i()), Say();
});
static Part slain("armies.slain", [](State& w, Say& a) {
    int64_t s = a.i(), u = a.i(), row = a.i();
    return armies::slain(w, s, u, row, a.i()), Say();
});
static Part desert("armies.desert", [](State& w, Say& a) {
    int64_t t = a.i(), l = a.i();
    return armies::desert(w, t, l, a.i()), Say();
});

static Part muster("armies.muster", [](State& w, Say& a) {
    int64_t war = a.i(), side = a.i(), s = a.i();
    return armies::muster(w, war, side, s, a.i()), Say();
});
static Part take("armies.take", [](State& w, Say& a) { return armies::take(w, *host(w, a.num.at(1)), (int64_t)last(a, 1)), Say(); });
static Part feed("armies.feed", [](State& w, Say& a) { return armies::feed(w, *host(w, a.num.at(1)), (int64_t)last(a, 1)), Say(); });
static Part contact("armies.contact", [](State& w, Say& a) {
    damp();
    return armies::contact(w, a.i(), (int64_t)last(a, 2), (int64_t)last(a, 1)), Say();
});
static Part battle("armies.battle", [](State& w, Say& a) {
    damp();
    return armies::battle(w, a.i(), host(w, last(a, 7)), host(w, last(a, 5)), (int64_t)last(a, 4), (int64_t)last(a, 3), (int64_t)last(a, 2), (int64_t)last(a, 1)), Say();
});
static Part guard("armies.guard", [](State& w, Say& a) { return armies::guard(w, a.i()), Say(); });
