#include "gold.h"
#include "npz.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <stdexcept>

extern std::filesystem::path gold_dir;

std::string name_of(const std::filesystem::path& p) {
    auto s = p.stem().u8string();
    return {s.begin(), s.end()};
}

std::vector<std::filesystem::path> files(const std::string& prefix) {
    std::vector<std::filesystem::path> r;
    if (std::filesystem::exists(gold_dir))
        for (auto& e : std::filesystem::directory_iterator(gold_dir))
            if (name_of(e.path()).rfind(prefix, 0) == 0) r.push_back(e.path());
    std::sort(r.begin(), r.end());
    if (r.empty()) throw std::runtime_error(prefix + " の見本がありません。先に tools/golden.py を実行してください");
    return r;
}

void Check::number(const std::string& what, double a, double b, double tol) {
    seen++;
    if (a == b || (std::isnan(a) && std::isnan(b))) return;
    double e = std::abs(a - b) / std::max({std::abs(a), std::abs(b), 1.0});
    if (std::isfinite(e)) worst = std::max(worst, e);
    if (e <= tol) return;
    if (bad++ < 10) printf("    違い %s: %.17g（見本 %.17g）\n", what.c_str(), a, b);
}

void Check::same(const std::string& what, const void* got, int64_t n, const std::string& type, const Array& want) {
    if (n != want.size()) {
        printf("    %s の個数が違う: %lld（見本 %lld）\n", what.c_str(), (long long)n, (long long)want.size());
        bad++;
        return;
    }
    double tol = type == "f8" ? 1e-10 : type == "f4" ? 1e-6 : 0;
    for (int64_t i = 0; i < n; i++) number(what + "[" + std::to_string(i) + "]", read_as_double(type, (const char*)got, i), want.at(i), tol);
}

void Check::states(const std::string& what, const Store& got, const Store& want, bool exact) {
    auto blank = [](const Array& a) { return std::all_of(a.bytes.begin(), a.bytes.end(), [](char c) { return !c; }); };
    for (auto& [name, a] : got) {
        auto i = want.find(name);
        if (i == want.end()) {
            if (!blank(a)) number(what + " " + name + " が見本にない", 1, 0);
            continue;
        }
        const Array& b = i->second;
        if (a.type == b.type && a.bytes == b.bytes) {
            seen += a.size();
            continue;
        }
        if (a.type != b.type) number(what + " " + name + " の型 " + a.type + "（見本 " + b.type + "）", 1, 0);
        if (exact) {
            auto x = as_list<double>(a), y = as_list<double>(b);
            size_t k = 0, n = std::min(x.size(), y.size());
            while (k < n && (x[k] == y[k] || (std::isnan(x[k]) && std::isnan(y[k])))) k++;
            number(what + " " + name + std::format(" の{}個め。個数は {}（見本 {}）。値", k, x.size(), y.size()), k < n ? x[k] : 0, k < n ? y[k] : 1, 0);
        } else
            same(what + " " + name, a.bytes.data(), a.size(), a.type, b);
    }
    for (auto& [name, b] : want)
        if (!got.count(name) && !blank(b)) number(what + " " + name + " が C++ にない", 1, 0);
}
