// 国の歴史の状態のうち、行の並びや辞書で持つもの。Python 側の同じ表は planet/state.py の TABLES
//
// 行は each で項目を順に渡す。項目の順は TABLES の種類の並びと、名前は Python の項目の名前とそろえる。
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// 書き足す記録。見本では、その回より前の行は持たず、数だけを base に入れる
template <class T> struct Log {
    std::vector<T> rows;
    int64_t base = 0;
    int64_t size() const { return base + (int64_t)rows.size(); }
    void add(T v) { rows.push_back(std::move(v)); }
    T& operator[](int64_t i) { return rows[i - base]; }
};

// 行ごとに長さの違う配列を持つ記録。H: 先頭の数の個数
template <int H, class... T> struct Runs {
    std::vector<std::array<int64_t, H + 1>> rows;      // 先頭の数と、配列の長さ
    std::tuple<std::vector<T>...> data;                // 全部の行の配列を、つないだもの
    int64_t base = 0;
};

// 入れた順を覚えている辞書（Python の dict と同じ）。上書きは元の位置のまま。消すと、後ろが詰まる
template <class K, class V> class Dict {
public:
    std::vector<std::pair<K, V>> items;

    V* find(const K& k) {
        auto i = at_.find(k);
        return i == at_.end() ? nullptr : &items[i->second].second;
    }
    const V* find(const K& k) const { return const_cast<Dict*>(this)->find(k); }
    bool has(const K& k) const { return at_.count(k) > 0; }
    V& operator[](const K& k) {
        auto [i, fresh] = at_.try_emplace(k, items.size());
        if (fresh) items.emplace_back(k, V{});
        return items[i->second].second;
    }
    void erase(const K& k) {
        auto i = at_.find(k);
        if (i == at_.end()) return;
        size_t n = i->second;
        items.erase(items.begin() + n);
        at_.erase(i);
        for (; n < items.size(); n++) at_[items[n].first] = n;
    }
    template <class F> void keep(F f) {                // f(キー, 値) が真のものだけを残す
        std::vector<std::pair<K, V>> old;
        old.swap(items), at_.clear();
        for (auto& x : old)
            if (f(x.first, x.second)) at_[x.first] = items.size(), items.push_back(std::move(x));
    }
    void clear() { items.clear(), at_.clear(); }
    size_t size() const { return items.size(); }

private:
    std::map<K, size_t> at_;
};

using Ints = std::vector<int64_t>;
using Two = std::array<int64_t, 2>;
using Three = std::array<int64_t, 3>;

#define EACH template <class F> void each(F&& f)
#define X(name) f(#name, name);

struct Event {                                         // 年表の1行。a, b は国の番号（uid）
    int64_t y = 0, kind = 0, a = -1, b = -1, cell = -1;
    double val = 0;
    int64_t size = 0;
    EACH { X(y) X(kind) X(a) X(b) X(cell) X(val) X(size) }
};
struct Why {                                           // 出来事の理由。luck: 0 条件がそろえば必ず、1 条件と乱数、2 乱数（why.py）
    std::string text;
    int64_t luck = 0;
};
struct Realm {                                         // 国の一生。キーは uid
    int64_t from = 0, to = -1, parent = -1, folk = -1, into = -1, top = 0;
    EACH { X(from) X(to) X(parent) X(folk) X(into) X(top) }
};
struct Plan_ {                                         // 起こすことの予定（acts.h）。s が -1 なら、国に関係なく起こす
    int64_t s = -1, made = 0, act = 0;
    std::vector<double> args;
};
struct Act {
    int64_t act = 0;
    std::vector<double> args;
};
struct Decade {                                        // 10年ごとの世界
    int64_t y = 0;
    double people = 0, town = 0;
    int64_t realms = 0, wars = 0;
    double ruled = 0;
    EACH { X(y) X(people) X(town) X(realms) X(wars) X(ruled) }
};
struct Plague {
    bool big = false;
    double m0 = 0;
    int64_t y = 0, c = 0;
    double dead = 0, all = 0;
    int64_t left = 0;
    EACH { X(big) X(m0) X(y) X(c) X(dead) X(all) X(left) }
};
struct Person {                                        // 家臣の記録（court.people）
    int64_t uid = 0, role = 0, from = 0, to = -1, born = 0, house = 0, gen = 0, up = -1, folk = -1, ab[7] = {}, loy = 0, out = 0, row = -1, same = -1;
    EACH {
        X(uid) X(role) X(from) X(to) X(born) X(house) X(gen) X(up) X(folk)
        for (auto& v : ab) f("ab", v);
        X(loy) X(out) X(row) X(same)
    }
};
struct Reign {                                         // 君主の記録（rulers.reign）
    int64_t uid = 0, dyn = 0, from = 0, to = -1, age = 0, sex = 0, ab[6] = {}, how = 0, out = 0, gen = 0, folk = -1, form = 0, month = 0, last = -1, who = -1;
    EACH {
        X(uid) X(dyn) X(from) X(to) X(age) X(sex)
        for (auto& v : ab) f("ab", v);
        X(how) X(out) X(gen) X(folk) X(form) X(month) X(last) X(who)
    }
};
struct War {                                           // 続いている戦争。A, B は国の席で、先頭が主な国
    int64_t no = 0;
    bool big = false;
    double bs = 0;
    Ints A, B;
    double y = 0;
    int64_t cb = 0;
    double hw = 0;
    Ints goal;
    double V = 0, VA = 0, VB = 0, za = 0, zd = 0, ea = 0, ed = 0;
    int64_t ua = -1, ud = -1, na = 0, nd = 0;
    EACH { X(no) X(big) X(bs) X(A) X(B) X(y) X(cb) X(hw) X(goal) X(V) X(VA) X(VB) X(za) X(zd) X(ea) X(ed) X(ua) X(ud) X(na) X(nd) }
};
struct Take {                                          // これから起きる占領
    int64_t cell = 0, by = 0, from = 0, war = 0;
    EACH { X(cell) X(by) X(from) X(war) }
};
struct Pay {                                           // 賠償
    int64_t u0 = 0, s0 = 0, u1 = 0, s1 = 0;
    double v = 0;
    int64_t until = 0;
    EACH { X(u0) X(s0) X(u1) X(s1) X(v) X(until) }
};
struct Ended {                                         // 終わった戦争の記録（wars.wlog）
    int64_t ua = 0, ud = 0;
    double from = 0, to = 0;
    int64_t cb = 0;
    double score = 0;
    int64_t na = 0, nd = 0, sides = 0;
    int64_t gone = 0;
    bool big = false;
    EACH { X(ua) X(ud) X(from) X(to) X(cb) X(score) X(na) X(nd) X(sides) X(gone) X(big) }
};
struct Pact {
    int64_t kind = 0, a = 0, b = 0;
    double from = 0, to = 0;
    EACH { X(kind) X(a) X(b) X(from) X(to) }
};
struct Plot {                                          // 口実づくり。キーは国の席
    int64_t d = 0, ua = 0, ud = 0, cb = 0;
    double y = 0, due = 0;
    bool known = false;
    double king = 0;
    EACH { X(d) X(ua) X(ud) X(cb) X(y) X(due) X(known) X(king) }
};
struct Work {                                          // 造りかけの街道。キーは国の席
    int64_t made = 0, cell = 0, since = 0;
    double built = 0;
    EACH { X(made) X(cell) X(since) X(built) }
};
struct RoadStat {
    int64_t y = 0;
    double good = 0, poor = 0, dense = 0, ease = 0;
    EACH { X(y) X(good) X(poor) X(dense) X(ease) }
};
struct Host {                                          // 遠征軍
    int64_t id = 0, s = 0, w = 0, side = 0, c = 0;
    double men = 0, full = 0;
    int64_t gen = -1, gid = -1, king = -1;
    double mor = 1, tired = 0, sup = 1;
    int64_t mode = 0;
    Ints path;
    int64_t aim = -1;
    double prog = 0;
    std::vector<std::pair<int64_t, double>> allies;    // (国の席, 兵)
    int64_t rest = 1;
    double left = 0;
    Ints seen;                                         // 最後に記録した (マス, すること)。まだなら空
    int64_t last = -99;
    double wary = 0;                                   // 用心。退くと1になり、少しずつ薄れる。高いほど、はっきり優勢でなければ打って出ない
    double ring = 0;                                   // いまの都を囲んでいる月数。兵が少なく、囲みきれない月は、1より少なく数える
    int64_t cut = 0;                                   // 帰る道を断たれてからの月数。0 なら断たれていない
    EACH { X(id) X(s) X(w) X(side) X(c) X(men) X(full) X(gen) X(gid) X(king) X(mor) X(tired) X(sup) X(mode) X(path) X(aim) X(prog) X(allies) X(rest) X(left) X(seen) X(last) X(wary) X(ring) X(cut) }
};
struct Captive {                                       // 捕虜。もとの国の番号と席、捕らえた国の番号と席、人数、始まりの月
    int64_t u0 = 0, s0 = 0, u1 = 0, s1 = 0;
    double men = 0;
    int64_t t = 0;
    EACH { X(u0) X(s0) X(u1) X(s1) X(men) X(t) }
};
struct Mine {                                          // 戦争ごとの、軍の番号と会戦の番号
    Ints a, b;
    EACH { X(a) X(b) }
};
struct Track {
    int64_t id = 0, t = 0, cell = 0, men = 0, mode = 0, gid = 0, king = 0;
    EACH { X(id) X(t) X(cell) X(men) X(mode) X(gid) X(king) }
};
struct Battle {
    int64_t war = -1, t = 0, cell = 0, kind = 0, sky = 0, land = 0, a = 0, b = 0, na = 0, nb = 0, la = 0, lb = 0, ga = 0, gb = 0, ka = 0, kb = 0, win = 0, da = 0, db = 0, turn = 0, ca = 0, cb = 0, oa = 0, ob = 0;
    std::vector<Two> steps;
    bool calm = false;
    EACH { X(war) X(t) X(cell) X(kind) X(sky) X(land) X(a) X(b) X(na) X(nb) X(la) X(lb) X(ga) X(gb) X(ka) X(kb) X(win) X(da) X(db) X(turn) X(ca) X(cb) X(oa) X(ob) X(steps) X(calm) }
};
struct Unit {                                          // 州
    int64_t uid = 0, was = -1, from = 0, to = -1, cell = 0, law = 0, parl = 0, army = 0;
    EACH { X(uid) X(was) X(from) X(to) X(cell) X(law) X(parl) X(army) }
};
#undef X
#undef EACH
