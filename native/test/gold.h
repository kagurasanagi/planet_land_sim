// 見本（tools/golden.py が Python の計算から保存した、入る前と出た後の値）との答え合わせ
#pragma once
#include <functional>

#include "outside.h"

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
//   static Part p("roads.year", [](State& w, Say& a) { return roads::year(w, a.i()), Say(); });
// と書けば、core_test roads.year で動く。見本は tools/golden.py に同じ名前を渡して取る。a: 引数（Python の順に a.i() a.f() a.s() a.list() で読む）、戻り値: Say(Python の関数の戻り値)
struct Part {
    using Run = std::function<Say(State&, Say&)>;
    Part(const char* name, Run run);
    static std::vector<std::pair<std::string, Run>>& all();
};
void test_part(Check& c, const std::string& name, const Part::Run& run);
