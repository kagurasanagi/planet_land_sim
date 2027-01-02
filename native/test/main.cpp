// core_test [名前 ...]   名前を書かなければ全部。「history」と書くと、history.whole なども動く
#include <algorithm>
#include <chrono>
#include <cstdio>

#include "check.h"

#include <windows.h>      // near などの名前を変えてしまうので、最後に読む

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    const std::vector<std::string> want(argv + 1, argv + argc);
    auto fits = [](const std::string& name, const std::string& w) { return name == w || name.starts_with(w + "."); };
    for (auto& w : want)
        if (std::none_of(Test::all().begin(), Test::all().end(), [&](auto& a) { return fits(a.first, w); })) return printf("知らない試験: %s\n", w.c_str()), 2;
    int bad = 0;
    for (auto& [name, f] : Test::all()) {
        if (!want.empty() && std::none_of(want.begin(), want.end(), [&](auto& w) { return fits(name, w); })) continue;
        Check c;
        auto t = std::chrono::steady_clock::now();
        try {
            f(c);
        } catch (const std::exception& e) {
            printf("    %s\n", e.what());
            c.bad++;
        }
        double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        printf("%-16s %s  %lld 個を確かめた。違い %d、小数の誤差は最大 %.1e、%.2f 秒\n", name.c_str(), c.bad ? "失敗" : "合格", (long long)c.seen, c.bad, c.worst, s);
        bad += c.bad > 0;
    }
    return bad > 0;
}
