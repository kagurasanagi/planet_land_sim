// まだ C++ にない関数の呼び出し。確かめのとき（native/test）は、見本に残した Python の呼び出しの記録を、代わりに使う
#pragma once
#include "parts.h"

// 引数や戻り値を、数の並びと文の並びにしたもの。Python の側は tools/golden.py の Say。一覧は長さを先に書き、None は NaN
struct Say {
    std::vector<double> num;
    std::vector<std::string> text;

    Say() = default;
    template <class... T> explicit Say(const T&... v) { (put(v), ...); }
    template <class T> requires std::is_arithmetic_v<T> void put(T v) { num.push_back((double)v); }
    void put(const std::string& v) { text.push_back(v); }
    void put(const char* v) { text.push_back(v); }
    template <class T> void put(const std::vector<T>& v) {
        put(v.size());
        for (auto& x : v) put(x);
    }
    template <class T, size_t N> void put(const std::array<T, N>& v) {
        put(N);
        for (auto& x : v) put(x);
    }
    template <class K, class V> void put(const Dict<K, V>& v) {
        put(v.size());
        for (auto& x : v.items) put(x.first), put(x.second);
    }
    void put(const Ruler& r) { put(4), put(r.ab), put(r.age), put(r.id), put(r.house); }
    void put(const Ruler* r) { r ? put(*r) : put(NONE); }

    // 順に読む
    double f() { return num.at(n_++); }
    int64_t i() {                                                          // None は -1
        double v = f();
        return std::isnan(v) ? -1 : (int64_t)v;
    }
    std::string s() { return text.at(t_++); }
    template <class T = int64_t> std::vector<T> list() {
        std::vector<T> r(i());
        for (T& x : r) x = (T)f();
        return r;
    }
    std::array<double, 6> ab() {
        std::array<double, 6> r{};
        auto v = list<double>();
        std::copy(v.begin(), v.end(), r.begin());
        return r;
    }
    Ruler ruler() {
        i();
        Ruler r;
        r.ab = ab(), r.age = f(), r.id = i(), r.house = i();
        return r;
    }

private:
    size_t n_ = 0, t_ = 0;
};

inline double opt(int64_t v) { return v < 0 ? NONE : (double)v; }          // -1 を None にする

extern Say (*on_outside)(State& w, const std::string& name, const Say& args);
template <class... T> Say outside(State& w, const char* name, const T&... args) { return on_outside(w, name, Say(args...)); }
