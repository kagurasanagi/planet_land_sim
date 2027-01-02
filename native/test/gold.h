// 見本（tools/golden.py が Python の計算から保存した、入る前と出た後の値）との答え合わせ
#pragma once
#include <functional>

#include "parts.h"

// 引数や戻り値を、数の並びと文の並びにしたもの。Python の側は tools/golden.py の Say。一覧は長さを先に書き、None は NaN
struct Told {
    std::vector<double> num;
    std::vector<std::string> text;

    Told() = default;
    template <class... T> explicit Told(const T&... v) { (put(v), ...); }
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

std::string name_of(const std::filesystem::path& p);                      // 拡張子を除いた名前（UTF-8）
std::vector<std::filesystem::path> files(const std::string& prefix);      // 見本のフォルダーの中の、名前がこれで始まるもの

// 答え合わせ。整数は完全一致、小数は誤差 1e-10 以内（32ビットの小数は 1e-6）
struct Check {
    int bad = 0;
    int64_t seen = 0;
    double worst = 0;
    void same(const std::string& what, const void* got, int64_t n, const std::string& type, const Array& want);
    void number(const std::string& what, double got, double want, double tol = 1e-10);
    // 状態の全体を比べる。片方にない項目は、もう片方が空か0なら同じとみなす。exact: 型と、全部のビットが同じか
    void states(const std::string& what, const Store& got, const Store& want, bool exact = false);
};

// 国の歴史の部品の確かめ。見本の入る前の状態から run を計算し、出た後の状態の全部と比べる
//   static Part p("roads.year", [](State& w, Told& a) { return roads::year(w, a.i()), Told(); });
// と書けば、core_test roads.year で動く。見本は tools/golden.py に同じ名前を渡して取る。a: 引数（Python の順に a.i() a.f() a.s() a.list() で読む）、戻り値: Told(Python の関数の戻り値)
struct Part {
    using Run = std::function<Told(State&, Told&)>;
    Part(const char* name, Run run);
    static std::vector<std::pair<std::string, Run>>& all();
};
void test_part(Check& c, const std::string& name, const Part::Run& run);

// それぞれの試験のファイルに1行書くと、core_test の名前になる: static Test t("mesh", [](Check& c) { … });
struct Test {
    using Run = std::function<void(Check&)>;
    Test(const char* name, Run run) { all().push_back({name, std::move(run)}); }
    static std::vector<std::pair<std::string, Run>>& all() {
        static std::vector<std::pair<std::string, Run>> v;
        return v;
    }
};
