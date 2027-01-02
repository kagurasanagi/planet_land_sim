// 試験の書き方と、値の比べ方
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "parts.h"

// 答え合わせ。整数は完全一致、小数は誤差 1e-10 以内（32ビットの小数は 1e-6）
struct Check {
    int bad = 0;
    int64_t seen = 0;
    double worst = 0;
    void same(const std::string& what, const void* got, int64_t n, const std::string& type, const Array& want);
    void number(const std::string& what, double got, double want, double tol = 1e-10);
    // 名前のついた配列の集まりを比べる。片方にない項目は、もう片方が空か0なら同じとみなす。exact: 型と、全部のビットが同じか
    void states(const std::string& what, const Store& got, const Store& want, bool exact = false);
};

// それぞれの試験のファイルに1行書くと、core_test の名前になる: static Test t("mesh", [](Check& c) { … });
struct Test {
    using Run = std::function<void(Check&)>;
    Test(const char* name, Run run) { all().push_back({name, std::move(run)}); }
    static std::vector<std::pair<std::string, Run>>& all() {
        static std::vector<std::pair<std::string, Run>> v;
        return v;
    }
};
