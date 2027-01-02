// core_test [-g 見本のフォルダー] [部品の名前 ...]   名前を書かなければ全部
#include <chrono>
#include <cstdio>
#include <functional>

#include "gold.h"

#include <windows.h>      // near などの名前を変えてしまうので、最後に読む

std::filesystem::path gold_dir;

void test_rng(Check&);
void test_graph(Check&);
void test_near(Check&);
void test_num(Check&);
void test_begin(Check&);
void test_history(Check&);
void test_state(Check&);
void test_way(Check&);
void test_gpu(Check&);

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::vector<std::pair<std::string, std::function<void(Check&)>>> all = {{"rng", test_rng}, {"graph", test_graph}, {"near", test_near}, {"num", test_num}, {"begin", test_begin}, {"history", test_history}, {"state", test_state}, {"way", test_way}, {"gpu", test_gpu}};
    for (auto& [name, run] : Test::all()) all.push_back({name, run});
    for (auto& [name, run] : Part::all()) all.push_back({name, [&](Check& c) { test_part(c, name, run); }});
    wchar_t exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    gold_dir = std::filesystem::path(exe).parent_path() / "../../out/golden";
    std::vector<std::string> want;
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "-g" && i + 1 < argc)
            gold_dir = argv[++i];
        else
            want.push_back(argv[i]);
    }
    for (auto& w : want)
        if (std::none_of(all.begin(), all.end(), [&](auto& a) { return a.first == w; })) return printf("知らない部品: %s\n", w.c_str()), 2;
    int bad = 0;
    for (auto& [name, f] : all) {
        if (!want.empty() && std::find(want.begin(), want.end(), name) == want.end()) continue;
        Check c;
        auto t = std::chrono::steady_clock::now();
        try {
            f(c);
        } catch (const std::exception& e) {
            printf("    %s\n", e.what());
            c.bad++;
        }
        double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        printf("%-12s %s  %lld 個を比べた。違い %d、小数の誤差は最大 %.1e、%.2f 秒\n", name.c_str(), c.bad ? "失敗" : "合格", (long long)c.seen, c.bad, c.worst, s);
        bad += c.bad > 0;
    }
    return bad > 0;
}
